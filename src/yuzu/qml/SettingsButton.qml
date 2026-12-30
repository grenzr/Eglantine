// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.Button {
    id: root

    property string toolTip: ""
    property Item tooltipHost: null

    hoverEnabled: true
    padding: 0
    implicitHeight: theme.controlHeight
    implicitWidth: Math.max(72, contentItem.implicitWidth + 24)
    font.pixelSize: theme.fontSize

    background: Rectangle {
        radius: theme.controlRadius
        color: root.highlighted
               ? (root.down ? theme.accentPressed
                            : (root.hovered ? theme.accentHover : theme.highlight))
               : (root.down ? theme.mid
                            : (root.hovered ? theme.midlight : theme.button))
        border.width: root.visualFocus ? theme.focusWidth : (theme.border.a > 0 ? 1 : 0)
        border.color: root.visualFocus
                      ? (root.highlighted ? theme.highlightedText : theme.focus)
                      : theme.border
        opacity: root.enabled ? 1 : theme.disabledOpacity

        Rectangle {
            anchors.fill: parent
            anchors.margins: -2
            visible: root.highlighted && root.visualFocus && theme.focus !== theme.highlight
            radius: parent.radius + 2
            color: "transparent"
            border.width: 2
            border.color: theme.focus
        }
    }

    contentItem: Text {
        text: root.text
        color: root.enabled
               ? (root.highlighted ? theme.highlightedText : theme.buttonText)
               : theme.disabledText
        font.pixelSize: theme.fontSize
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    ControlToolTip { control: root }
}
