// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.ProgressBar {
    id: root

    property bool showText: true
    property string text: Math.round(position * 100) + "%"

    from: 0
    to: 1
    implicitHeight: 22

    background: Rectangle {
        radius: theme.compactRadius
        color: theme.base
        border.width: 1
        border.color: theme.border
    }

    contentItem: Item {
        implicitHeight: 22

        Rectangle {
            visible: !root.indeterminate
            width: Math.max(0, Math.min(parent.width, parent.width * root.visualPosition))
            height: parent.height
            radius: theme.compactRadius
            color: theme.highlight
        }

        Rectangle {
            id: sweep
            visible: root.indeterminate
            width: parent.width * 0.25
            height: parent.height
            radius: theme.compactRadius
            color: theme.highlight

            NumberAnimation on x {
                running: root.indeterminate && root.visible
                from: 0
                to: Math.max(0, sweep.parent.width - sweep.width)
                duration: 1200
                loops: Animation.Infinite
                easing.type: Easing.InOutQuad
            }
        }

        Text {
            anchors.centerIn: parent
            visible: root.showText && !root.indeterminate
            text: root.text
            color: theme.text
            font.pixelSize: theme.fontSize - 1
            style: Text.Outline
            styleColor: theme.base
        }
    }
}
