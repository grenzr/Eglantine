// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Repeater {
    delegate: SettingRow {
        required property var modelData
        row: modelData
    }
}
