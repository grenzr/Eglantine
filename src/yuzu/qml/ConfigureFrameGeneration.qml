// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    spacing: theme.contentPadding

    SettingsCard {
        title: qsTr("Frame Generation")
        subtitle: qsTr("Inserts generated frames between rendered frames for smoother motion at the cost of some latency and artifacts around fast-moving edges.")

        SettingsRows { model: page.rows }
    }

    Item {
        width: 1
        height: 12
    }
}
