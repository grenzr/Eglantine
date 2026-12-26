// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Item {
    id: root

    property var row
    property bool highlighted: row ? row.highlighted : false
    readonly property bool editorEnabled: row ? row.active && row.controlEnabled && (!row.hasOther || row.otherChecked) : false

    width: parent ? parent.width : implicitWidth
    implicitWidth: contentRow.implicitWidth
    implicitHeight: Math.max(36, contentRow.implicitHeight + 8)
    height: visible ? implicitHeight : 0
    visible: row ? row.visible : false

    function focusControl() {
        if (mainCheck.visible) {
            mainCheck.forceActiveFocus();
        } else if (combo.visible) {
            combo.forceActiveFocus();
        } else if (radioFlow.visible) {
            const first = radioRepeater.itemAt(Math.max(0, row.currentIndex));
            if (first) {
                first.forceActiveFocus();
            } else if (pairCheck.visible) {
                pairCheck.forceActiveFocus();
            }
        } else if (sliderArea.visible) {
            slider.forceActiveFocus();
        } else if (intSpinArea.visible) {
            intSpin.forceActiveFocus();
        } else if (doubleSpinArea.visible) {
            doubleSpin.forceActiveFocus();
        } else if (textField.visible) {
            textField.forceActiveFocus();
        } else if (pairCheck.visible) {
            pairCheck.forceActiveFocus();
        }
    }

    function findPage(item) {
        let current = item;
        while (current) {
            if (typeof current.registerRow === "function") {
                return current;
            }
            current = current.parent;
        }
        return null;
    }

    Component.onCompleted: {
        const page = findPage(root);
        if (page && row) {
            page.registerRow(row, root);
        }
    }

    Component.onDestruction: {
        const page = findPage(root);
        if (page && row) {
            page.unregisterRow(row, root);
        }
    }

    Connections {
        target: root.row
        function onHighlightedChanged() {
            if (root.row && root.row.highlighted) {
                root.focusControl();
            }
        }
    }

    HoverHandler {
        id: rowHover
        onHoveredChanged: {
            if (hovered) {
                tipTimer.restart();
            } else {
                tipTimer.stop();
                tipPopup.close();
            }
        }
    }

    Timer {
        id: tipTimer
        interval: 600
        repeat: false
        onTriggered: {
            if (rowHover.hovered && root.row && root.row.toolTip.length > 0) {
                tipPopup.open();
            }
        }
    }

    C.Popup {
        id: tipPopup
        x: 8
        y: root.height + 2
        padding: 8
        width: Math.min(360, tipText.implicitWidth + 16)
        height: tipText.implicitHeight + 16
        closePolicy: C.Popup.CloseOnEscape
        background: Rectangle {
            radius: 6
            color: theme.window
            border.width: 1
            border.color: theme.mid
        }
        contentItem: Text {
            id: tipText
            width: tipPopup.availableWidth
            text: root.row ? root.row.toolTip : ""
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }
    }

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: 0
        anchors.rightMargin: 0
        radius: 6
        color: root.highlighted ? Qt.rgba(theme.highlight.r, theme.highlight.g, theme.highlight.b, 0.16)
                                : "transparent"
        border.width: root.highlighted ? 2 : 0
        border.color: theme.highlight
    }

    RowLayout {
        id: contentRow
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        anchors.topMargin: 4
        spacing: 8

        C.CheckBox {
            id: mainCheck
            visible: root.row && root.row.type === "checkbox"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignVCenter
            enabled: root.row ? root.row.active : false
            text: root.row ? root.row.label : ""
            checked: root.row ? root.row.checked : false
            hoverEnabled: true
            padding: 0
            spacing: 8
            onToggled: {
                if (root.row && root.row.checked !== checked) {
                    root.row.checked = checked;
                }
            }
            indicator: Rectangle {
                implicitWidth: 16
                implicitHeight: 16
                x: mainCheck.leftPadding
                y: mainCheck.topPadding + (mainCheck.availableHeight - height) / 2
                radius: 4
                color: theme.base
                border.width: mainCheck.visualFocus ? 2 : 1
                border.color: !mainCheck.enabled ? theme.midlight
                                                  : (mainCheck.checked || mainCheck.hovered ? theme.highlight : theme.mid)
                Text {
                    anchors.centerIn: parent
                    visible: mainCheck.checked
                    text: "\u2713"
                    color: mainCheck.enabled ? theme.highlight : theme.disabledText
                    font.pixelSize: 12
                    font.bold: true
                }
            }
            contentItem: Item {
                implicitHeight: mainLabel.implicitHeight
                Text {
                    id: mainLabel
                    x: mainCheck.indicator.width + mainCheck.spacing
                    width: Math.max(0, mainCheck.width - x)
                    text: mainCheck.text
                    color: mainCheck.enabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }

        C.CheckBox {
            id: pairCheck
            visible: root.row && root.row.type !== "checkbox" && root.row.hasOther
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignVCenter
            enabled: root.row ? root.row.active : false
            text: root.row ? root.row.label : ""
            checked: root.row ? root.row.otherChecked : false
            hoverEnabled: true
            padding: 0
            spacing: 8
            onToggled: {
                if (root.row && root.row.otherChecked !== checked) {
                    root.row.otherChecked = checked;
                }
            }
            indicator: Rectangle {
                implicitWidth: 16
                implicitHeight: 16
                x: pairCheck.leftPadding
                y: pairCheck.topPadding + (pairCheck.availableHeight - height) / 2
                radius: 4
                color: theme.base
                border.width: pairCheck.visualFocus ? 2 : 1
                border.color: !pairCheck.enabled ? theme.midlight
                                                  : (pairCheck.checked || pairCheck.hovered ? theme.highlight : theme.mid)
                Text {
                    anchors.centerIn: parent
                    visible: pairCheck.checked
                    text: "\u2713"
                    color: pairCheck.enabled ? theme.highlight : theme.disabledText
                    font.pixelSize: 12
                    font.bold: true
                }
            }
            contentItem: Item {
                implicitHeight: pairLabel.implicitHeight
                Text {
                    id: pairLabel
                    x: pairCheck.indicator.width + pairCheck.spacing
                    width: Math.max(0, pairCheck.width - x)
                    text: pairCheck.text
                    color: pairCheck.enabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }

        Text {
            id: rowLabel
            visible: root.row && root.row.type !== "checkbox" && !root.row.hasOther
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignVCenter
            text: root.row ? root.row.label : ""
            color: root.row && root.row.active ? theme.text : theme.disabledText
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Item {
            id: editorArea
            visible: root.row && root.row.type !== "checkbox"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignVCenter
            implicitHeight: root.row && root.row.type === "radiogroup"
                                ? Math.max(30, radioFlow.implicitHeight) : 30

            SettingsComboBox {
                id: combo
                visible: root.row && root.row.type === "combobox"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: 30
                enabled: root.editorEnabled
                options: root.row ? root.row.options : []
                currentIndex: root.row ? root.row.currentIndex : -1
                placeholder: root.row ? root.row.placeholder : ""
                onActivated: function(index) {
                    root.row.currentIndex = index;
                }
            }

            Flow {
                id: radioFlow
                visible: root.row && root.row.type === "radiogroup"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 12
                Repeater {
                    id: radioRepeater
                    model: root.row ? root.row.options : []
                    delegate: C.RadioButton {
                        id: radioButton
                        required property var modelData
                        required property int index
                        enabled: root.editorEnabled
                        text: modelData.text
                        checked: root.row.currentIndex === index
                        hoverEnabled: true
                        padding: 0
                        spacing: 6
                        font.pixelSize: theme.fontSize
                        onClicked: root.row.currentIndex = index
                        indicator: Rectangle {
                            implicitWidth: 16
                            implicitHeight: 16
                            x: radioButton.leftPadding
                            y: radioButton.topPadding + (radioButton.availableHeight - height) / 2
                            radius: 8
                            color: theme.base
                            border.width: radioButton.visualFocus ? 2 : 1
                            border.color: !radioButton.enabled ? theme.midlight
                                                               : (radioButton.checked || radioButton.hovered ? theme.highlight : theme.mid)
                            Rectangle {
                                anchors.centerIn: parent
                                width: 8
                                height: 8
                                radius: 4
                                visible: radioButton.checked
                                color: radioButton.enabled ? theme.highlight : theme.disabledText
                            }
                        }
                        contentItem: Text {
                            leftPadding: radioButton.indicator.width + radioButton.spacing
                            text: radioButton.text
                            color: radioButton.enabled ? theme.text : theme.disabledText
                            font.pixelSize: theme.fontSize
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            RowLayout {
                id: sliderArea
                visible: root.row && root.row.type === "slider"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                C.Slider {
                    id: slider
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
                    enabled: root.editorEnabled
                    from: root.row ? root.row.sliderMinimum : 0
                    to: root.row ? root.row.sliderMaximum : 100
                    stepSize: 1
                    value: root.row
                           ? (root.row.sliderReversed
                              ? (root.row.sliderMinimum + root.row.sliderMaximum - root.row.sliderValue)
                              : root.row.sliderValue)
                           : 0
                    onMoved: {
                        if (!root.row) {
                            return;
                        }
                        root.row.sliderValue = root.row.sliderReversed
                                                ? (root.row.sliderMinimum + root.row.sliderMaximum - value)
                                                : value;
                    }
                    handle: Rectangle {
                        x: slider.leftPadding + (slider.horizontal
                                                 ? slider.visualPosition * (slider.availableWidth - width)
                                                 : (slider.availableWidth - width) / 2)
                        y: slider.topPadding + (slider.horizontal
                                                ? (slider.availableHeight - height) / 2
                                                : slider.visualPosition * (slider.availableHeight - height))
                        implicitWidth: 16
                        implicitHeight: 16
                        radius: 8
                        color: slider.pressed ? theme.midlight : theme.base
                        border.width: slider.visualFocus ? 2 : 1
                        border.color: slider.enabled ? (slider.visualFocus ? theme.highlight : theme.highlight)
                                                     : theme.mid
                    }
                    background: Rectangle {
                        x: slider.leftPadding
                        y: slider.topPadding + (slider.availableHeight - height) / 2
                        implicitWidth: 200
                        implicitHeight: 6
                        width: slider.availableWidth
                        height: implicitHeight
                        radius: 3
                        color: theme.midlight
                        Rectangle {
                            width: slider.visualPosition * parent.width
                            height: parent.height
                            radius: 3
                            color: slider.enabled ? theme.highlight : theme.mid
                        }
                    }
                }
                Text {
                    Layout.preferredWidth: Math.max(40, implicitWidth)
                    horizontalAlignment: Text.AlignRight
                    text: root.row ? root.row.sliderText : ""
                    color: root.editorEnabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }
            }

            RowLayout {
                id: intSpinArea
                visible: root.row && root.row.type === "spinbox"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                C.SpinBox {
                    id: intSpin
                    Layout.fillWidth: true
                    Layout.preferredHeight: 30
                    enabled: root.editorEnabled
                    from: root.row ? Math.round(root.row.spinMinimum) : 0
                    to: root.row ? Math.round(root.row.spinMaximum) : 100
                    stepSize: 1
                    value: root.row ? Math.round(root.row.spinValue) : 0
                    editable: true
                    onValueModified: {
                        if (root.row) {
                            root.row.spinValue = value;
                        }
                    }
                    background: Rectangle {
                        radius: 8
                        color: intSpin.enabled ? theme.base : theme.window
                        border.width: intSpin.visualFocus ? 2 : 1
                        border.color: !intSpin.enabled ? theme.midlight
                                                       : (intSpin.visualFocus ? theme.highlight : theme.mid)
                    }
                    contentItem: TextInput {
                        z: 2
                        text: intSpin.displayText
                        clip: true
                        readOnly: !intSpin.editable
                        validator: intSpin.validator
                        inputMethodHints: intSpin.inputMethodHints
                        font.pixelSize: theme.fontSize
                        color: intSpin.enabled ? theme.text : theme.disabledText
                        selectionColor: theme.highlight
                        selectedTextColor: theme.highlightedText
                        horizontalAlignment: Qt.AlignHCenter
                        verticalAlignment: Qt.AlignVCenter
                    }
                    up.indicator: Rectangle {
                        x: intSpin.mirrored ? 0 : intSpin.width - width
                        y: 0
                        width: 26
                        height: intSpin.height
                        radius: 8
                        color: intSpin.up.pressed ? theme.mid
                                                  : (intSpin.up.hovered ? theme.midlight : theme.button)
                        border.width: 1
                        border.color: theme.mid
                        opacity: intSpin.up.enabled ? 1 : 0.45
                        Text {
                            anchors.centerIn: parent
                            text: "+"
                            color: theme.buttonText
                            font.pixelSize: 15
                            font.bold: true
                        }
                    }
                    down.indicator: Rectangle {
                        x: intSpin.mirrored ? intSpin.width - width : 0
                        y: 0
                        width: 26
                        height: intSpin.height
                        radius: 8
                        color: intSpin.down.pressed ? theme.mid
                                                    : (intSpin.down.hovered ? theme.midlight : theme.button)
                        border.width: 1
                        border.color: theme.mid
                        opacity: intSpin.down.enabled ? 1 : 0.45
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
                    visible: root.row && root.row.suffix.length > 0
                    text: root.row ? root.row.suffix : ""
                    color: root.editorEnabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }
            }

            RowLayout {
                id: doubleSpinArea
                visible: root.row && root.row.type === "doublespinbox"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                C.TextField {
                    id: doubleSpin
                    Layout.fillWidth: true
                    Layout.preferredHeight: 30
                    enabled: root.editorEnabled
                    text: root.row ? root.row.spinValue.toFixed(2) : ""
                    horizontalAlignment: TextInput.AlignRight
                    color: doubleSpin.enabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                    validator: DoubleValidator {
                        locale: "C"
                        bottom: root.row ? root.row.spinMinimum : -1e9
                        top: root.row ? root.row.spinMaximum : 1e9
                        decimals: 6
                    }
                    onEditingFinished: {
                        if (root.row) {
                            root.row.spinValue = parseFloat(text);
                        }
                    }
                    background: Rectangle {
                        radius: 8
                        color: doubleSpin.enabled ? theme.base : theme.window
                        border.width: doubleSpin.activeFocus ? 2 : 1
                        border.color: !doubleSpin.enabled ? theme.midlight
                                                          : (doubleSpin.activeFocus ? theme.highlight : theme.mid)
                    }
                }
                Text {
                    visible: root.row && root.row.suffix.length > 0
                    text: root.row ? root.row.suffix : ""
                    color: root.editorEnabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }
            }

            C.TextField {
                id: textField
                visible: root.row && (root.row.type === "lineedit"
                                      || root.row.type === "hexedit"
                                      || root.row.type === "datetime")
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: 30
                enabled: root.editorEnabled
                text: root.row ? (root.row.type === "datetime" ? root.row.dateTimeText : root.row.text) : ""
                maximumLength: root.row && root.row.hex ? 8 : 32767
                color: textField.enabled ? theme.text : theme.disabledText
                font.pixelSize: theme.fontSize
                selectByMouse: true
                validator: root.row && root.row.hex
                           ? hexValidator : null
                onTextEdited: {
                    if (!root.row) {
                        return;
                    }
                    if (root.row.type === "datetime") {

                    } else {
                        root.row.text = text;
                    }
                }
                onEditingFinished: {
                    if (root.row && root.row.type === "datetime") {
                        root.row.dateTimeText = text;
                    }
                }
                background: Rectangle {
                    radius: 8
                    color: textField.enabled ? theme.base : theme.window
                    border.width: textField.activeFocus ? 2 : 1
                    border.color: !textField.enabled ? theme.midlight
                                                     : (textField.activeFocus ? theme.highlight : theme.mid)
                }
                RegularExpressionValidator {
                    id: hexValidator
                    regularExpression: /^[0-9a-fA-F]{0,8}$/
                }
            }
        }

        C.Button {
            id: restoreButton
            visible: root.row ? (root.row.hasRestore && root.row.customized) : false
            Layout.preferredWidth: 26
            Layout.preferredHeight: 26
            Layout.alignment: Qt.AlignVCenter
            enabled: root.row ? (root.row.enabled && root.row.restoreEnabled) : false
            hoverEnabled: true
            padding: 0
            text: "\u21BA"
            onClicked: {
                if (root.row) {
                    root.row.restore();
                }
            }
            background: Rectangle {
                radius: 6
                color: restoreButton.down ? theme.mid
                                          : (restoreButton.hovered ? theme.midlight : theme.button)
                border.width: 1
                border.color: restoreButton.hovered || restoreButton.visualFocus ? theme.highlight : theme.mid
                opacity: restoreButton.enabled ? 1 : 0.5
            }
            contentItem: Text {
                text: restoreButton.text
                color: restoreButton.enabled ? theme.buttonText : theme.disabledText
                font.pixelSize: 15
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
}
