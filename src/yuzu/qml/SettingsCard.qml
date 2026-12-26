// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Item {
    id: root

    property string title
    property alias spacing: cardColumn.spacing
    default property alias content: cardColumn.data

    width: parent ? parent.width : implicitWidth
    implicitWidth: 200
    implicitHeight: (titleText.visible ? titleText.y + titleText.height + 8 : 10)
                    + cardColumn.implicitHeight + 12
    height: implicitHeight
    readonly property real chromeHeight: cardColumn.y + 12

    Rectangle {
        anchors.fill: parent
        radius: 8
        color: theme.window
        border.width: 1
        border.color: theme.mid
    }

    Text {
        id: titleText
        x: 12
        y: 10
        width: root.width - 24
        visible: root.title.length > 0
        text: root.title
        color: theme.text
        font.pixelSize: theme.fontSize + 1
        font.bold: true
        elide: Text.ElideRight
    }

    Column {
        id: cardColumn
        x: 12
        y: titleText.visible ? titleText.y + titleText.height + 8 : 10
        width: root.width - 24
        spacing: 4
    }
}
