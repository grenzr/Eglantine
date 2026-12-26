// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_filesystem.h"

#include <filesystem>

#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QUrl>

#include "common/fs/fs.h"
#include "common/fs/path_util.h"
#include "common/settings.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/qt_compat.h"
#include "qt_common/util/game.h"

ConfigureFilesystem::ConfigureFilesystem(QWidget* parent) : QmlTab(nullptr, parent) {
    setAccessibleName(tr("Filesystem"));
    SetConfiguration();
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureFilesystem.qml")));
}

ConfigureFilesystem::~ConfigureFilesystem() = default;

void ConfigureFilesystem::SetConfiguration() {
    nand_path_ = QString::fromStdString(
        Common::FS::GetEdenPathString(Common::FS::EdenPath::NANDDir));
    sdmc_path_ = QString::fromStdString(
        Common::FS::GetEdenPathString(Common::FS::EdenPath::SDMCDir));
    save_path_ = QString::fromStdString(
        Common::FS::GetEdenPathString(Common::FS::EdenPath::SaveDir));
    gamecard_path_ = QString::fromStdString(Settings::values.gamecard_path.GetValue());
    dump_path_ = QString::fromStdString(
        Common::FS::GetEdenPathString(Common::FS::EdenPath::DumpDir));
    load_path_ = QString::fromStdString(
        Common::FS::GetEdenPathString(Common::FS::EdenPath::LoadDir));

    gamecard_inserted_ = Settings::values.gamecard_inserted.GetValue();
    gamecard_current_game_ = Settings::values.gamecard_current_game.GetValue();
    dump_exefs_ = Settings::values.dump_exefs.GetValue();
    dump_nso_ = Settings::values.dump_nso.GetValue();
    cache_game_list_ = UISettings::values.cache_game_list.GetValue();
}

void ConfigureFilesystem::ApplyConfiguration() {
    const bool save_follows_nand =
        save_path_.toStdString() == Common::FS::GetEdenPathString(Common::FS::EdenPath::NANDDir);
    const QString save_path = save_follows_nand ? nand_path_ : save_path_;

    Common::FS::SetEdenPath(Common::FS::EdenPath::NANDDir, nand_path_.toStdString());
    Common::FS::SetEdenPath(Common::FS::EdenPath::SDMCDir, sdmc_path_.toStdString());
    Common::FS::SetEdenPath(Common::FS::EdenPath::SaveDir, save_path.toStdString());
    Common::FS::SetEdenPath(Common::FS::EdenPath::DumpDir, dump_path_.toStdString());
    Common::FS::SetEdenPath(Common::FS::EdenPath::LoadDir, load_path_.toStdString());

    Settings::values.gamecard_inserted = gamecard_inserted_;
    Settings::values.gamecard_current_game = gamecard_current_game_;
    Settings::values.dump_exefs = dump_exefs_;
    Settings::values.dump_nso = dump_nso_;

    UISettings::values.cache_game_list = cache_game_list_;
}

void ConfigureFilesystem::browseNand() {
    SetDirectory(DirectoryTarget::NAND);
}

void ConfigureFilesystem::browseSdmc() {
    SetDirectory(DirectoryTarget::SD);
}

void ConfigureFilesystem::browseSaveData() {
    SetSaveDirectory();
}

void ConfigureFilesystem::browseGamecard() {
    SetDirectory(DirectoryTarget::Gamecard);
}

void ConfigureFilesystem::browseDump() {
    SetDirectory(DirectoryTarget::Dump);
}

void ConfigureFilesystem::browseLoad() {
    SetDirectory(DirectoryTarget::Load);
}

void ConfigureFilesystem::resetMetadataCache() {
    QtCommon::Game::ResetMetadata();
}

