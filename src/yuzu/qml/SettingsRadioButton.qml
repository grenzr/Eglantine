// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.RadioButton {
    id: root

    property string toolTip: ""
    property Item tooltipHost: null

    hoverEnabled: true
    padding: 0
    spacing: 8
    font.pixelSize: theme.fontSize

    indicator: Rectangle {
        implicitWidth: 16
        implicitHeight: 16
        x: root.leftPadding
        y: root.topPadding + (root.availableHeight - height) / 2
        radius: 8
        color: theme.base
        border.width: root.visualFocus ? 2 : 1
        border.color: !root.enabled ? theme.midlight
                                    : (root.checked || root.hovered ? theme.highlight : theme.mid)

        Rectangle {
            anchors.centerIn: parent
            width: 8
            height: 8
            radius: 4
            visible: root.checked
            color: root.enabled ? theme.highlight : theme.disabledText
        }
    }

    contentItem: Item {
        implicitWidth: labelText.implicitWidth + root.indicator.width + root.spacing
        implicitHeight: labelText.implicitHeight

        Text {
            id: labelText
            x: root.indicator.width + root.spacing
            width: Math.max(0, root.width - x)
            text: root.text
            color: root.enabled ? theme.text : theme.disabledText
            font.pixelSize: theme.fontSize
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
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
