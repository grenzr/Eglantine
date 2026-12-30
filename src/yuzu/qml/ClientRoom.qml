// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 807
    implicitHeight: 432
    color: theme.window

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 9
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Text {
                objectName: "description"
                Layout.fillWidth: true
                text: clientRoom.description
                color: theme.text
                font.pixelSize: theme.fontSize
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }

            SettingsButton {
                objectName: "moderationButton"
                visible: clientRoom.moderator
                text: qsTr("Moderation...")
                onClicked: clientRoom.openModeration()
            }

            SettingsButton {
                objectName: "disconnectButton"
                enabled: clientRoom.connected
                text: qsTr("Leave Room")
                onClicked: clientRoom.disconnectFromRoom()
            }
        }

        ChatRoomView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            chat: clientRoom.chat
        }
    }
}
