// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Item {
    id: root
    readonly property int rowHeight: Math.max(44, theme.fontSize * 2 + 16)
    implicitWidth: 380
    implicitHeight: settingsSearch.resultCount === 0 ? 64
                    : theme.controlSpacing * 2 + Math.min(settingsSearch.resultCount, 6) * (rowHeight + list.spacing)

    Rectangle {
        anchors.fill: parent
        radius: theme.compactRadius
        color: theme.window
        border.width: 1
        border.color: theme.border
        clip: true

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: theme.controlSpacing
            spacing: 2
            clip: true
            model: settingsSearch.results

            delegate: Rectangle {
                width: list.width
                height: root.rowHeight
                radius: theme.smallRadius
                color: rowMouse.containsMouse ? theme.alternateBase : "transparent"

                Text {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.topMargin: 5
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    text: modelData.title
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    elide: Text.ElideRight
                }

                Text {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 5
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    text: modelData.path
                    color: theme.placeholderText
                    font.pixelSize: theme.fontSize - 2
                    elide: Text.ElideRight
                }

                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: settingsSearch.activate(index)
                }
            }
        }

        Text {
            anchors.centerIn: parent
            visible: settingsSearch.resultCount === 0
            text: qsTr("No settings found")
            color: theme.placeholderText
            font.pixelSize: theme.fontSize
        }
    }
}
