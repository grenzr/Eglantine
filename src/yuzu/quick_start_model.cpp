// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/quick_start_model.h"

#include <algorithm>
#include <utility>

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QSet>
#include <QWidget>

#include "common/fs/path_util.h"
#include "qt_common/config/uisettings.h"

namespace {

QStringList LanguageSearchDirectories() {
    const QString user_lang_dir = QString::fromStdString(
                                      Common::FS::GetEdenPathString(Common::FS::EdenPath::ConfigDir)) +
                                  QStringLiteral("/languages");
    const QString exe_lang_dir =
        QCoreApplication::applicationDirPath() + QStringLiteral("/languages");
    return {user_lang_dir, exe_lang_dir, QStringLiteral(":/languages")};
}

}

QuickStartModel::QuickStartModel(QuickStartSetup setup_, QWidget* window_, QObject* parent)
    : QObject{parent}, setup{std::move(setup_)}, window{window_} {
    base_theme_ = QString::fromStdString(UISettings::values.theme);
    active_controller_ = setup.active_controller ? setup.active_controller() : QString{};
    initial_controller_ = active_controller_;

    if (setup.emulators) {
        for (const auto& emulator : setup.emulators()) {
            emulators_.push_back(QVariantMap{
                {QStringLiteral("text"), QStringLiteral("%1 — %2").arg(emulator.name, emulator.path)},
                {QStringLiteral("value"), emulator.index}});
        }
    }
    refreshContent();
    refreshControllers();
    refreshGames();
}

QuickStartModel::~QuickStartModel() = default;

QString QuickStartModel::version() const {
    return setup.version;
}

QVariantList QuickStartModel::steps() const {
    return {
        QVariantMap{{QStringLiteral("name"), tr("Welcome")}, {QStringLiteral("icon"), QStringLiteral("sparkles")}},
        QVariantMap{{QStringLiteral("name"), tr("Import data")}, {QStringLiteral("icon"), QStringLiteral("download")}},
        QVariantMap{{QStringLiteral("name"), tr("Quick settings")}, {QStringLiteral("icon"), QStringLiteral("settings")}},
        QVariantMap{{QStringLiteral("name"), tr("Games")}, {QStringLiteral("icon"), QStringLiteral("layout-grid")}},
        QVariantMap{{QStringLiteral("name"), tr("Controllers")}, {QStringLiteral("icon"), QStringLiteral("gamepad-2")}},
        QVariantMap{{QStringLiteral("name"), tr("Firmware & keys")}, {QStringLiteral("icon"), QStringLiteral("key-round")}},
        QVariantMap{{QStringLiteral("name"), tr("All set")}, {QStringLiteral("icon"), QStringLiteral("checked")}},
    };
}

QVariantList QuickStartModel::themes() const {
    QVariantList list;
    for (const auto& theme : UISettings::themes) {
        list.push_back(QVariantMap{
            {QStringLiteral("text"), QCoreApplication::translate("ConfigureUi", theme.name)},
            {QStringLiteral("value"), QString::fromUtf8(theme.id)}});
    }
    return list;
}

QVariantList QuickStartModel::languages() const {
    QVariantList list;
    list.push_back(QVariantMap{{QStringLiteral("text"), tr("<System>")},
                               {QStringLiteral("value"), QString{}}});
    list.push_back(QVariantMap{{QStringLiteral("text"), tr("English")},
                               {QStringLiteral("value"), QStringLiteral("en")}});
    QSet<QString> seen_locales;
    seen_locales.insert(QStringLiteral("en"));
    for (const QString& dir_path : LanguageSearchDirectories()) {
        if (!dir_path.startsWith(QLatin1Char{':'}) && !QDir(dir_path).exists()) {
            continue;
        }
        QDirIterator it(dir_path, {QStringLiteral("*.qm")}, QDir::Files);
        while (it.hasNext()) {
            it.next();
            const QString locale = it.fileInfo().completeBaseName();
            if (seen_locales.contains(locale)) {
                continue;
            }
            const QLocale loc(locale);
            if (loc.language() == QLocale::C) {
                continue;
            }
            seen_locales.insert(locale);
            list.push_back(QVariantMap{
                {QStringLiteral("text"),
                 QStringLiteral("%1 (%2)")
                     .arg(QLocale::languageToString(loc.language()),
                          QLocale::territoryToString(loc.territory()))},
                {QStringLiteral("value"), locale}});
        }
    }
    return list;
}

