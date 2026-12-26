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
    implicitHeight: 30
    implicitWidth: Math.max(72, contentItem.implicitWidth + 24)
    font.pixelSize: theme.fontSize

    background: Rectangle {
        radius: 8
        color: root.down ? theme.mid
                         : (root.hovered ? theme.midlight : theme.button)
        border.width: 1
        border.color: root.hovered || root.visualFocus ? theme.highlight : theme.mid
        opacity: root.enabled ? 1 : 0.5
    }

    contentItem: Text {
        text: root.text
        color: root.enabled ? theme.buttonText : theme.disabledText
        font.pixelSize: theme.fontSize
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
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
