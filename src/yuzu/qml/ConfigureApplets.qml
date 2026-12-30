// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    spacing: theme.contentPadding

    SettingsCard {
        title: qsTr("Applet mode preference")

        SettingsRows { model: page.rows }
    }

    Item {
        width: 1
        height: 12
    }
}
