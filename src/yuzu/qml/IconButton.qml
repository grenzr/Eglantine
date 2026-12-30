// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.Button {
    id: root

    property string iconName: ""
    property int iconSize: 20
    property string toolTip: ""
    property Item tooltipHost: null

    hoverEnabled: true
    padding: 0
    implicitWidth: iconSize + 22
    implicitHeight: iconSize + 17
    Accessible.name: toolTip.length > 0 ? toolTip : text

    background: Rectangle {
        radius: theme.controlRadius
        color: root.down || root.checked ? theme.mid
                         : (root.hovered ? theme.midlight : theme.button)
        border.width: 1
        border.color: root.hovered || root.visualFocus ? theme.highlight : theme.border
        opacity: root.enabled ? 1 : theme.disabledOpacity
    }

    contentItem: Item {
        Image {
            anchors.centerIn: parent
            width: root.iconSize
            height: root.iconSize
            sourceSize.width: root.iconSize
            sourceSize.height: root.iconSize
            opacity: root.enabled ? 1 : theme.disabledOpacity
            source: root.iconName.length > 0
                    ? theme.iconUrl(root.iconName, theme.buttonText)
                    : ""
        }
    }

    ControlToolTip { control: root }
}
