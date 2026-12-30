// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Item {
    id: root

    property var feature
    signal featureToggled(bool checked)

    width: parent ? parent.width : implicitWidth
    implicitHeight: Math.max(32, rowLayout.implicitHeight + 6)
    height: visible ? implicitHeight : 0

    RowLayout {
        id: rowLayout
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: 4
        anchors.rightMargin: 4
        anchors.topMargin: 3
        spacing: 12

        C.CheckBox {
            id: check
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignVCenter
            text: root.feature ? root.feature.title : ""
            checked: root.feature ? root.feature.checked : false
            hoverEnabled: true
            padding: 0
            spacing: 8
            onToggled: {
                if (root.feature && root.feature.checked !== checked) {
                    root.featureToggled(checked);
                }
            }
            indicator: Rectangle {
                implicitWidth: 16
                implicitHeight: 16
                x: check.leftPadding
                y: check.topPadding + (check.availableHeight - height) / 2
                radius: theme.smallRadius
                color: check.checked ? (check.enabled ? theme.highlight : theme.disabledText) : theme.base
                border.width: check.visualFocus ? 2 : (theme.border.a > 0 ? 1 : 0)
                border.color: check.visualFocus ? (check.checked ? theme.highlightedText : theme.focus)
                                               : (check.enabled ? theme.controlBorder : theme.border)
                Text {
                    anchors.centerIn: parent
                    visible: check.checked
                    text: "\u2713"
                    color: check.enabled ? theme.highlightedText : theme.base
                    font.pixelSize: 12
                    font.bold: true
                }
            }
            contentItem: Item {
                implicitHeight: labelText.implicitHeight
                Text {
                    id: labelText
                    x: check.indicator.width + check.spacing
                    width: Math.max(0, check.width - x)
                    text: check.text
                    color: check.enabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }

        Text {
            Layout.preferredWidth: 180
            Layout.alignment: Qt.AlignVCenter
            text: root.feature ? root.feature.status : ""
            color: root.feature && root.feature.warn
                       ? theme.warning
                       : ((root.feature && root.feature.recommended)
                          ? theme.text : theme.disabledText)
            font.pixelSize: theme.fontSize
            font.bold: root.feature ? (root.feature.recommended && !root.feature.warn) : false
            elide: Text.ElideRight
        }
    }

    HoverHandler {
        id: rowHover
    }

    SettingsToolTip {
        host: root
        anchorItem: root
        active: rowHover.hovered
        text: root.feature ? root.feature.tooltip : ""
    }
}
