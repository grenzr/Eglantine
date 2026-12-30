// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.Slider {
    id: root

    implicitHeight: theme.compactHeight
    implicitWidth: 120
    hoverEnabled: true
    padding: theme.smallSpacing
    opacity: enabled ? 1 : theme.disabledOpacity

    background: Rectangle {
        x: root.leftPadding + root.handle.width / 2
        y: root.topPadding + (root.availableHeight - height) / 2
        width: Math.max(0, root.availableWidth - root.handle.width)
        height: 4
        radius: 2
        color: theme.withAlpha(theme.text, 0.22)

        Rectangle {
            x: root.mirrored ? parent.width - width : 0
            width: root.position * parent.width
            height: parent.height
            radius: parent.radius
            color: root.enabled ? theme.highlight : theme.disabledText
        }
    }

    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + (root.availableHeight - height) / 2
        implicitWidth: theme.indicatorSize
        implicitHeight: theme.indicatorSize
        radius: width / 2
        color: root.enabled ? theme.highlight : theme.disabledText

        Rectangle {
            anchors.centerIn: parent
            width: 24
            height: width
            radius: width / 2
            color: root.visualFocus ? "transparent" : theme.highlight
            border.color: theme.focus
            border.width: root.visualFocus ? 1 : 0
            opacity: root.visualFocus ? 1 : root.pressed ? 0.32 : root.hovered ? 0.18 : 0
            Behavior on opacity { NumberAnimation { duration: 100 } }
        }

        Rectangle {
            anchors.centerIn: parent
            width: root.pressed ? 4 : root.hovered || root.visualFocus ? 6 : 8
            height: width
            radius: width / 2
            color: theme.highlightedText
            Behavior on width { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
        }
    }
}
