// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    spacing: 12

    SettingsCard {
        title: qsTr("Frame Generation")

        Text {
            width: parent.width
            text: qsTr("Inserts generated frames between the frames a game renders, for smoother motion at the cost of some latency and artifacts around fast-moving edges.")
            color: theme.disabledText
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: page.rows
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
