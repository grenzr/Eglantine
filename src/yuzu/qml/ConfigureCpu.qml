// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    spacing: theme.contentPadding

    SettingsCard {
        visible: page.cpuRows.length > 0
        title: qsTr("CPU")

        SettingsRows { model: page.cpuRows }
    }

    SettingsCard {
        visible: page.memoryRows.length > 0
        title: qsTr("Clocks & Memory")

        SettingsRows { model: page.memoryRows }
    }

    Item {
        width: 1
        height: 12
    }
}
