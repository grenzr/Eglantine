// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 380
    implicitHeight: 420
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Text {
            Layout.fillWidth: true
            text: qsTr("To use Ring-Con, configure player 1 as right Joy-Con (both physical and emulated), and player 2 as left Joy-Con (left physical and dual emulated) before starting the game.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Virtual Ring Sensor Parameters")
            spacing: 8

            RowLayout {
                width: parent.width
                spacing: 8

                Repeater {
                    model: [qsTr("Pull"), qsTr("Push")]

                    delegate: InputBindingButton {
                        required property string modelData
                        required property int index

                        objectName: index === 0 ? "buttonRingAnalogPull" : "buttonRingAnalogPush"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        label: modelData
                        text: ringcon.analogTexts[index] ?? ""
                        onClicked: ringcon.configureAnalog(index)
                        onMenuRequested: function(globalX, globalY) {
                            ringcon.showAnalogMenu(index, globalX, globalY);
                        }
                    }
                }
            }

            Text {
                objectName: "labelRingAnalogDeadzone"
                text: qsTr("Deadzone: %1%").arg(ringcon.deadzone)
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsSlider {
                objectName: "sliderRingAnalogDeadzone"
                width: parent.width
                from: 0
                to: 100
                stepSize: 1
                value: ringcon.deadzone
                onMoved: ringcon.deadzone = Math.round(value)
            }
        }

        SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Direct Joycon Driver")
            spacing: 8

            GridLayout {
                width: parent.width
                columns: 2
                columnSpacing: 10
                rowSpacing: 6

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Enable Ring Input")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }

                SettingsButton {
                    objectName: "enableRingControllerButton"
                    Layout.preferredWidth: 110
                    enabled: ringcon.enableButtonEnabled
                    text: ringcon.enableText
                    onClicked: ringcon.enableRingController()
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Ring Sensor Value")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }

                Text {
                    objectName: "ringControllerSensorValue"
                    Layout.preferredWidth: 110
                    horizontalAlignment: Text.AlignHCenter
                    text: ringcon.sensorText
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }
            }
        }

        Item {
            Layout.fillHeight: true
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            SettingsButton {
                objectName: "restoreDefaultsButton"
                text: qsTr("Restore Defaults")
                onClicked: ringcon.restoreDefaults()
            }

            DialogActions {
                targetDialog: dialog
            }
        }
    }
}
