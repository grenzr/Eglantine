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

    function focusEditor() {
        spin.forceActiveFocus();
    }

    component StepButton: Rectangle {
        required property bool increment
        readonly property var step: increment ? spin.up : spin.down
        x: spin.mirrored === increment ? 0 : spin.width - width
        width: theme.compactHeight
        height: spin.height
        radius: theme.controlRadius
        color: step.pressed ? theme.mid : (step.hovered ? theme.midlight : theme.button)
        border.width: 1
        border.color: theme.border
        opacity: step.enabled ? 1 : theme.disabledOpacity

        Text {
            anchors.centerIn: parent
            text: increment ? "+" : "\u2212"
            color: theme.buttonText
            font.pixelSize: theme.fontSize + 2
            font.bold: true
        }
    }

    signal valueModified(int value)

    implicitHeight: theme.controlHeight

    RowLayout {
        anchors.fill: parent
        spacing: theme.controlSpacing

        C.SpinBox {
            id: spin
            Layout.fillWidth: true
            Layout.preferredHeight: theme.controlHeight
            enabled: root.enabled
            from: root.from
            to: root.to
            stepSize: 1
            value: root.value
            editable: true
            onValueModified: root.valueModified(value)
            background: FieldBackground { focused: spin.visualFocus }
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
            up.indicator: StepButton { increment: true }
            down.indicator: StepButton { increment: false }
        }

        Text {
            visible: root.suffix.length > 0
            Layout.alignment: Qt.AlignVCenter
            text: root.suffix
            color: root.enabled ? theme.text : theme.disabledText
            font.pixelSize: theme.fontSize
        }
    }

    ControlToolTip { control: root }
}
