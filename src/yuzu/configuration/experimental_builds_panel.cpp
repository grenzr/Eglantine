// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QLocale>
#include <QVariantMap>
#include <QWidget>
#include <QtConcurrent>
#include "common/switches.h"
#include "frontend_common/tester_build.h"
#include "frontend_common/update_installer.h"
#include "yuzu/configuration/experimental_builds_panel.h"
#include "yuzu/updater/tester_build_launcher.h"
#include "yuzu/util/qml_message_box.h"
#include "yuzu/util/qml_progress_dialog.h"

namespace fs = std::filesystem;

namespace {

QString PathText(const fs::path& path) {
    return QDir::toNativeSeparators(QString::fromStdString(TesterBuild::PathToUtf8(path)));
}

fs::path PathOf(const QString& text) {
    return TesterBuild::PathFromUtf8(QDir::cleanPath(QDir::fromNativeSeparators(text)).toStdString());
}

QString Title() {
    return QObject::tr("Experimental Builds");
}

bool RootSetBySwitch() {
    const char* const root = Common::Switch::Get("EGLANTINE_TESTER_ROOT");
    return root != nullptr && *root != '\0';
}

}

ExperimentalBuildsPanel::ExperimentalBuildsPanel(QWidget* owner)
    : QObject(owner), m_owner{owner}, m_delete_text{tr("Delete experimental builds")} {
    connect(&m_size_watcher, &QFutureWatcher<quint64>::finished, this, [this] {
        const auto size = m_size_watcher.result();
        m_delete_text = size == 0 ? tr("Delete experimental builds")
                                  : tr("Delete experimental builds (%1)")
                                        .arg(QLocale().formattedDataSize(size));
        emit changed();
    });
    Refresh();
}

ExperimentalBuildsPanel::~ExperimentalBuildsPanel() {
    m_size_watcher.waitForFinished();
}

bool ExperimentalBuildsPanel::folderEditable() const {
    return !TesterLauncher::IsTesterBuild() && !RootSetBySwitch();
}

QString ExperimentalBuildsPanel::folderToolTip() const {
    if (TesterLauncher::IsTesterBuild()) {
        return tr("This is an experimental build and cannot move or delete itself. "
                  "Start the release build to do that.");
    }
    if (RootSetBySwitch()) {
        return tr("Set by the EGLANTINE_TESTER_ROOT switch.");
    }
    return {};
}

bool ExperimentalBuildsPanel::deleteAllEnabled() const {
    return !TesterLauncher::IsTesterBuild();
}

QString ExperimentalBuildsPanel::deleteAllToolTip() const {
    return TesterLauncher::IsTesterBuild() ? folderToolTip() : QString{};
}

void ExperimentalBuildsPanel::ResetFolderText(const QString& text) {
    m_folder = text;
    emit changed();
}

void ExperimentalBuildsPanel::Refresh() {
    const auto root = TesterLauncher::Root();
    m_folder = PathText(root);

    const auto state = TesterBuild::LoadState(TesterLauncher::StateFile());
    m_installs = root.empty() ? std::vector<TesterBuild::InstallInfo>{}
                              : TesterBuild::ListInstalls(TesterBuild::MakeLayout(root), state);
    m_rows.clear();
    for (const auto& install : m_installs) {
        QVariantMap row;
        row.insert(QStringLiteral("branch"),
                   install.source ? QString::fromStdString(install.source->DisplayName())
                                  : tr("Unknown branch"));
        row.insert(QStringLiteral("commit"), QString::fromStdString(install.sha.substr(0, 10)));
        row.insert(QStringLiteral("commitToolTip"), QString::fromStdString(install.sha));
        row.insert(QStringLiteral("built"),
                   install.built_at != 0
                       ? QLocale().toString(QDateTime::fromSecsSinceEpoch(install.built_at),
                                            QLocale::ShortFormat)
                       : QString{});
        const bool current = !state.current_install.empty() &&
                             TesterBuild::PathFromUtf8(state.current_install) == install.dir;
        QString status;
        if (TesterLauncher::IsRunningInstall(install)) {
            status = tr("Running");
        } else if (current && state.start_tester) {
            status = tr("Starts with Eglantine");
        }
        row.insert(QStringLiteral("status"), status);
        row.insert(QStringLiteral("bold"), current && state.start_tester);
        m_rows.push_back(row);
    }
    m_selected = -1;
    emit changed();

    if (!root.empty()) {
        m_size_watcher.setFuture(
            QtConcurrent::run([root] { return quint64{TesterBuild::DiskUsage(root)}; }));
    }
}

