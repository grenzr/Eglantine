// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Item {
    id: root

    property int from: 0
    property int to: 100
    property int value: 0
    property string suffix: ""
    property string toolTip: ""
    property Item tooltipHost: null

    signal valueModified(int value)

    implicitHeight: 30

    RowLayout {
        anchors.fill: parent
        spacing: 6

        C.SpinBox {
            id: spin
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            enabled: root.enabled
            from: root.from
            to: root.to
            stepSize: 1
            value: root.value
            editable: true
            onValueModified: root.valueModified(value)
            background: Rectangle {
                radius: 8
                color: spin.enabled ? theme.base : theme.window
                border.width: spin.visualFocus ? 2 : 1
                border.color: !spin.enabled ? theme.midlight
                                             : (spin.visualFocus ? theme.highlight : theme.mid)
            }
            contentItem: TextInput {
                z: 2
                text: spin.displayText
                clip: true
                readOnly: !spin.editable
                validator: spin.validator
                inputMethodHints: spin.inputMethodHints
                font.pixelSize: theme.fontSize
                color: spin.enabled ? theme.text : theme.disabledText
                selectionColor: theme.highlight
                selectedTextColor: theme.highlightedText
                horizontalAlignment: Qt.AlignHCenter
                verticalAlignment: Qt.AlignVCenter
            }
            up.indicator: Rectangle {
                x: spin.mirrored ? 0 : spin.width - width
                y: 0
                width: 26
                height: spin.height
                radius: 8
                color: spin.up.pressed ? theme.mid
                                       : (spin.up.hovered ? theme.midlight : theme.button)
                border.width: 1
                border.color: theme.mid
                opacity: spin.up.enabled ? 1 : 0.45
                Text {
                    anchors.centerIn: parent
                    text: "+"
                    color: theme.buttonText
                    font.pixelSize: 15
                    font.bold: true
                }
            }
            down.indicator: Rectangle {
                x: spin.mirrored ? spin.width - width : 0
                y: 0
                width: 26
                height: spin.height
                radius: 8
                color: spin.down.pressed ? theme.mid
                                          : (spin.down.hovered ? theme.midlight : theme.button)
                border.width: 1
                border.color: theme.mid
                opacity: spin.down.enabled ? 1 : 0.45
                Text {
                    anchors.centerIn: parent
                    text: "\u2212"
                    color: theme.buttonText
                    font.pixelSize: 15
                    font.bold: true
                }
            }
        }

        Text {
            visible: root.suffix.length > 0
            Layout.alignment: Qt.AlignVCenter
            text: root.suffix
            color: root.enabled ? theme.text : theme.disabledText
            font.pixelSize: theme.fontSize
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