void ConfigureFilesystem::SetDirectory(DirectoryTarget target) {
    QString caption;
    QString current_path;

    switch (target) {
    case DirectoryTarget::NAND:
        caption = tr("Select Emulated NAND Directory...");
        current_path = nand_path_;
        break;
    case DirectoryTarget::SD:
        caption = tr("Select Emulated SD Directory...");
        current_path = sdmc_path_;
        break;
    case DirectoryTarget::Save:
        caption = tr("Select Save Data Directory...");
        current_path = save_path_;
        break;
    case DirectoryTarget::Gamecard:
        caption = tr("Select Gamecard Path...");
        current_path = gamecard_path_;
        break;
    case DirectoryTarget::Dump:
        caption = tr("Select Dump Directory...");
        current_path = dump_path_;
        break;
    case DirectoryTarget::Load:
        caption = tr("Select Mod Load Directory...");
        current_path = load_path_;
        break;
    }

    QString str;
    if (target == DirectoryTarget::Gamecard) {
        str = QFileDialog::getOpenFileName(this, caption, QFileInfo(current_path).dir().path(),
                                           QStringLiteral("NX Gamecard;*.xci"));
    } else {
        str = QFileDialog::getExistingDirectory(this, caption, current_path);
    }

    if (str.isNull() || str.isEmpty()) {
        return;
    }

    if (str.back() != QChar::fromLatin1('/')) {
        str.append(QChar::fromLatin1('/'));
    }

    switch (target) {
    case DirectoryTarget::NAND:
        setNandPath(str);
        break;
    case DirectoryTarget::SD:
        setSdmcPath(str);
        break;
    case DirectoryTarget::Save:
        setSavePath(str);
        break;
    case DirectoryTarget::Gamecard:
        setGamecardPath(str);
        break;
    case DirectoryTarget::Dump:
        setDumpPath(str);
        break;
    case DirectoryTarget::Load:
        setLoadPath(str);
        break;
    }
}

void ConfigureFilesystem::SetSaveDirectory() {
    const QString current_path = save_path_;
    const QString nand_path = nand_path_;

    QMessageBox msg_box(this);
    msg_box.setWindowTitle(tr("Save Data Directory"));
    msg_box.setText(tr("Choose an action for the save data directory:"));

    QPushButton* custom_button =
        msg_box.addButton(tr("Set Custom Path"), QMessageBox::ActionRole);
    QPushButton* reset_button =
        msg_box.addButton(tr("Reset to NAND"), QMessageBox::ActionRole);
    msg_box.addButton(QMessageBox::Cancel);

    msg_box.exec();

    if (msg_box.clickedButton() == custom_button) {
        QString new_path = QFileDialog::getExistingDirectory(
            this, tr("Select Save Data Directory..."), current_path);

        if (new_path.isNull() || new_path.isEmpty()) {
            return;
        }

        if (new_path.back() != QChar::fromLatin1('/')) {
            new_path.append(QChar::fromLatin1('/'));
        }

        if (new_path != current_path) {
            PromptSaveMigration(current_path, new_path);
            setSavePath(new_path);
        }
    } else if (msg_box.clickedButton() == reset_button) {
        if (current_path != nand_path) {
            PromptSaveMigration(current_path, nand_path);
            setSavePath(nand_path);
        }
    }
}