QVariantList QuickStartModel::graphicsPaths() const {
    return {
        QVariantMap{{QStringLiteral("text"), tr("Emulated GPU")},
                    {QStringLiteral("value"),
                     static_cast<int>(Settings::GraphicsPath::Emulated)}},
        QVariantMap{{QStringLiteral("text"), tr("NVN (VTX-HLE)")},
                    {QStringLiteral("value"), static_cast<int>(Settings::GraphicsPath::Hle)}},
    };
}

QVariantList QuickStartModel::consoleModes() const {
    return {
        QVariantMap{{QStringLiteral("text"), tr("Docked")},
                    {QStringLiteral("value"), static_cast<int>(Settings::ConsoleMode::Docked)}},
        QVariantMap{{QStringLiteral("text"), tr("Handheld")},
                    {QStringLiteral("value"), static_cast<int>(Settings::ConsoleMode::Handheld)}},
    };
}

QVariantList QuickStartModel::emulators() const {
    return emulators_;
}

QVariantList QuickStartModel::gameFolders() const {
    return game_folders_;
}

QVariantList QuickStartModel::games() const {
    return games_;
}

QVariantList QuickStartModel::controllers() const {
    return controllers_;
}

QString QuickStartModel::gamesSummary() const {
    return games_summary_;
}

bool QuickStartModel::scanning() const {
    return scanning_;
}

bool QuickStartModel::keysPresent() const {
    return keys_present_;
}

QString QuickStartModel::firmwareVersion() const {
    return firmware_version_;
}

QString QuickStartModel::profileName() const {
    return setup.profile_name ? setup.profile_name() : QString{};
}

QString QuickStartModel::activeController() const {
    return active_controller_;
}

QString QuickStartModel::baseTheme() const {
    return base_theme_;
}

QString QuickStartModel::language() const {
    return QString::fromStdString(UISettings::values.language.GetValue());
}

int QuickStartModel::graphicsPath() const {
    return static_cast<int>(Settings::values.graphics_path.GetValue());
}

int QuickStartModel::consoleMode() const {
    return static_cast<int>(Settings::values.use_docked_mode.GetValue());
}

QString QuickStartModel::importHint() const {
    switch (static_cast<MigrationWorker::MigrationStrategy>(import_strategy_)) {
    case MigrationWorker::MigrationStrategy::Move:
        return tr("Moves the data and keeps a backup of both profiles beside the new one.");
    case MigrationWorker::MigrationStrategy::Link:
        return tr("Shares the other emulator's folder with Eglantine. Changes in one app appear in "
                  "the other. Shader cache is not cleared.");
    case MigrationWorker::MigrationStrategy::Copy:
    default:
        return tr("Copies the other emulator's data. Its folder stays untouched and this uses "
                  "the most space.");
    }
}

bool QuickStartModel::importing() const {
    return importing_;
}

bool QuickStartModel::importDone() const {
    return import_done_;
}

bool QuickStartModel::clearShadersEnabled() const {
    return !importing_ && !import_done_ &&
           static_cast<MigrationWorker::MigrationStrategy>(import_strategy_) !=
               MigrationWorker::MigrationStrategy::Link;
}

QString QuickStartModel::importStatus() const {
    return import_status_;
}

void QuickStartModel::refreshGames() {
    QVariantList folders;
    const QList<QuickStartFolder> folder_list =
        setup.game_folders ? setup.game_folders() : QList<QuickStartFolder>{};
    for (const auto& folder : folder_list) {
        folders.push_back(QVariantMap{{QStringLiteral("path"), folder.path},
                                      {QStringLiteral("label"), folder.label},
                                      {QStringLiteral("deepScan"), folder.deep_scan},
                                      {QStringLiteral("builtIn"), folder.built_in}});
    }
    game_folders_ = folders;
    emit gameFoldersChanged();

    scanning_ = setup.games_scanning && setup.games_scanning();
    QVariantList found_games;
    const QList<QuickStartGame> found = setup.games ? setup.games() : QList<QuickStartGame>{};
    for (const auto& game : found) {
        found_games.push_back(QVariantMap{
            {QStringLiteral("title"),
             game.title.isEmpty() ? QFileInfo(game.path).fileName() : game.title},
            {QStringLiteral("path"), QDir::toNativeSeparators(game.path)}});
    }
    games_ = found_games;
    if (scanning_) {
        games_summary_ = tr("Scanning for games...");
    } else if (found.isEmpty()) {
        games_summary_ =
            tr("No games discovered yet. Add a folder that contains your games.");
    } else if (found.size() == 1) {
        games_summary_ = tr("1 game discovered");
    } else {
        games_summary_ = tr("%1 games discovered").arg(found.size());
    }
    emit gamesChanged();
}