void ExperimentalBuildsPanel::browse() {
    if (!folderEditable()) {
        return;
    }
    const auto folder =
        QFileDialog::getExistingDirectory(m_owner, tr("Folder for experimental builds"), m_folder);
    if (!folder.isEmpty()) {
        changeFolder(folder);
    }
}

void ExperimentalBuildsPanel::changeFolder(const QString& folder) {
    if (!folderEditable()) {
        return;
    }
    const auto old_root = TesterLauncher::Root();
    if (folder.trimmed().isEmpty()) {
        ResetFolderText(PathText(old_root));
        return;
    }
    auto new_root = PathOf(folder.trimmed());
    std::error_code ec;
    if (!old_root.empty() && fs::weakly_canonical(new_root, ec) == fs::weakly_canonical(old_root, ec)) {
        ResetFolderText(PathText(old_root));
        return;
    }
    if (fs::is_directory(new_root, ec) && !fs::is_empty(new_root, ec) &&
        !TesterBuild::HasContent(TesterBuild::MakeLayout(new_root))) {
        new_root /= "eglantine-experimental";
    }

    const auto old_layout = TesterBuild::MakeLayout(old_root);
    const auto new_layout = TesterBuild::MakeLayout(new_root);
    auto state = TesterBuild::LoadState(TesterLauncher::StateFile());

    if (!old_root.empty() && TesterBuild::HasContent(old_layout)) {
        const UpdateInstaller::Lock lock{old_root / "builder.lock"};
        if (!lock.Held()) {
            QmlMessageBox::Warning(m_owner, Title(),
                                   tr("An experimental build is being built. Wait until it is "
                                      "done, then change the folder."));
            ResetFolderText(PathText(old_root));
            return;
        }

        QmlMessageBox box{m_owner, QmlMessageBox::Icon::Question, Title(),
                          tr("%1 already holds experimental builds. What should happen to them?")
                              .arg(PathText(old_root))};
        box.SetInformativeText(tr("Move takes them to the new folder; the next build compiles "
                                  "from scratch. Delete removes them for good."));
        const int move =
            box.AddButton(tr("Move"), QmlMessageBox::Role::Accept, QStringLiteral("moveButton"));
        const int remove = box.AddButton(tr("Delete"), QmlMessageBox::Role::Destructive,
                                         QStringLiteral("deleteButton"));
        const int cancel = box.AddButton(tr("Cancel"), QmlMessageBox::Role::Reject,
                                         QStringLiteral("cancelButton"));
        box.SetDefaultButton(move);
        box.SetEscapeButton(cancel);
        const int choice = box.Exec();

        if (choice == move) {
            QmlProgressDialog progress{m_owner, Title(), tr("Moving the experimental builds..."),
                                       QString{}, 0, 0};
            QFutureWatcher<std::error_code> watcher;
            connect(&watcher, &QFutureWatcher<std::error_code>::finished, &progress,
                    &QmlProgressDialog::Finish);
            watcher.setFuture(QtConcurrent::run([&] {
                std::error_code move_ec;
                TesterBuild::MoveRoot(old_layout, new_layout, state, move_ec);
                return move_ec;
            }));
            if (!watcher.isFinished()) {
                progress.exec();
            }
            watcher.waitForFinished();
            if (const auto move_ec = watcher.result()) {
                QmlMessageBox::Warning(
                    m_owner, Title(),
                    move_ec == std::errc::file_exists
                        ? tr("%1 already has files of the same names. Choose an empty folder.")
                              .arg(PathText(new_root))
                        : tr("Could not move the experimental builds: %1\n\nSome of them may "
                             "already be in %2.")
                              .arg(QString::fromStdString(move_ec.message()), PathText(new_root)));
                if (move_ec == std::errc::file_exists) {
                    ResetFolderText(PathText(old_root));
                    return;
                }
            }
        } else if (choice == remove) {
            TesterBuild::RemoveAll(old_layout, ec);
            state.built_sha.clear();
            state.current_install.clear();
            state.previous_install.clear();
            state.built_at = 0;
            state.start_tester = false;
        } else {
            ResetFolderText(PathText(old_root));
            return;
        }
    }

    std::error_code save_ec;
    TesterBuild::SaveState(TesterLauncher::StateFile(), state, save_ec);
    const bool is_default = new_root == TesterBuild::DefaultRoot();
    if (!TesterBuild::SaveRootSetting(TesterLauncher::RootSettingFile(),
                                      is_default ? fs::path{} : new_root, save_ec)) {
        QmlMessageBox::Warning(m_owner, Title(),
                               tr("Could not save the folder: %1")
                                   .arg(QString::fromStdString(save_ec.message())));
    }
    Refresh();
}