void ConfigureFilesystem::PromptSaveMigration(const QString& from_path, const QString& to_path) {
    namespace fs = std::filesystem;

    const fs::path source_save_dir = fs::path{from_path.toStdU16String()} / "user" / "save";
    const fs::path dest_save_dir = fs::path{to_path.toStdU16String()} / "user" / "save";

    std::error_code ec;

    bool source_has_saves = false;
    if (Common::FS::Exists(source_save_dir)) {
        bool source_empty = fs::is_empty(source_save_dir, ec);
        source_has_saves = !ec && !source_empty;
    }

    bool dest_has_saves = false;
    if (Common::FS::Exists(dest_save_dir)) {
        bool dest_empty = fs::is_empty(dest_save_dir, ec);
        dest_has_saves = !ec && !dest_empty;
    }

    if (!source_has_saves) {
        return;
    }

    QString message;
    if (dest_has_saves) {
        message = tr("Save data exists in both the old and new locations.\n\n"
                     "Old: %1\n"
                     "New: %2\n\n"
                     "Would you like to migrate saves from the old location?\n"
                     "WARNING: This will overwrite any conflicting saves in the new location!")
                      .arg(QString::fromStdU16String(source_save_dir.u16string()))
                      .arg(QString::fromStdU16String(dest_save_dir.u16string()));
    } else {
        message = tr("Would you like to migrate your save data to the new location?\n\n"
                     "From: %1\n"
                     "To: %2")
                      .arg(QString::fromStdU16String(source_save_dir.u16string()))
                      .arg(QString::fromStdU16String(dest_save_dir.u16string()));
    }

    QMessageBox::StandardButton reply =
        QMessageBox::question(this, tr("Migrate Save Data"), message,
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

    if (reply != QMessageBox::Yes) {
        return;
    }

    QProgressDialog progress(tr("Migrating save data..."), tr("Cancel"), 0, 0, this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.show();

    if (!Common::FS::Exists(dest_save_dir)) {
        if (!Common::FS::CreateDirs(dest_save_dir)) {
            progress.close();
            QMessageBox::warning(this, tr("Migration Failed"),
                                 tr("Failed to create destination directory."));
            return;
        }
    }

    fs::copy(source_save_dir, dest_save_dir,
             fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);

    progress.close();

    if (ec) {
        QMessageBox::warning(
            this, tr("Migration Failed"),
            tr("Failed to migrate save data:\n%1").arg(QString::fromStdString(ec.message())));
        return;
    }

    QMessageBox::StandardButton delete_reply =
        QMessageBox::question(this, tr("Migration Complete"),
                              tr("Save data has been migrated successfully.\n\n"
                                 "Would you like to delete the old save data?"),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

    if (delete_reply == QMessageBox::Yes) {
        Common::FS::RemoveDirRecursively(source_save_dir);
    }
}

void ConfigureFilesystem::setNandPath(const QString& path) {
    if (nand_path_ == path) {
        return;
    }
    nand_path_ = path;
    emit nandPathChanged();
}

void ConfigureFilesystem::setSdmcPath(const QString& path) {
    if (sdmc_path_ == path) {
        return;
    }
    sdmc_path_ = path;
    emit sdmcPathChanged();
}

void ConfigureFilesystem::setSavePath(const QString& path) {
    if (save_path_ == path) {
        return;
    }
    save_path_ = path;
    emit savePathChanged();
}

void ConfigureFilesystem::setGamecardPath(const QString& path) {
    if (gamecard_path_ == path) {
        return;
    }
    gamecard_path_ = path;
    emit gamecardPathChanged();
}

void ConfigureFilesystem::setDumpPath(const QString& path) {
    if (dump_path_ == path) {
        return;
    }
    dump_path_ = path;
    emit dumpPathChanged();
}

void ConfigureFilesystem::setLoadPath(const QString& path) {
    if (load_path_ == path) {
        return;
    }
    load_path_ = path;
    emit loadPathChanged();
}

void ConfigureFilesystem::setGamecardInserted(bool inserted) {
    if (gamecard_inserted_ == inserted) {
        return;
    }
    gamecard_inserted_ = inserted;
    emit gamecardInsertedChanged();
}

void ConfigureFilesystem::setGamecardCurrentGame(bool current) {
    if (gamecard_current_game_ == current) {
        return;
    }
    gamecard_current_game_ = current;
    emit gamecardCurrentGameChanged();
}

void ConfigureFilesystem::setDumpNso(bool dump) {
    if (dump_nso_ == dump) {
        return;
    }
    dump_nso_ = dump;
    emit dumpNsoChanged();
}

void ConfigureFilesystem::setDumpExefs(bool dump) {
    if (dump_exefs_ == dump) {
        return;
    }
    dump_exefs_ = dump;
    emit dumpExefsChanged();
}

void ConfigureFilesystem::setCacheGameList(bool cache) {
    if (cache_game_list_ == cache) {
        return;
    }
    cache_game_list_ = cache;
    emit cacheGameListChanged();
}
