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
    spacing: theme.spacing
    font.pixelSize: theme.fontSize

    indicator: Rectangle {
        implicitWidth: theme.indicatorSize
        implicitHeight: theme.indicatorSize
        x: root.leftPadding
        y: root.topPadding + (root.availableHeight - height) / 2
        radius: width / 2
        color: theme.base
        border.width: root.visualFocus ? theme.focusWidth : (theme.border.a > 0 ? 1 : 0)
        border.color: root.visualFocus ? theme.focus : (root.enabled ? theme.controlBorder : theme.border)

        Rectangle {
            anchors.centerIn: parent
            width: 8
            height: 8
            radius: width / 2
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

    ControlToolTip { control: root }
}
