// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_filesystem.h"
#include "yuzu/util/qml_message_box.h"
#include "yuzu/util/qml_progress_dialog.h"

#include <filesystem>
#include <string>
#include <vector>

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QUrl>

#include "common/fs/fs.h"
#include "common/fs/path_util.h"
#include "common/settings.h"
#include "qt_common/qt_compat.h"

ConfigureFilesystem::ConfigureFilesystem(QWidget* parent) : QmlTab(nullptr, parent) {
    setAccessibleName(tr("Filesystem"));
    RegisterSearchItems();
    SetConfiguration();
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureFilesystem.qml")));
}

ConfigureFilesystem::~ConfigureFilesystem() = default;

void ConfigureFilesystem::RegisterSearchItems() {
    const QString storage = tr("Storage Directories");
    AddSearchItem(tr("NAND Directory"), storage, tr("Emulated console NAND storage location"));
    AddSearchItem(tr("SD Card Directory"), storage, tr("Emulated SD card directory"));
    AddSearchItem(tr("Save Data Directory"), storage, tr("Save data path and migration"));

    const QString external = tr("External Content");
    AddSearchItem(tr("External Content Directories"), external,
                  tr("Directories scanned for DLCs and updates without installing to NAND"));

    const QString gamecard = tr("Gamecard");
    AddSearchItem(tr("Gamecard Inserted"), gamecard);
    AddSearchItem(tr("Gamecard Current Game"), gamecard);
    AddSearchItem(tr("Gamecard Path"), gamecard);

    const QString mods = tr("Mods & Dumps");
    AddSearchItem(tr("Mod Load Root"), mods, tr("Directory where game mods and patches are loaded"));
    AddSearchItem(tr("Dump Root"), mods, tr("Directory for dumped game files"));
    AddSearchItem(tr("Dump Decompressed NSOs"), mods);
    AddSearchItem(tr("Dump ExeFS"), mods);
}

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
    UpdateExternalContentList();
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
    Settings::values.gamecard_path = gamecard_path_.toStdString();
    Settings::values.dump_exefs = dump_exefs_;
    Settings::values.dump_nso = dump_nso_;

    std::vector<std::string> new_dirs;
    new_dirs.reserve(static_cast<size_t>(external_directories_.size()));
    for (const QString& dir : external_directories_) {
        new_dirs.push_back(dir.toStdString());
    }
    if (new_dirs != Settings::values.external_content_dirs) {
        Settings::values.external_content_dirs = std::move(new_dirs);
        emit ExternalContentDirsChanged();
    }
}

void ConfigureFilesystem::UpdateExternalContentList() {
    QStringList dirs;
    dirs.reserve(static_cast<qsizetype>(Settings::values.external_content_dirs.size()));
    for (const auto& dir : Settings::values.external_content_dirs) {
        dirs.push_back(QString::fromStdString(dir));
    }
    if (dirs == external_directories_) {
        return;
    }
    external_directories_ = std::move(dirs);
    emit externalDirectoriesChanged();
}

void ConfigureFilesystem::addExternalContentDirectory() {
    const QString dir_path = QFileDialog::getExistingDirectory(
        this, tr("Select External Content Directory..."), QString());
    if (dir_path.isEmpty()) {
        return;
    }
    QString normalized_path = QDir::toNativeSeparators(dir_path);
    if (!normalized_path.endsWith(QDir::separator())) {
        normalized_path.append(QDir::separator());
    }
    if (external_directories_.contains(normalized_path)) {
        QmlMessageBox::information(this, tr("Directory Already Added"),
                                   tr("This directory is already in the list."));
        return;
    }
    external_directories_.append(normalized_path);
    emit externalDirectoriesChanged();
}

void ConfigureFilesystem::removeExternalContentDirectory(int index) {
    if (index < 0 || index >= external_directories_.size()) {
        return;
    }
    external_directories_.removeAt(index);
    emit externalDirectoriesChanged();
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

    if (target != DirectoryTarget::Gamecard && str.back() != QChar::fromLatin1('/')) {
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

    QmlMessageBox msg_box(this, QmlMessageBox::Icon::None, tr("Save Data Directory"),
                          tr("Choose an action for the save data directory:"));

    const int custom_button = msg_box.AddButton(tr("Set Custom Path"), QmlMessageBox::Role::Action);
    const int reset_button = msg_box.AddButton(tr("Reset to NAND"), QmlMessageBox::Role::Action);
    msg_box.AddButton(QmlMessageBox::Cancel);

    const int clicked = msg_box.Exec();

    if (clicked == custom_button) {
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
    } else if (clicked == reset_button) {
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

    QmlMessageBox::StandardButton reply =
        QmlMessageBox::question(this, tr("Migrate Save Data"), message,
                                QmlMessageBox::Yes | QmlMessageBox::No, QmlMessageBox::Yes);

    if (reply != QmlMessageBox::Yes) {
        return;
    }

    QmlProgressDialog progress(this, QString{}, tr("Migrating save data..."), tr("Cancel"), 0, 0);
    progress.setWindowModality(Qt::WindowModal);
    progress.SetAutoClose(true);
    progress.SetAutoReset(true);
    progress.SetMinimumDuration(0);
    progress.show();

    if (!Common::FS::Exists(dest_save_dir)) {
        if (!Common::FS::CreateDirs(dest_save_dir)) {
            progress.close();
            QmlMessageBox::warning(this, tr("Migration Failed"),
                                   tr("Failed to create destination directory."));
            return;
        }
    }

    fs::copy(source_save_dir, dest_save_dir,
             fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);

    progress.close();

    if (ec) {
        QmlMessageBox::warning(
            this, tr("Migration Failed"),
            tr("Failed to migrate save data:\n%1").arg(QString::fromStdString(ec.message())));
        return;
    }

    QmlMessageBox::StandardButton delete_reply =
        QmlMessageBox::question(this, tr("Migration Complete"),
                                tr("Save data has been migrated successfully.\n\n"
                                   "Would you like to delete the old save data?"),
                                QmlMessageBox::Yes | QmlMessageBox::No, QmlMessageBox::No);

    if (delete_reply == QmlMessageBox::Yes) {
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
