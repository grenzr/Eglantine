// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Item {
    id: root

    Rectangle {
        anchors.fill: parent
        radius: 6
        color: settingsSearch.panelColor
        border.width: 1
        border.color: settingsSearch.borderColor
        clip: true

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 6
            spacing: 2
            clip: true
            model: settingsSearch.results

            delegate: Rectangle {
                width: list.width
                height: 44
                radius: 4
                color: rowMouse.containsMouse ? settingsSearch.resultHoverColor : "transparent"

                Text {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.topMargin: 5
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    text: modelData.title
                    color: settingsSearch.textColor
                    font.pixelSize: 13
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
                    color: settingsSearch.placeholderColor
                    font.pixelSize: 11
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
            color: settingsSearch.placeholderColor
            font.pixelSize: 13
        }
    }
}
