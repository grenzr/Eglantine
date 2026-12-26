// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.Slider {
    id: root

    implicitHeight: 26
    implicitWidth: 120

    background: Rectangle {
        x: root.leftPadding
        y: root.topPadding + (root.availableHeight - height) / 2
        width: root.availableWidth
        height: 4
        radius: 2
        color: theme.mid
    }

    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + (root.availableHeight - height) / 2
        width: 14
        height: 14
        radius: 7
        color: root.pressed ? theme.highlight : theme.button
        border.width: 1
        border.color: root.hovered || root.visualFocus ? theme.highlight : theme.mid
        opacity: root.enabled ? 1 : 0.5
    }
}
