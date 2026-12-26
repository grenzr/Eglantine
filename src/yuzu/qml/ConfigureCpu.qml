// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    spacing: 12

    SettingsCard {
        title: qsTr("General")

        Repeater {
            model: page.accuracyRows
            delegate: SettingRow {
                required property var modelData
                row: modelData
            }
        }

        Text {
            width: parent.width
            visible: true
            text: qsTr("We recommend setting accuracy to \"Auto\".")
            color: theme.disabledText
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: page.generalRows
            delegate: SettingRow {
                required property var modelData
                row: modelData
            }
        }
    }

    SettingsCard {
        visible: page.showBackend
        title: qsTr("CPU Backend")

        Repeater {
            model: page.backendRows
            delegate: SettingRow {
                required property var modelData
                row: modelData
            }
        }
    }

    SettingsCard {
        visible: page.unsafeVisible
        title: qsTr("Unsafe CPU Optimization Settings")

        Text {
            width: parent.width
            text: qsTr("These settings reduce accuracy for speed.")
            color: theme.disabledText
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: page.unsafeRows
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
