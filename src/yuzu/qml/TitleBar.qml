// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

Item {
    id: root

    signal minimizeRequested()
    signal maximizeRequested()
    signal closeRequested()
    signal moveRequested()

    implicitHeight: Math.max(30, theme.fontSize + 18)

    function iconUrl(name) {
        return "image://themeicon/" + name + "?color=" + encodeURIComponent(String(theme.text))
                + "&rev=" + theme.revision;
    }

    Rectangle {
        anchors.fill: parent
        color: theme.window
        radius: titleBar.maximized ? 0 : 8

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: parent.radius
            color: parent.color
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        onPressed: root.moveRequested()
        onDoubleClicked: root.maximizeRequested()
    }

    Row {
        id: titleRow
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.right: buttons.left
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8

        Image {
            id: windowIcon
            objectName: "titleBarIcon"
            anchors.verticalCenter: parent.verticalCenter
            width: 16
            height: 16
            sourceSize: Qt.size(width, height)
            source: titleBar.hasWindowIcon ? "image://themeicon/window-icon?rev=" + theme.revision : ""
            visible: status === Image.Ready
        }

        Text {
            id: titleText
            objectName: "titleBarTitle"
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, titleRow.width - windowIcon.width - titleRow.spacing)
            text: titleBar.title
            color: theme.windowText
            font.pixelSize: theme.fontSize
            font.bold: true
            elide: Text.ElideRight
        }
    }

    Row {
        id: buttons
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom

        component TitleBarButton: C.Button {
            id: button
            required property string glyph
            property string description
            implicitWidth: 32
            implicitHeight: root.height
            padding: 0
            hoverEnabled: true
            Accessible.name: description
            background: Rectangle {
                radius: 6
                color: button.down ? theme.mid : (button.hovered ? theme.midlight : "transparent")
            }
            contentItem: Item {
                Image {
                    anchors.centerIn: parent
                    width: 16
                    height: 16
                    sourceSize: Qt.size(width, height)
                    source: root.iconUrl(button.glyph)
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
            }
        }

        TitleBarButton {
            objectName: "titleBarMinimizeButton"
            glyph: "minus"
            description: qsTr("Minimize")
            visible: titleBar.canMinimize
            onClicked: root.minimizeRequested()
        }
        TitleBarButton {
            objectName: "titleBarMaximizeButton"
            glyph: titleBar.maximized ? "copy" : "square"
            description: titleBar.maximized ? qsTr("Restore") : qsTr("Maximize")
            visible: titleBar.canMaximize
            onClicked: root.maximizeRequested()
        }
        TitleBarButton {
            objectName: "titleBarCloseButton"
            glyph: "close"
            description: qsTr("Close")
            visible: titleBar.canClose
            onClicked: root.closeRequested()
        }
    }

    onMinimizeRequested: titleBar.minimize()
    onMaximizeRequested: titleBar.toggleMaximize()
    onCloseRequested: titleBar.close()
    onMoveRequested: titleBar.startMove()
}
