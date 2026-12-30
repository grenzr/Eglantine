// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 480
    implicitHeight: 240
    color: theme.window
    focus: true

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            Text {
                Layout.alignment: Qt.AlignTop
                text: "\u26A0"
                color: theme.warning
                font.pixelSize: 28
            }

            Text {
                Layout.fillWidth: true
                Layout.minimumWidth: 360
                Layout.alignment: Qt.AlignTop
                text: qsTr("No compatible controller was detected. HD Rumble needs a controller with the appropriate HD Rumble (or equivalent) hardware to work. 3rd-party controllers may work if you switch them to the correct mode, but may still lack the ability to reproduce accurate fidelity.\nThis is a hardware-dependent feature! Check with your controller's manufacturer to see if it supports HD Rumble or one of its equivalents. Only 1st-party hardware is officially supported.")
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            SettingsButton {
                objectName: "supportedHardwareButton"
                text: qsTr("Supported hardware")
                onClicked: warning.showSupportedHardware()
            }

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "understandButton"
                enabled: warning.countdown === 0
                text: warning.countdown > 0 ? qsTr("I understand (%1)").arg(warning.countdown)
                                            : qsTr("I understand")
                onClicked: warning.confirm()
            }
        }
    }
}
