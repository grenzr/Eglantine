// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <string>

#include <QPixmap>
#include <QString>
#include <QStringList>

#include "common/settings.h"
#include "common/settings_enums.h"
#include "yuzu/migration_worker.h"

struct QuickStartEmulator {
    int index{};
    QString name;
    QString path;
};

struct QuickStartGame {
    QString title;
    QString path;
    QPixmap icon;
};

struct QuickStartFolder {
    QString path;
    QString label;
    bool deep_scan{};
    bool built_in{};
};

struct QuickStartController {
    QString id;
    QString name;
};

struct QuickStartResult {
    std::string theme;
    std::string language;
    Settings::GraphicsPath graphics_path{Settings::GraphicsPath::Emulated};
    Settings::ConsoleMode console_mode{Settings::ConsoleMode::Docked};
    QString profile_name;
    QString controller_id;
};

struct QuickStartSetup {
    QString version;
    std::function<QList<QuickStartEmulator>()> emulators;
    std::function<void(int, MigrationWorker::MigrationStrategy, bool,
                       std::function<void(bool, const QString&)>)>
        import_emulator;
    std::function<QList<QuickStartFolder>()> game_folders;
    std::function<void(const QString&)> add_game_folder;
    std::function<void(const QString&, bool)> set_game_folder_deep_scan;
    std::function<QList<QuickStartGame>()> games;
    std::function<bool()> games_scanning;
    std::function<QList<QuickStartController>()> controllers;
    std::function<QString()> active_controller;
    std::function<QString()> profile_name;
    std::function<bool()> keys_present;
    std::function<QString()> firmware_version;
    std::function<void(QWidget*)> install_keys;
    std::function<void(QWidget*)> install_firmware_folder;
    std::function<void(QWidget*)> install_firmware_zip;
    std::function<void(const QString&)> preview_theme;
    std::function<void(const QuickStartResult&)> apply;
};
