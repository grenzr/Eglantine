// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 560
    implicitHeight: 480
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Text {
            Layout.fillWidth: true
            text: qsTr("Press any controller button to vibrate the controller.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Vibration")

            GridLayout {
                width: parent.width
                columns: 4
                columnSpacing: 8
                rowSpacing: 8

                Repeater {
                    model: 8

                    delegate: Rectangle {
                        id: playerBox

                        required property int index
                        readonly property var player: vibration.players[index]

                        Layout.fillWidth: true
                        implicitHeight: playerColumn.implicitHeight + 16
                        radius: theme.compactRadius
                        color: "transparent"
                        border.width: 1
                        border.color: theme.border

                        ColumnLayout {
                            id: playerColumn
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 6

                            SettingsCheckBox {
                                objectName: "vibrationGroupPlayer" + (playerBox.index + 1)
                                Layout.fillWidth: true
                                text: qsTr("Player %1").arg(playerBox.index + 1)
                                checked: playerBox.player.enabled
                                onToggled: vibration.setPlayerEnabled(playerBox.index, checked)
                            }

                            SettingsSpinBox {
                                objectName: "vibrationSpinPlayer" + (playerBox.index + 1)
                                Layout.fillWidth: true
                                enabled: playerBox.player.enabled
                                from: 1
                                to: 150
                                suffix: qsTr("%")
                                value: playerBox.player.strength
                                onValueModified: function(value) {
                                    vibration.setPlayerStrength(playerBox.index, value);
                                }
                            }
                        }
                    }
                }
            }
        }

        SettingsRadioButton {
            id: regularRadio
            objectName: "regularRumbleRadio"
            Layout.fillWidth: true
            text: qsTr("Regular rumble")
            checked: !vibration.hdRumble
            onToggled: if (checked) vibration.hdRumble = false
        }

        SettingsCheckBox {
            objectName: "checkBoxAccurateVibration"
            Layout.fillWidth: true
            Layout.leftMargin: 20
            enabled: regularRadio.checked && vibration.accurateVibrationEditable
            text: qsTr("Enable Accurate Vibration")
            toolTip: vibration.hdRumbleBuilt
                     ? qsTr("Not used while HD Rumble is on: the HD Rumble engine paces packets itself.\nOtherwise, off drops vibrations that arrive less than 15 ms apart.")
                     : ""
            tooltipHost: root
            checked: vibration.accurateVibration
            onToggled: vibration.accurateVibration = checked
        }

        SettingsRadioButton {
            id: hdRadio
            objectName: "hdRumbleRadio"
            Layout.fillWidth: true
            visible: vibration.hdRumbleBuilt
            text: qsTr("HD rumble")
            checked: vibration.hdRumble
            onToggled: if (checked) vibration.hdRumble = true
        }

        SettingsButton {
            objectName: "hdRumbleSettingsButton"
            Layout.leftMargin: 20
            visible: vibration.hdRumbleBuilt
            enabled: hdRadio.checked
            text: qsTr("RenHDrum settings")
            toolTip: qsTr("HD Rumble for Pro Controller / Joy-Con and DualSense haptics (RenHDrum).")
            tooltipHost: root
            onClicked: vibration.openHdRumbleSettings()
        }

        Item {
            Layout.fillHeight: true
        }

        DialogActions {
            targetDialog: dialog
        }
    }
}
