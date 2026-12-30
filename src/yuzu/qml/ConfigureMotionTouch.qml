// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: 500
    implicitHeight: 480
    color: theme.window
    focus: true

    Keys.onEscapePressed: motionTouch.cancel()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Touch")
            spacing: 8

            RowLayout {
                width: parent.width
                spacing: 8

                Text {
                    text: qsTr("UDP Calibration:")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }

                Text {
                    objectName: "touchCalibration"
                    Layout.fillWidth: true
                    text: motionTouch.calibrationText
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }

                SettingsButton {
                    objectName: "touchCalibrationConfig"
                    enabled: !motionTouch.calibrating
                    text: motionTouch.calibrating ? qsTr("Configuring") : qsTr("Configure")
                    onClicked: motionTouch.configureTouchCalibration()
                }
            }

            RowLayout {
                width: parent.width
                spacing: 8

                Text {
                    text: qsTr("Touch from button profile:")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }

                SettingsComboBox {
                    objectName: "touchFromButtonMap"
                    Layout.fillWidth: true
                    options: motionTouch.touchMaps.map(name => ({ text: name }))
                    currentIndex: motionTouch.touchMapIndex
                    onActivated: function(index) {
                        motionTouch.touchMapIndex = index;
                    }
                }

                SettingsButton {
                    objectName: "touchFromButtonConfigButton"
                    text: qsTr("Configure")
                    onClicked: motionTouch.configureTouchFromButton()
                }
            }
        }

        SettingsCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            title: qsTr("CemuhookUDP Config")
            spacing: 8

            Text {
                width: parent.width
                text: qsTr("You may use any Cemuhook compatible UDP input source to provide motion and touch input.")
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }

            RowLayout {
                width: parent.width
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 170
                    radius: theme.compactRadius
                    color: theme.base
                    border.width: serverList.activeFocus ? 2 : 1
                    border.color: serverList.activeFocus ? theme.highlight : theme.border
                    clip: true

                    ListView {
                        id: serverList
                        objectName: "udpServerList"
                        anchors.fill: parent
                        anchors.margins: 2
                        model: motionTouch.servers
                        currentIndex: motionTouch.currentServer
                        keyNavigationEnabled: false
                        activeFocusOnTab: true
                        boundsBehavior: Flickable.StopAtBounds
                        C.ScrollBar.vertical: C.ScrollBar {}
                        Keys.onDeletePressed: motionTouch.removeServer()
                        Keys.onUpPressed: motionTouch.currentServer = Math.max(0, motionTouch.currentServer - 1)
                        Keys.onDownPressed: motionTouch.currentServer = Math.min(count - 1, motionTouch.currentServer + 1)

                        delegate: Rectangle {
                            id: serverRow

                            required property string modelData
                            required property int index

                            width: serverList.width
                            height: 26
                            radius: theme.smallRadius
                            color: index === motionTouch.currentServer ? theme.highlight : "transparent"

                            Text {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                verticalAlignment: Text.AlignVCenter
                                text: serverRow.modelData
                                color: serverRow.index === motionTouch.currentServer
                                           ? theme.highlightedText : theme.text
                                font.pixelSize: theme.fontSize
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    serverList.forceActiveFocus();
                                    motionTouch.currentServer = serverRow.index;
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: 200
                    spacing: 6

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 6
                        rowSpacing: 6

                        Text {
                            text: qsTr("Server:")
                            color: theme.text
                            font.pixelSize: theme.fontSize
                        }

                        SettingsTextField {
                            objectName: "udpServer"
                            Layout.fillWidth: true
                            text: motionTouch.serverAddress
                            onTextEdited: motionTouch.serverAddress = text
                        }

                        Text {
                            text: qsTr("Port:")
                            color: theme.text
                            font.pixelSize: theme.fontSize
                        }

                        SettingsTextField {
                            objectName: "udpPort"
                            Layout.fillWidth: true
                            text: motionTouch.serverPort
                            onTextEdited: motionTouch.serverPort = text
                        }
                    }

                    SettingsButton {
                        objectName: "udpTest"
                        Layout.fillWidth: true
                        enabled: !motionTouch.testing
                        text: motionTouch.testing ? qsTr("Testing") : qsTr("Test")
                        onClicked: motionTouch.testServer()
                    }

                    SettingsButton {
                        objectName: "udpAdd"
                        Layout.fillWidth: true
                        text: qsTr("Add Server")
                        onClicked: motionTouch.addServer()
                    }

                    SettingsButton {
                        objectName: "udpRemove"
                        Layout.fillWidth: true
                        text: qsTr("Remove Server")
                        onClicked: motionTouch.removeServer()
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "okButton"
                text: qsTr("OK")
                onClicked: motionTouch.ApplyConfiguration()
            }

            SettingsButton {
                objectName: "cancelButton"
                text: qsTr("Cancel")
                onClicked: motionTouch.cancel()
            }
        }
    }
}
