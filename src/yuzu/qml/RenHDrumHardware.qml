// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    readonly property color mutedText: Qt.rgba((theme.text.r * 3 + theme.window.r) / 4,
                                               (theme.text.g * 3 + theme.window.g) / 4,
                                               (theme.text.b * 3 + theme.window.b) / 4, 1)

    implicitWidth: 620
    implicitHeight: 340
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border
            clip: true

            ListView {
                id: table
                anchors.fill: parent
                anchors.margins: 1
                model: hardware.devices
                boundsBehavior: Flickable.StopAtBounds
                C.ScrollBar.vertical: C.ScrollBar {}

                readonly property real idWidth: 90
                readonly property real nameWidth: 220

                header: Rectangle {
                    width: table.width
                    height: 28
                    color: theme.button

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 8

                        Repeater {
                            model: [
                                { text: qsTr("VID:PID"), width: table.idWidth },
                                { text: qsTr("Controller"), width: table.nameWidth },
                                { text: qsTr("Supported features"), width: table.width - table.idWidth - table.nameWidth - 8 }
                            ]

                            delegate: Text {
                                required property var modelData

                                width: modelData.width
                                height: 28
                                text: modelData.text
                                color: theme.buttonText
                                font.pixelSize: theme.fontSize
                                font.bold: true
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                            }
                        }
                    }
                }

                delegate: Rectangle {
                    id: deviceRow

                    required property var modelData
                    required property int index

                    width: table.width
                    height: Math.max(26, featuresText.implicitHeight + 8)
                    color: index % 2 === 0 ? theme.base : theme.alternateBase

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 8

                        Text {
                            width: table.idWidth
                            height: parent.height
                            text: deviceRow.modelData.id
                            color: theme.text
                            font.pixelSize: theme.fontSize
                            font.family: "monospace"
                            verticalAlignment: Text.AlignVCenter
                        }

                        Text {
                            width: table.nameWidth
                            height: parent.height
                            text: deviceRow.modelData.name
                            color: theme.text
                            font.pixelSize: theme.fontSize
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }

                        Text {
                            id: featuresText
                            width: table.width - table.idWidth - table.nameWidth - 8
                            height: parent.height
                            text: deviceRow.modelData.features
                            color: theme.text
                            font.pixelSize: theme.fontSize
                            verticalAlignment: Text.AlignVCenter
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("Third-party controllers that advertise a compatible mode still need the appropriate hardware inside: the compatible mode makes the emulator try, it does not give the controller the motors.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Text {
            Layout.fillWidth: true
            Layout.topMargin: 4
            text: qsTr("<i>* Nintendo Switch 2 controllers (Joy-Con 2 L/R 057e:2067/2066 and Pro Controller 2 057e:2069) are driven directly by the built-in native switch2_native HD Rumble 2 engine (BLE + wired USB 5 ms).</i>")
            textFormat: Text.StyledText
            color: root.mutedText
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "closeButton"
                text: qsTr("Close")
                onClicked: dialog.accept()
            }
        }
    }
}
