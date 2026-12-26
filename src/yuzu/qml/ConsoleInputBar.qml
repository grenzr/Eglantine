// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsCard {
    id: root

    property var consoleInput: null
    property var playerPage: null

    width: parent ? parent.width : implicitWidth
    spacing: 0

    RowLayout {
        width: parent.width
        spacing: 6

        Text {
            text: qsTr("Mode")
            color: theme.disabledText
            font.pixelSize: Math.max(9, theme.fontSize - 2)
        }

        SettingsRadioButton {
            text: qsTr("Docked")
            checked: root.consoleInput ? root.consoleInput.consoleDocked : true
            enabled: root.consoleInput ? !root.consoleInput.consoleModeLocked : false
            onClicked: {
                if (root.consoleInput) {
                    root.consoleInput.consoleDocked = true;
                }
            }
        }

        SettingsRadioButton {
            text: qsTr("Handheld")
            checked: root.consoleInput ? !root.consoleInput.consoleDocked : false
            enabled: root.consoleInput ? !root.consoleInput.consoleModeLocked : false
            onClicked: {
                if (root.consoleInput) {
                    root.consoleInput.consoleDocked = false;
                }
            }
        }

        SettingsCheckBox {
            width: 86
            text: qsTr("Vibration")
            checked: root.consoleInput ? root.consoleInput.vibrationEnabled : false
            onToggled: {
                if (root.consoleInput) {
                    root.consoleInput.vibrationEnabled = checked;
                }
            }
        }

        SettingsButton {
            Layout.preferredWidth: 68
            text: qsTr("Configure")
            onClicked: {
                if (root.consoleInput) {
                    root.consoleInput.openVibrationDialog();
                }
            }
        }

        SettingsCheckBox {
            width: 68
            text: qsTr("Motion")
            checked: root.consoleInput ? root.consoleInput.motionEnabled : false
            onToggled: {
                if (root.consoleInput) {
                    root.consoleInput.motionEnabled = checked;
                }
            }
        }

        SettingsButton {
            Layout.preferredWidth: 68
            text: qsTr("Configure")
            onClicked: {
                if (root.consoleInput) {
                    root.consoleInput.openMotionDialog();
                }
            }
        }

        Text {
            text: qsTr("Connected")
            color: theme.disabledText
            font.pixelSize: Math.max(9, theme.fontSize - 2)
        }

        Row {
            spacing: 2

            Repeater {
                model: 8

                delegate: Item {
                    id: connectedDelegate

                    required property int index

                    width: 20
                    height: 30

                    Column {
                        width: parent.width
                        spacing: 0

                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: connectedDelegate.index + 1
                            color: theme.text
                            font.pixelSize: Math.max(9, theme.fontSize - 3)
                        }

                        Item {
                            width: parent.width
                            height: 20

                            SettingsCheckBox {
                                anchors.centerIn: parent
                                text: ""
                                checked: root.consoleInput
                                         ? (root.consoleInput.connectedPlayers[connectedDelegate.index]
                                            ?? false)
                                         : false
                                onToggled: {
                                    if (root.consoleInput) {
                                        root.consoleInput.setPlayerConnected(
                                            connectedDelegate.index, checked);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
        }

        SettingsButton {
            Layout.preferredWidth: 68
            text: qsTr("Defaults")
            enabled: root.playerPage !== null
            onClicked: {
                if (root.playerPage) {
                    root.playerPage.RestoreDefaults();
                }
                if (root.consoleInput) {
                    root.consoleInput.restoreConsoleDefaults();
                }
            }
        }

        SettingsButton {
            Layout.preferredWidth: 64
            text: qsTr("Clear")
            enabled: root.playerPage !== null
            onClicked: {
                if (root.playerPage) {
                    root.playerPage.ClearAll();
                }
            }
        }
    }
}
