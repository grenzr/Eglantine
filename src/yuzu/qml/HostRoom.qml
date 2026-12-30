// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: 640
    implicitHeight: 300
    color: theme.window

    Keys.onEscapePressed: dialog.reject()

    Connections {
        target: hostRoom
        function onFocusUsername() {
            usernameField.forceActiveFocus();
            usernameField.selectAll();
        }
    }

    component FieldLabel: FormLabel {
        horizontalAlignment: Text.AlignRight
        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 16

            GridLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                columns: 2
                columnSpacing: 8
                rowSpacing: 8

                FieldLabel {
                    text: qsTr("Room Name")
                }
                SettingsTextField {
                    id: roomNameField
                    objectName: "roomName"
                    Layout.fillWidth: true
                    focus: true
                    maximumLength: 50
                    validator: hostRoom.roomNameValidator
                    text: hostRoom.roomName
                    onTextEdited: hostRoom.roomName = text
                    onAccepted: hostRoom.host()
                }

                FieldLabel {
                    text: qsTr("Preferred Game")
                }
                SettingsComboBox {
                    objectName: "gameList"
                    Layout.fillWidth: true
                    options: hostRoom.gameOptions
                    currentIndex: hostRoom.gameIndex
                    onActivated: function(index) {
                        hostRoom.gameIndex = index;
                    }
                }

                FieldLabel {
                    text: qsTr("Max Players")
                }
                SettingsSpinBox {
                    objectName: "maxPlayers"
                    Layout.fillWidth: true
                    from: 2
                    to: 16
                    value: hostRoom.maxPlayers
                    onValueModified: function(value) {
                        hostRoom.maxPlayers = value;
                    }
                }
            }

            GridLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                columns: 2
                columnSpacing: 8
                rowSpacing: 8

                FieldLabel {
                    text: qsTr("Username")
                }
                SettingsTextField {
                    id: usernameField
                    objectName: "username"
                    Layout.fillWidth: true
                    validator: hostRoom.nicknameValidator
                    text: hostRoom.username
                    onTextEdited: hostRoom.username = text
                    onAccepted: hostRoom.host()
                }

                FieldLabel {
                    text: qsTr("Password")
                }
                SettingsTextField {
                    objectName: "password"
                    Layout.fillWidth: true
                    echoMode: TextInput.PasswordEchoOnEdit
                    placeholderText: qsTr("(Leave blank for open game)")
                    text: hostRoom.password
                    onTextEdited: hostRoom.password = text
                    onAccepted: hostRoom.host()
                }

                FieldLabel {
                    text: qsTr("Port")
                }
                SettingsTextField {
                    objectName: "port"
                    Layout.fillWidth: true
                    maximumLength: 5
                    inputMethodHints: Qt.ImhDigitsOnly
                    placeholderText: String(hostRoom.defaultPort)
                    validator: hostRoom.portValidator
                    text: hostRoom.port
                    onTextEdited: hostRoom.portEdited(text)
                    onAccepted: hostRoom.host()
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            FieldLabel {
                text: qsTr("Room Description")
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 6
            }

            C.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 60

                background: Rectangle {
                    radius: theme.controlRadius
                    color: theme.base
                    border.width: descriptionField.activeFocus ? 2 : 1
                    border.color: descriptionField.activeFocus ? theme.highlight : theme.border
                }

                C.TextArea {
                    id: descriptionField
                    objectName: "roomDescription"
                    text: hostRoom.description
                    color: theme.text
                    selectionColor: theme.highlight
                    selectedTextColor: theme.highlightedText
                    font.pixelSize: theme.fontSize
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    background: null
                    onTextChanged: {
                        if (text !== hostRoom.description) {
                            hostRoom.description = text;
                        }
                    }
                }
            }

            FittedCheckBox {
                objectName: "loadBanList"
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 6
                text: qsTr("Load Previous Ban List")
                checked: hostRoom.loadBanList
                onToggled: hostRoom.loadBanList = checked
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            SettingsComboBox {
                objectName: "hostType"
                Layout.preferredWidth: 140
                options: [
                    { text: qsTr("Public") },
                    { text: qsTr("Unlisted") }
                ]
                currentIndex: hostRoom.hostType
                onActivated: function(index) {
                    hostRoom.hostType = index;
                }
            }

            SettingsButton {
                objectName: "hostButton"
                text: qsTr("Host Room")
                enabled: !hostRoom.hosting
                onClicked: hostRoom.host()
            }
        }
    }
}
