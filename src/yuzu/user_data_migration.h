// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version

#pragma once

#include <QMainWindow>

class QtConfig;

class UserDataMigrator {
public:
    static void RecoverPendingImport();
    static void ReconcileLegacyPaths(QMainWindow* main_window, QtConfig& config);
};
