// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.AbstractButton {
    id: root

    property string iconSource: ""
    property int iconSize: 18
    property string toolTip: ""
    property Item tooltipHost: null
    property bool flat: true

    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    implicitWidth: 30
    implicitHeight: theme.controlHeight
    Accessible.name: toolTip.length > 0 ? toolTip : text

    background: Rectangle {
        radius: theme.compactRadius
        color: root.down ? theme.mid
             : root.checked ? theme.withAlpha(theme.highlight, 0.35)
             : root.hovered ? theme.midlight
             : (root.flat ? "transparent" : theme.button)
        border.width: root.visualFocus || (!root.flat && root.hovered) ? 1 : 0
        border.color: theme.highlight
        opacity: root.enabled ? 1 : theme.disabledOpacity
    }

    contentItem: Item {
        Image {
            anchors.centerIn: parent
            visible: root.iconSource.length > 0
            source: root.iconSource
            sourceSize: Qt.size(root.iconSize, root.iconSize)
            width: root.iconSize
            height: root.iconSize
            opacity: root.enabled ? 1 : theme.disabledOpacity
        }
        Text {
            anchors.centerIn: parent
            visible: root.iconSource.length === 0
            text: root.text
            color: theme.buttonText
            font.pixelSize: theme.fontSize
        }
    }

    SettingsToolTip {
        host: root.tooltipHost ? root.tooltipHost : root.parent
        anchorItem: root
        active: root.hovered && root.toolTip.length > 0
        text: root.toolTip
    }
}
