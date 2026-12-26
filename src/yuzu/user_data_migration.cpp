// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version

#include <QMainWindow>
#include <QMap>
#include <QMessageBox>
#include <QString>
#include <QStringList>
#include "common/fs/fs_util.h"
#include "common/fs/path_util.h"
#include "common/fs/profile_migration.h"
#include "frontend_common/profile_import.h"
#include "qt_common/config/qt_config.h"
#include "qt_common/config/uisettings.h"
#include "user_data_migration.h"
#include "yuzu/migration_worker.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <QCloseEvent>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QLocale>
#include <QProgressDialog>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>

namespace {

namespace fs = std::filesystem;

class CopyProgressDialog : public QProgressDialog {
public:
    using QProgressDialog::QProgressDialog;

protected:
    void reject() override {}
    void closeEvent(QCloseEvent* event) override {
        event->ignore();
    }
};

struct CopyProgress {
    std::atomic<std::uintmax_t> total_bytes{0};
    std::atomic<std::uintmax_t> copied_bytes{0};
};

bool IsWithin(const fs::path& path, const fs::path& root) {
    const fs::path relative = path.lexically_relative(root);
    return !relative.empty() && *relative.begin() != "..";
}

QString CopyTrees(const std::vector<std::pair<fs::path, fs::path>>& trees, const fs::path& eden_dir,
                  CopyProgress& progress) {
    std::vector<fs::path> created;
    const auto rollback = [&created] {
        for (auto it = created.rbegin(); it != created.rend(); ++it) {
            std::error_code ignored;
            fs::remove(*it, ignored);
        }
    };
    const auto create_dirs = [&created](const fs::path& dir) {
        std::vector<fs::path> missing;
        for (fs::path p = dir; !p.empty() && !fs::exists(p); p = p.parent_path()) {
            missing.push_back(p);
        }
        for (auto it = missing.rbegin(); it != missing.rend(); ++it) {
            fs::create_directory(*it);
            created.push_back(*it);
        }
    };

    try {
        std::uintmax_t total = 0;
        std::uintmax_t needed = 0;
        for (const auto& [from, to] : trees) {
            for (const auto& entry : fs::recursive_directory_iterator(from)) {
                if (entry.is_symlink() || !entry.is_regular_file()) {
                    continue;
                }
                const std::uintmax_t size = entry.file_size();
                std::error_code ec;
                std::uintmax_t replaced =
                    fs::file_size(to / entry.path().lexically_relative(from), ec);
                if (ec) {
                    replaced = 0;
                }
                total += size;
                needed += size - std::min(size, replaced);
            }
        }

        const fs::space_info space = fs::space(eden_dir);
        if (needed > space.available) {
            const QLocale locale;
            return QObject::tr("Not enough free space in %1: %2 needed, %3 available.")
                .arg(QString::fromStdString(Common::FS::PathToUTF8String(eden_dir)),
                     locale.formattedDataSize(static_cast<qint64>(needed)),
                     locale.formattedDataSize(static_cast<qint64>(space.available)));
        }
        progress.total_bytes = total;

        for (const auto& [from, to] : trees) {
            create_dirs(to);
            for (const auto& entry : fs::recursive_directory_iterator(from)) {
                const fs::path target = to / entry.path().lexically_relative(from);
                if (entry.is_symlink()) {
                    if (!fs::exists(fs::symlink_status(target))) {
                        fs::copy_symlink(entry.path(), target);
                        created.push_back(target);
                    }
                } else if (entry.is_directory()) {
                    create_dirs(target);
                } else if (entry.is_regular_file()) {
                    const bool existed = fs::exists(target);
                    fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing);
                    if (!existed) {
                        created.push_back(target);
                    }
                    progress.copied_bytes += entry.file_size();
                }
            }
        }
    } catch (const fs::filesystem_error& e) {
        rollback();
        return QString::fromStdString(e.what());
    }
    return QString();
}

}

void UserDataMigrator::RecoverPendingImport() {
    namespace Migration = Common::FS::ProfileMigration;
    const auto state_dir = FrontendCommon::ProfileImportStateDirectory();
    if (Migration::GetState(state_dir) != Migration::State::Pending) {
        return;
    }
    try {
        Migration::Recover(state_dir);
    } catch (const std::exception& e) {
        QMessageBox::critical(nullptr, QObject::tr("Import recovery"),
                              QObject::tr("An unfinished import could not be recovered:\n%1")
                                  .arg(QString::fromUtf8(e.what())));
    }
}

