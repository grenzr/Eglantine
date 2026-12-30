// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 380
    implicitHeight: layout.implicitHeight + 24
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: dialog.confirm()
    Keys.onEnterPressed: dialog.confirm()

    ColumnLayout {
        id: layout
        anchors.fill: parent
        anchors.margins: 12
        spacing: 12

        Text {
            objectName: "profileDeleteMessage"
            Layout.fillWidth: true
            text: dialog.message
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            Image {
                objectName: "profileDeleteAvatar"
                Layout.preferredWidth: 64
                Layout.preferredHeight: 64
                Layout.alignment: Qt.AlignTop
                source: dialog.avatar
                sourceSize.width: 64
                sourceSize.height: 64
                cache: false
            }

            Text {
                objectName: "profileDeleteInfo"
                Layout.fillWidth: true
                text: dialog.info
                textFormat: Text.PlainText
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WrapAnywhere
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "yesButton"
                text: qsTr("Yes")
                highlighted: true
                onClicked: dialog.confirm()
            }

            SettingsButton {
                objectName: "noButton"
                text: qsTr("No")
                onClicked: dialog.reject()
            }
        }
    }
}
