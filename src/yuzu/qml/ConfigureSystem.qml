// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    spacing: theme.contentPadding

    SettingsCard {
        title: qsTr("Console")

        SettingsRows { model: page.systemRows }

        Text {
            visible: page.localeWarning.length > 0
            width: parent.width
            text: page.localeWarning
            color: theme.warning
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }
    }

    SettingsCard {
        title: qsTr("Emulation & Speed")

        SettingsRows { model: page.coreRows }
    }

    Item {
        width: 1
        height: 12
    }
}
