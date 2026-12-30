// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    readonly property var options: perGameInput.profileOptions.map(name => ({ text: name }))
    readonly property var sw2MouseHandOptions: perGameInput.sw2MouseHandOptions.map(name => ({ text: name }))
    readonly property var sw2ActionOptions: perGameInput.sw2ActionOptions.map(name => ({ text: name }))

    color: theme.window

    SettingsPage {
        anchors.fill: parent

        SettingsCard {
            title: qsTr("Input Profiles")
            spacing: 8

            Repeater {
                model: 8

                delegate: RowLayout {
                    id: playerRow

                    required property int index

                    width: parent ? parent.width : 0
                    spacing: 8

                    Text {
                        Layout.preferredWidth: 160
                        text: qsTr("Player %1 profile").arg(playerRow.index + 1)
                        color: theme.text
                        font.pixelSize: theme.fontSize
                    }

                    SettingsComboBox {
                        objectName: "profilePlayer" + (playerRow.index + 1)
                        Layout.fillWidth: true
                        options: root.options
                        currentIndex: perGameInput.selections[playerRow.index]
                        onActivated: function(index) {
                            perGameInput.setSelection(playerRow.index, index);
                        }
                    }
                }
            }
        }

        Item {
            width: 1
            height: 12
        }

        SettingsCard {
            objectName: "switch2PerGameCard"
            visible: perGameInput.sw2Available
            title: qsTr("Switch 2 Per-Game Overrides")
            spacing: 8

            SettingsCheckBox {
                objectName: "sw2OverrideCheck"
                width: parent.width
                text: qsTr("Override Global Switch 2 Mouse && GL/GR/C Settings")
                checked: perGameInput.sw2Override
                onToggled: perGameInput.setSw2Override(checked)
            }

            SettingsCheckBox {
                objectName: "sw2MouseEnabledCheck"
                width: parent.width
                enabled: perGameInput.sw2Override
                text: qsTr("Enable Joy-Con 2 Optical Mouse")
                checked: perGameInput.sw2Settings.mouseEnabled ?? true
                onToggled: perGameInput.setSw2Bool("mouseEnabled", checked)
            }

            Column {
                width: parent.width
                spacing: 4

                Text {
                    text: qsTr("Active Mouse Hand:")
                    color: perGameInput.sw2Override ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }

                SettingsComboBox {
                    width: parent.width
                    enabled: perGameInput.sw2Override
                    options: root.sw2MouseHandOptions
                    currentIndex: perGameInput.sw2Settings.mouseHand ?? 0
                    onActivated: function(index) {
                        perGameInput.setSw2Int("mouseHand", index);
                    }
                }
            }

            Column {
                width: parent.width
                spacing: 4

                Text {
                    text: qsTr("Mouse Sensitivity:")
                    color: perGameInput.sw2Override ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }

                RowLayout {
                    width: parent.width
                    spacing: 8

                    SettingsSlider {
                        Layout.fillWidth: true
                        enabled: perGameInput.sw2Override
                        from: 1
                        to: 1000
                        stepSize: 1
                        snapMode: C.Slider.SnapAlways
                        value: perGameInput.sw2Settings.mouseSensitivity ?? 100
                        onMoved: perGameInput.setSw2Int("mouseSensitivity", Math.round(value))
                    }

                    Text {
                        Layout.preferredWidth: 44
                        text: qsTr("%1x").arg(((perGameInput.sw2Settings.mouseSensitivity ?? 100) / 100.0).toFixed(2))
                        color: perGameInput.sw2Override ? theme.text : theme.disabledText
                        font.pixelSize: theme.fontSize
                        horizontalAlignment: Text.AlignRight
                    }
                }
            }

            Column {
                width: parent.width
                spacing: 4

                Text {
                    text: qsTr("GL Remap:")
                    color: perGameInput.sw2Override ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }

                SettingsComboBox {
                    width: parent.width
                    enabled: perGameInput.sw2Override
                    options: root.sw2ActionOptions
                    currentIndex: perGameInput.sw2Settings.glAction ?? 0
                    onActivated: function(index) {
                        perGameInput.setSw2Int("glAction", index);
                    }
                }
            }

            Column {
                width: parent.width
                spacing: 4

                Text {
                    text: qsTr("GR Remap:")
                    color: perGameInput.sw2Override ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }

                SettingsComboBox {
                    width: parent.width
                    enabled: perGameInput.sw2Override
                    options: root.sw2ActionOptions
                    currentIndex: perGameInput.sw2Settings.grAction ?? 0
                    onActivated: function(index) {
                        perGameInput.setSw2Int("grAction", index);
                    }
                }
            }

            Column {
                width: parent.width
                spacing: 4

                Text {
                    text: qsTr("C Remap:")
                    color: perGameInput.sw2Override ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }

                SettingsComboBox {
                    width: parent.width
                    enabled: perGameInput.sw2Override
                    options: root.sw2ActionOptions
                    currentIndex: perGameInput.sw2Settings.cAction ?? 0
                    onActivated: function(index) {
                        perGameInput.setSw2Int("cAction", index);
                    }
                }
            }
        }

        Item {
            width: 1
            height: 12
        }
    }
}
