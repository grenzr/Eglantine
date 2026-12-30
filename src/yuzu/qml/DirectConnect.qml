// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 480
    implicitHeight: 150
    color: theme.window

    Keys.onEscapePressed: dialog.reject()

    Connections {
        target: directConnect
        function onFocusNickname() {
            nicknameField.forceActiveFocus();
            nicknameField.selectAll();
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FormLabel {
                text: qsTr("Server Address")
            }
            SettingsTextField {
                objectName: "ip"
                Layout.fillWidth: true
                focus: true
                maximumLength: 253
                toolTip: qsTr("Server address of the host")
                tooltipHost: root
                validator: directConnect.ipValidator
                text: directConnect.ip
                onTextEdited: directConnect.ip = text
                onAccepted: directConnect.connectToRoom()
            }

            FormLabel {
                text: qsTr("Port")
            }
            SettingsTextField {
                objectName: "port"
                Layout.preferredWidth: 70
                maximumLength: 5
                inputMethodHints: Qt.ImhDigitsOnly
                placeholderText: String(directConnect.defaultPort)
                toolTip: qsTr("Port number the host is listening on")
                tooltipHost: root
                validator: directConnect.portValidator
                text: directConnect.port
                onTextEdited: directConnect.port = text
                onAccepted: directConnect.connectToRoom()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FormLabel {
                text: qsTr("Nickname")
            }
            SettingsTextField {
                id: nicknameField
                objectName: "nickname"
                Layout.fillWidth: true
                maximumLength: 20
                validator: directConnect.nicknameValidator
                text: directConnect.nickname
                onTextEdited: directConnect.nickname = text
                onAccepted: directConnect.connectToRoom()
            }

            FormLabel {
                text: qsTr("Password")
            }
            SettingsTextField {
                objectName: "password"
                Layout.fillWidth: true
                text: directConnect.password
                onTextEdited: directConnect.password = text
                onAccepted: directConnect.connectToRoom()
            }
        }

        Item {
            Layout.fillHeight: true
        }

        RowLayout {
            Layout.fillWidth: true

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "connectButton"
                text: directConnect.connecting ? qsTr("Connecting") : qsTr("Connect")
                enabled: !directConnect.connecting
                onClicked: directConnect.connectToRoom()
            }
        }
    }
}
