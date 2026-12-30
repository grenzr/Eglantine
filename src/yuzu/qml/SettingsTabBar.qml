// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.TabBar {
    id: root

    property var titles: []

    implicitHeight: 32
    spacing: 2
    font.pixelSize: theme.fontSize

    background: Rectangle {
        color: "transparent"
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: theme.border
        }
    }

    Repeater {
        model: root.titles

        delegate: C.TabButton {
            id: tab

            required property var modelData
            required property int index

            objectName: "tab" + index
            text: modelData
            width: Math.max(80, implicitContentWidth + 28)
            hoverEnabled: true

            contentItem: Text {
                text: tab.text
                color: tab.checked ? theme.highlight
                                   : (tab.enabled ? theme.text : theme.disabledText)
                font.pixelSize: theme.fontSize
                font.bold: tab.checked
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }

            background: Rectangle {
                radius: theme.compactRadius
                color: tab.checked ? theme.base
                                   : (tab.hovered ? theme.midlight : "transparent")

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 2
                    visible: tab.checked
                    color: theme.highlight
                }
            }
        }
    }
}
