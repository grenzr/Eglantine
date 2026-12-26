// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    spacing: 12

    SettingsCard {
        title: qsTr("Hacks")

        Text {
            width: parent.width
            text: qsTr("Changing these options from their default may cause issues. Novitii cavete!")
            color: theme.disabledText
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: page.hackRows
            delegate: SettingRow {
                required property var modelData
                row: modelData
            }
        }
    }

    SettingsCard {
        title: qsTr("Vulkan Extensions")

        Repeater {
            model: page.extensionRows
            delegate: SettingRow {
                required property var modelData
                row: modelData
            }
        }
    }

    Item {
        width: 1
        height: 12
    }
}
