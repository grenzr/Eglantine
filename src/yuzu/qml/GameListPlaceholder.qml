// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Rectangle {
    id: root
    objectName: "gameListPlaceholderRoot"
    color: theme.window

    Column {
        anchors.centerIn: parent
        width: parent.width
        spacing: 8

        Image {
            anchors.horizontalCenter: parent.horizontalCenter
            source: theme.iconUrl("plus_folder", theme.windowText)
            sourceSize: Qt.size(200, 200)
            width: 200
            height: 200
        }

        Text {
            objectName: "gameListPlaceholderText"
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTranslate("GameListPlaceholder", "Double-click to add a new folder to the game list")
            color: theme.windowText
            font.pointSize: 20
        }
    }

    MouseArea {
        anchors.fill: parent
        onDoubleClicked: placeholder.requestAddDirectory()
    }
}
