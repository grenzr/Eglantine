// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.TextField {
    id: root

    property string toolTip: ""
    property Item tooltipHost: null

    implicitHeight: 30
    color: enabled ? theme.text : theme.disabledText
    placeholderTextColor: theme.placeholderText
    selectionColor: theme.highlight
    selectedTextColor: theme.highlightedText
    font.pixelSize: theme.fontSize
    selectByMouse: true

    background: Rectangle {
        radius: 8
        color: root.enabled ? theme.base : theme.window
        border.width: root.activeFocus ? 2 : 1
        border.color: !root.enabled ? theme.midlight
                                    : (root.activeFocus ? theme.highlight : theme.mid)
    }

    HoverHandler {
        id: hover
    }

    SettingsToolTip {
        host: root.tooltipHost ? root.tooltipHost : root.parent
        anchorItem: root
        active: hover.hovered && root.toolTip.length > 0
        text: root.toolTip
    }
}