void ExperimentalBuildsPanel::openVersionManager() {
    emit OpenVersionManagerRequested();
}

void ExperimentalBuildsPanel::deleteBuilds() {
    if (!deleteAllEnabled()) {
        return;
    }
    const auto root = TesterLauncher::Root();
    if (root.empty()) {
        return;
    }
    if (!QmlMessageBox::Question(m_owner, Title(),
                                 tr("Delete all experimental builds and their downloaded tools? "
                                    "The release build is not affected."))) {
        return;
    }
    std::error_code ec;
    const bool removed = TesterBuild::RemoveAll(TesterBuild::MakeLayout(root), ec);

    auto state = TesterBuild::LoadState(TesterLauncher::StateFile());
    state.built_sha.clear();
    state.current_install.clear();
    state.previous_install.clear();
    state.built_at = 0;
    state.start_tester = false;
    std::error_code save_ec;
    TesterBuild::SaveState(TesterLauncher::StateFile(), state, save_ec);

    if (!removed) {
        QmlMessageBox::Warning(m_owner, Title(),
                               tr("Some files could not be deleted: %1")
                                   .arg(QString::fromStdString(ec.message())));
    }
    Refresh();
}

void ExperimentalBuildsPanel::setSelectedIndex(int index) {
    if (index < -1 || index >= static_cast<int>(m_installs.size())) {
        index = -1;
    }
    if (m_selected == index) {
        return;
    }
    m_selected = index;
    emit changed();
}

const TesterBuild::InstallInfo* ExperimentalBuildsPanel::SelectedInstall() const {
    return m_selected >= 0 && m_selected < static_cast<int>(m_installs.size())
               ? &m_installs[static_cast<size_t>(m_selected)]
               : nullptr;
}

QString ExperimentalBuildsPanel::SelectionReason() const {
    const auto* install = SelectedInstall();
    if (!install) {
        return tr("Select a build in the list first.");
    }
    if (TesterLauncher::IsRunningInstall(*install)) {
        return tr("This build is running.");
    }
    return {};
}

bool ExperimentalBuildsPanel::selectionActionsEnabled() const {
    return SelectionReason().isEmpty();
}

QString ExperimentalBuildsPanel::launchToolTip() const {
    const QString why = SelectionReason();
    return why.isEmpty()
               ? tr("Saves the settings, closes Eglantine and starts it again as this build.")
               : why;
}

QString ExperimentalBuildsPanel::deleteToolTip() const {
    return SelectionReason();
}

void ExperimentalBuildsPanel::launchSelected() {
    const auto* install = SelectedInstall();
    if (!install || TesterLauncher::IsRunningInstall(*install)) {
        return;
    }
    if (!QmlMessageBox::Confirm(m_owner, tr("Launch"), TesterLauncher::LaunchQuestion(*install))) {
        return;
    }
    emit LaunchRequested(QString::fromStdString(TesterBuild::PathToUtf8(install->dir)));
}

void ExperimentalBuildsPanel::deleteSelected() {
    const auto* install = SelectedInstall();
    if (!install || TesterLauncher::IsRunningInstall(*install)) {
        return;
    }
    const auto info = *install;
    const QString name = info.source ? QString::fromStdString(info.source->DisplayName())
                                     : tr("an unknown branch");
    if (!QmlMessageBox::Question(m_owner, tr("Delete"),
                                 tr("Delete the build of %1 at %2?")
                                     .arg(name, QString::fromStdString(info.sha.substr(0, 10))))) {
        return;
    }
    auto state = TesterBuild::LoadState(TesterLauncher::StateFile());
    std::error_code ec;
    if (!TesterBuild::RemoveInstall(state, info, ec)) {
        QmlMessageBox::Warning(m_owner, tr("Delete"),
                               tr("Could not delete %1: %2")
                                   .arg(PathText(info.dir), QString::fromStdString(ec.message())));
    } else {
        TesterBuild::SaveState(TesterLauncher::StateFile(), state, ec);
    }
    Refresh();
}
