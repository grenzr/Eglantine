// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    id: pageRoot

    spacing: theme.contentPadding

    SettingsCard {
        visible: page.behaviorRows.length > 0
        title: qsTr("Behavior & Startup")

        SettingsRows { model: page.behaviorRows }
    }

    SettingsCard {
        visible: page.platformRows.length > 0
        title: qsTr("Platform & Migration")

        SettingsRows { model: page.platformRows }
    }

    SettingsCard {
        visible: page.canReset
        title: qsTr("Reset")
        subtitle: qsTr("Resets all global and per-game settings to defaults without deleting game directories, profiles, or input profiles.")
        spacing: 8

        SettingsButton {
            text: qsTr("Reset All Settings")
            onClicked: page.resetDefaults()
        }
    }

    Item {
        width: 1
        height: 12
    }
}