void QuickStartModel::refreshControllers() {
    QVariantList list;
    const QList<QuickStartController> found =
        setup.controllers ? setup.controllers() : QList<QuickStartController>{};
    if (found.isEmpty()) {
        list.push_back(QVariantMap{{QStringLiteral("text"), tr("Keyboard only")},
                                   {QStringLiteral("value"), QStringLiteral("keyboard_only")},
                                   {QStringLiteral("icon"), QStringLiteral("keyboard")}});
    }
    for (const auto& controller : found) {
        const bool keyboard = controller.id == QStringLiteral("keyboard_only") ||
                              controller.id == QStringLiteral("keyboard_mouse");
        list.push_back(QVariantMap{
            {QStringLiteral("text"), controller.name},
            {QStringLiteral("value"), controller.id},
            {QStringLiteral("icon"),
             keyboard ? QStringLiteral("keyboard") : QStringLiteral("gamepad-2")}});
    }
    controllers_ = list;
    emit controllersChanged();
}

void QuickStartModel::refreshContent() {
    keys_present_ = setup.keys_present && setup.keys_present();
    firmware_version_ = setup.firmware_version ? setup.firmware_version() : QString{};
    emit contentChanged();
}

void QuickStartModel::setFolderDeepScan(const QString& path, bool deep_scan) {
    if (!setup.set_game_folder_deep_scan) {
        return;
    }
    setup.set_game_folder_deep_scan(path, deep_scan);
}

void QuickStartModel::addGameFolder() {
    const QString folder = QFileDialog::getExistingDirectory(window, tr("Select Game Folder"));
    if (folder.isEmpty() || !setup.add_game_folder) {
        return;
    }
    setup.add_game_folder(folder);
    refreshGames();
}

void QuickStartModel::setImportStrategy(int strategy) {
    if (import_strategy_ == strategy) {
        return;
    }
    import_strategy_ = strategy;
    emit importStateChanged();
}

void QuickStartModel::startImport(int emulator_index, int strategy, bool clear_shaders) {
    if (importing_ || import_done_ || !setup.import_emulator) {
        return;
    }
    importing_ = true;
    import_status_ = tr("Importing data, this may take a while...");
    emit importStateChanged();
    QPointer<QuickStartModel> self(this);
    setup.import_emulator(
        emulator_index, static_cast<MigrationWorker::MigrationStrategy>(strategy),
        clear_shaders, [self](bool ok, const QString& message) {
            if (!self) {
                return;
            }
            self->importing_ = false;
            self->import_done_ = ok;
            self->import_status_ = message;
            if (ok) {
                self->refreshGames();
                self->refreshContent();
            }
            emit self->importStateChanged();
        });
}

void QuickStartModel::installKeys() {
    if (!setup.install_keys) {
        return;
    }
    setup.install_keys(window);
    refreshContent();
    refreshGames();
}

void QuickStartModel::installFirmwareFolder() {
    if (!setup.install_firmware_folder) {
        return;
    }
    setup.install_firmware_folder(window);
    refreshContent();
}

void QuickStartModel::installFirmwareZip() {
    if (!setup.install_firmware_zip) {
        return;
    }
    setup.install_firmware_zip(window);
    refreshContent();
}

void QuickStartModel::previewTheme(const QString& theme_id) {
    if (setup.preview_theme) {
        setup.preview_theme(theme_id);
    }
}

void QuickStartModel::finish(const QString& theme, const QString& language, int graphics_path,
                             int console_mode, const QString& profile_name,
                             const QString& controller_id) {
    QuickStartResult value;
    value.theme = theme.toStdString();
    value.language = language.toStdString();
    value.graphics_path = static_cast<Settings::GraphicsPath>(graphics_path);
    value.console_mode = static_cast<Settings::ConsoleMode>(console_mode);
    value.profile_name = profile_name.trimmed();
    value.controller_id = controller_id == initial_controller_ ? QString{} : controller_id;
    result_ = value;
    if (setup.apply) {
        setup.apply(value);
    }
    emit finished();
}

void QuickStartModel::skip() {
    if (setup.preview_theme && !base_theme_.isEmpty()) {
        setup.preview_theme(base_theme_);
    }
    emit skipped();
}
