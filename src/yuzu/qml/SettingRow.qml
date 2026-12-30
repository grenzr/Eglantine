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
            intSpinArea.focusEditor();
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
        enabled: !combo.popupVisible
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
        objectName: "settingRowTip"
        parent: editorHover.hovered ? editorArea : root
        x: editorHover.hovered ? 0 : contentRow.x
        y: parent.height + 2
        padding: theme.spacing
        width: Math.min(360, tipText.implicitWidth + 16)
        height: tipText.implicitHeight + 16
        closePolicy: C.Popup.CloseOnEscape
        background: Rectangle {
            radius: theme.compactRadius
            color: theme.window
            border.width: 1
            border.color: theme.border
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
        radius: theme.compactRadius
        color: root.highlighted ? theme.withAlpha(theme.highlight, 0.16)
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
        spacing: theme.spacing

        SettingsCheckBox {
            id: mainCheck
            visible: root.row && root.row.type === "checkbox"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignVCenter
            enabled: root.row ? root.row.active : false
            text: root.row ? root.row.label : ""
            checked: root.row ? root.row.checked : false
            onToggled: {
                if (root.row && root.row.checked !== checked) {
                    root.row.checked = checked;
                }
            }
        }

        SettingsCheckBox {
            id: pairCheck
            visible: root.row && root.row.type !== "checkbox" && root.row.hasOther
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignVCenter
            enabled: root.row ? root.row.active : false
            text: root.row ? root.row.label : ""
            checked: root.row ? root.row.otherChecked : false
            onToggled: {
                if (root.row && root.row.otherChecked !== checked) {
                    root.row.otherChecked = checked;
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

            HoverHandler {
                id: editorHover
            }

            SettingsComboBox {
                id: combo
                objectName: "settingRowCombo"
                visible: root.row && root.row.type === "combobox"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: theme.controlHeight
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
                spacing: theme.contentPadding
                Repeater {
                    id: radioRepeater
                    model: root.row ? root.row.options : []
                    delegate: SettingsRadioButton {
                        id: radioButton
                        required property var modelData
                        required property int index
                        enabled: root.editorEnabled
                        text: modelData.text
                        checked: root.row.currentIndex === index
                        spacing: theme.controlSpacing
                        onClicked: root.row.currentIndex = index
                    }
                }
            }

            RowLayout {
                id: sliderArea
                visible: root.row && root.row.type === "slider"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: theme.spacing
                SettingsSlider {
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
                }
                Text {
                    Layout.preferredWidth: Math.max(40, implicitWidth)
                    horizontalAlignment: Text.AlignRight
                    text: root.row ? root.row.sliderText : ""
                    color: root.editorEnabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }
            }

            SettingsSpinBox {
                id: intSpinArea
                visible: root.row && root.row.type === "spinbox"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                enabled: root.editorEnabled
                from: root.row ? Math.round(root.row.spinMinimum) : 0
                to: root.row ? Math.round(root.row.spinMaximum) : 100
                value: root.row ? Math.round(root.row.spinValue) : 0
                suffix: root.row ? root.row.suffix : ""
                onValueModified: function(value) {
                    if (root.row) root.row.spinValue = value;
                }
            }

            RowLayout {
                id: doubleSpinArea
                visible: root.row && root.row.type === "doublespinbox"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: theme.controlSpacing
                SettingsTextField {
                    id: doubleSpin
                    Layout.fillWidth: true
                    Layout.preferredHeight: theme.controlHeight
                    enabled: root.editorEnabled
                    text: root.row ? root.row.spinValue.toFixed(2) : ""
                    horizontalAlignment: TextInput.AlignRight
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

                }
                Text {
                    visible: root.row && root.row.suffix.length > 0
                    text: root.row ? root.row.suffix : ""
                    color: root.editorEnabled ? theme.text : theme.disabledText
                    font.pixelSize: theme.fontSize
                }
            }

            SettingsTextField {
                id: textField
                visible: root.row && (root.row.type === "lineedit"
                                      || root.row.type === "hexedit"
                                      || root.row.type === "datetime")
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: theme.controlHeight
                enabled: root.editorEnabled
                text: root.row ? (root.row.type === "datetime" ? root.row.dateTimeText : root.row.text) : ""
                maximumLength: root.row && root.row.hex ? 8 : 32767
                validator: root.row && root.row.hex
                           ? hexValidator : null
                onTextEdited: {
                    if (root.row && root.row.type !== "datetime") {
                        root.row.text = text;
                    }
                }
                onEditingFinished: {
                    if (root.row && root.row.type === "datetime") {
                        root.row.dateTimeText = text;
                    }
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
            Layout.preferredHeight: theme.compactHeight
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
                radius: theme.compactRadius
                color: restoreButton.down ? theme.mid
                                          : (restoreButton.hovered ? theme.midlight : theme.button)
                border.width: 1
                border.color: restoreButton.hovered || restoreButton.visualFocus ? theme.highlight : theme.border
                opacity: restoreButton.enabled ? 1 : theme.disabledOpacity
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
