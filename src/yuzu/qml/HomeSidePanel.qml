// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

FocusScope {
    id: panel

    property bool open: false
    property int preferredWidth: 340
    property int availableWidth: 0
    property int dragWidth: -1
    property Component footer: null
    default property alias content: body.data

    readonly property bool dragging: dragWidth >= 0
    readonly property int maxWidth: Math.max(280, Math.min(800, availableWidth - 240))
    readonly property int targetWidth: Math.max(280, Math.min(dragging ? dragWidth : preferredWidth,
                                                              maxWidth))

    signal closeRequested()
    signal widthChosen(int width)

    width: open ? targetWidth : 0
    visible: width > 0
    clip: true

    Behavior on width {
        enabled: !panel.dragging
        NumberAnimation {
            duration: theme.transitionDuration
            easing.type: Easing.OutCubic
        }
    }

    Keys.onEscapePressed: panel.closeRequested()

    Rectangle {
        id: surface
        width: panel.targetWidth
        height: panel.height
        color: theme.window

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onPressed: (mouse) => {
                panel.forceActiveFocus();
                mouse.accepted = true;
            }
            onWheel: (wheel) => wheel.accepted = true
        }

        Item {
            id: body
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.leftMargin: 1
            anchors.right: parent.right
            anchors.bottom: footerLoader.active ? footerDivider.top : parent.bottom
        }

        Rectangle {
            id: footerDivider
            visible: footerLoader.active
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: footerLoader.top
            height: 1
            color: theme.midlight
        }

        Loader {
            id: footerLoader
            active: panel.footer !== null
            sourceComponent: panel.footer
            anchors.left: parent.left
            anchors.leftMargin: 1
            anchors.right: parent.right
            anchors.bottom: parent.bottom
        }

        Rectangle {
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            width: 1
            color: theme.midlight
        }

        Rectangle {
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            width: 2
            color: theme.highlight
            visible: grip.containsMouse || grip.pressed
        }

        MouseArea {
            id: grip
            property real pressX: 0
            property int pressWidth: 0
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            width: 6
            hoverEnabled: true
            cursorShape: Qt.SplitHCursor
            preventStealing: true
            onPressed: (mouse) => {
                pressX = mapToItem(null, mouse.x, 0).x;
                pressWidth = panel.targetWidth;
                panel.dragWidth = pressWidth;
            }
            onPositionChanged: (mouse) => {
                if (!pressed) {
                    return;
                }
                const x = mapToItem(null, mouse.x, 0).x;
                panel.dragWidth = Math.max(280, Math.min(pressWidth + Math.round(pressX - x),
                                                         panel.maxWidth));
            }
            onReleased: {
                const chosen = panel.dragWidth;
                panel.widthChosen(chosen);
                panel.dragWidth = -1;
            }
            onCanceled: panel.dragWidth = -1
        }
    }
}