void UserDataMigrator::ReconcileLegacyPaths(QMainWindow* main_window, QtConfig& config) {
    namespace fs = std::filesystem;
    using Common::FS::EdenPath;

    if (!UISettings::values.check_legacy_paths.GetValue()) {
        return;
    }
    // Scripted VR runs have nobody to answer the prompt: keep the folders as configured.
    if (qEnvironmentVariableIsSet("EDEN_VR_TEST_MKW_PRESET")) {
        return;
    }

    const fs::path eden_dir = Common::FS::GetEdenPath(EdenPath::EdenDir);
    static constexpr std::array paths{EdenPath::NANDDir,  EdenPath::SDMCDir, EdenPath::SaveDir,
                                      EdenPath::LoadDir,  EdenPath::DumpDir, EdenPath::TASDir,
                                      EdenPath::ScreenshotsDir};

    struct Move {
        EdenPath path;
        fs::path from;
        fs::path to;
        fs::path legacy_dir;
        fs::path relative;
    };
    std::vector<Move> moves;

    for (const Emulator& emu : legacy_emus) {
        const fs::path legacy_dir = emu.get_user_dir();
        std::error_code ec;
        if (!fs::is_directory(legacy_dir, ec) || fs::equivalent(legacy_dir, eden_dir, ec)) {
            continue;
        }

        for (const EdenPath path : paths) {
            const fs::path current = Common::FS::GetEdenPath(path).lexically_normal();
            const fs::path relative = current.lexically_relative(legacy_dir.lexically_normal());
            if (relative.empty() || relative == "." || *relative.begin() == "..") {
                continue;
            }
            moves.push_back(
                {path, current, (eden_dir / relative).lexically_normal(), legacy_dir, relative});
        }
    }

    if (moves.empty()) {
        return;
    }

    QMap<QString, QStringList> folders_by_root;
    for (const Move& move : moves) {
        QString name =
            QString::fromStdString(Common::FS::ToUTF8String(move.relative.generic_u8string()));
        while (name.endsWith(QLatin1Char('/'))) {
            name.chop(1);
        }
        QStringList& names =
            folders_by_root[QString::fromStdString(Common::FS::PathToUTF8String(move.legacy_dir))];
        if (!names.contains(name)) {
            names.append(name);
        }
    }

    QString listing;
    for (auto it = folders_by_root.cbegin(); it != folders_by_root.cend(); ++it) {
        listing +=
            QStringLiteral("%1\n    %2\n").arg(it.key(), it.value().join(QStringLiteral(", ")));
    }

    const auto answer = QMessageBox::question(
        main_window, QObject::tr("Old data folders"),
        QObject::tr("Eglantine is using data folders inside another emulator's folder:\n\n%1\n"
                    "Copy them into %2, replacing files already there, and use them from now on? "
                    "The old folders are left in place.\n\n"
                    "Choose No to keep the current folders; you won't be asked again.")
            .arg(listing, QString::fromStdString(Common::FS::PathToUTF8String(eden_dir))),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

    if (answer != QMessageBox::Yes) {
        UISettings::values.check_legacy_paths.SetValue(false);
        config.SaveAllValues();
        return;
    }

    std::vector<std::pair<fs::path, fs::path>> trees;
    for (const Move& move : moves) {
        const bool covered = std::any_of(moves.begin(), moves.end(), [&](const Move& other) {
            return other.from != move.from && IsWithin(move.from, other.from);
        });
        const bool listed = std::any_of(trees.begin(), trees.end(),
                                        [&](const auto& tree) { return tree.first == move.from; });
        if (!covered && !listed) {
            trees.emplace_back(move.from, move.to);
        }
    }

    CopyProgressDialog progress(QObject::tr("Copying data, this may take a while..."), QString(), 0,
                                0, main_window);
    progress.setWindowTitle(QObject::tr("Old data folders"));
    progress.setWindowModality(Qt::WindowModality::ApplicationModal);
    progress.setAutoClose(false);
    progress.setAutoReset(false);

    CopyProgress state;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &progress, [&] {
        const std::uintmax_t total = state.total_bytes;
        if (total != 0) {
            progress.setRange(0, 1000);
            progress.setValue(static_cast<int>(state.copied_bytes * 1000 / total));
        }
    });
    timer.start(100);

    QFutureWatcher<QString> watcher;
    QObject::connect(&watcher, &QFutureWatcher<QString>::finished, &progress,
                     &QProgressDialog::accept);
    watcher.setFuture(QtConcurrent::run(
        [&trees, &state, eden_dir] { return CopyTrees(trees, eden_dir, state); }));
    progress.exec();
    watcher.waitForFinished();
    timer.stop();

    for (const Move& move : moves) {
        Common::FS::SetEdenPath(move.path, move.to);
    }
    config.SaveAllValues();
}
