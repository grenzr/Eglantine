// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Rectangle {
    id: root

    readonly property int horizontalPadding: 6
    readonly property int verticalPadding: 4
    readonly property int itemHorizontalMargin: 1
    readonly property int itemHorizontalPadding: 9
    readonly property int itemVerticalPadding: 5

    FontMetrics {
        id: textMetrics

        font.pixelSize: theme.fontSize
    }

    implicitHeight: textMetrics.height + 2 * (verticalPadding + itemVerticalPadding)
    color: theme.window

    Accessible.role: Accessible.MenuBar

    Row {
        id: row

        anchors.left: parent.left
        anchors.leftMargin: root.horizontalPadding
        anchors.top: parent.top
        anchors.topMargin: root.verticalPadding
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.verticalPadding
        spacing: 0

        Repeater {
            model: menuBar.menus

            delegate: Item {
                id: menuItem

                required property var modelData
                required property int index

                readonly property bool open: menuBar.openIndex === index

                visible: modelData.visible
                width: visible ? title.implicitWidth
                                 + 2 * (root.itemHorizontalPadding + root.itemHorizontalMargin)
                               : 0
                height: row.height

                Accessible.role: Accessible.MenuItem
                Accessible.name: modelData.text

                function report() {
                    menuBar.setItemGeometry(index, x + row.x, width);
                }

                onXChanged: report()
                onWidthChanged: report()
                Component.onCompleted: report()

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: root.itemHorizontalMargin
                    anchors.rightMargin: root.itemHorizontalMargin
                    radius: 7
                    color: menuItem.open || hover.containsMouse ? theme.midlight : "transparent"
                }

                Text {
                    id: title

                    anchors.centerIn: parent
                    text: menuItem.modelData.text
                    font.pixelSize: theme.fontSize
                    color: !menuItem.modelData.enabled ? theme.disabledText
                                                       : theme.windowText
                }

                MouseArea {
                    id: hover

                    anchors.fill: parent
                    hoverEnabled: true
                    onEntered: menuBar.hoverMenu(menuItem.index)
                    onPressed: menuBar.openMenu(menuItem.index, false)
                }
            }
        }
    }
}
