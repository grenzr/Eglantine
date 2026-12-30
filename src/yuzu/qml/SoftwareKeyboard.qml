// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

Item {
    id: root

    readonly property real unit: height / 720 * 4 / 3
    readonly property bool numberPad: keyboard.layoutIndex === 2
    readonly property var layout: keyboard.layouts[keyboard.layoutIndex]
    readonly property var allKeys: keyboard.keys
    readonly property int topStretch: numberPad ? 370 : 320
    readonly property int bottomStretch: numberPad ? 350 : 400
    readonly property string suffix: keyboard.iconSuffix
    property bool syncing: false

    implicitWidth: 960
    implicitHeight: 540
    focus: keyboard.isInline

    function sum(values, from, to) {
        let total = 0;
        for (let i = from; i < to; ++i) {
            total += values[i];
        }
        return total;
    }

    function offset(values, index, extent) {
        return sum(values, 0, index) / sum(values, 0, values.length) * extent;
    }

    function span(values, index, count, extent) {
        return sum(values, index, index + count) / sum(values, 0, values.length) * extent;
    }

    function overlay(name) {
        return "qrc:/overlay/" + name + root.suffix + ".png";
    }

    function syncField() {
        if (!field.item) {
            return;
        }
        syncing = true;
        if (field.item.text !== keyboard.text) {
            field.item.text = keyboard.text;
        }
        field.item.cursorPosition = keyboard.cursorPosition;
        syncing = false;
        field.item.forceActiveFocus();
    }

    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape) {
            dialog.reject();
            event.accepted = true;
            return;
        }
        if (keyboard.isInline) {
            event.accepted = keyboard.inlineKeyPressed(event.key, event.text);
        }
    }

    Connections {
        target: keyboard
        function onTextStateChanged() {
            root.syncField();
        }
    }

    Rectangle {
        id: topArea

        readonly property var lineRows: [40, 50, 23, 48, 65, root.numberPad ? 144 : 94]
        readonly property var lineColumns: keyboard.wideLine ? [130, 1020, 130] : [390, 500, 390]
        readonly property var boxRows: [61, 178, root.numberPad ? 131 : 81]
        readonly property var boxColumns: [120, 1040, 120]
        readonly property var headerColumns: [130, 1020, 130]

        x: 0
        y: 0
        width: root.width
        height: root.height * root.topStretch / 720
        color: keyboard.isInline ? "transparent" : theme.window

        Item {
            id: lineArea
            anchors.fill: parent
            visible: !keyboard.isInline && !keyboard.boxMode

            Text {
                objectName: "headerLabel"
                x: root.offset(topArea.headerColumns, 1, parent.width)
                y: root.offset(topArea.lineRows, 1, parent.height)
                width: root.span(topArea.headerColumns, 1, 1, parent.width)
                height: root.span(topArea.lineRows, 1, 1, parent.height)
                text: keyboard.headerText
                color: theme.text
                font.pixelSize: 23 * root.unit
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }

            Text {
                objectName: "subLabel"
                x: root.offset(topArea.headerColumns, 1, parent.width)
                y: root.offset(topArea.lineRows, 2, parent.height)
                width: root.span(topArea.headerColumns, 1, 1, parent.width)
                height: root.span(topArea.lineRows, 2, 1, parent.height)
                text: keyboard.subText
                color: theme.text
                font.pixelSize: 17 * root.unit
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }

            Text {
                objectName: "lineCharactersLabel"
                x: root.offset(topArea.lineColumns, 1, parent.width)
                y: root.offset(topArea.lineRows, 5, parent.height)
                width: root.span(topArea.lineColumns, 1, 1, parent.width)
                text: keyboard.charactersText
                color: theme.text
                font.pixelSize: 17 * root.unit
                topPadding: 4
            }
        }

        Text {
            objectName: "boxCharactersLabel"
            visible: !keyboard.isInline && keyboard.boxMode
            x: root.offset(topArea.boxColumns, 1, parent.width)
            y: root.offset(topArea.boxRows, 2, parent.height)
            width: root.span(topArea.boxColumns, 1, 1, parent.width)
            horizontalAlignment: Text.AlignRight
            text: keyboard.charactersText
            color: theme.text
            font.pixelSize: 17 * root.unit
            topPadding: 4
        }

        Loader {
            id: field
            visible: !keyboard.isInline
            active: !keyboard.isInline
            x: keyboard.boxMode ? root.offset(topArea.boxColumns, 1, parent.width)
                                : root.offset(topArea.lineColumns, 1, parent.width)
            y: keyboard.boxMode ? root.offset(topArea.boxRows, 1, parent.height)
                                : root.offset(topArea.lineRows, 4, parent.height)
            width: keyboard.boxMode ? root.span(topArea.boxColumns, 1, 1, parent.width)
                                    : root.span(topArea.lineColumns, 1, 1, parent.width)
            height: keyboard.boxMode ? root.span(topArea.boxRows, 1, 1, parent.height)
                                     : root.span(topArea.lineRows, 4, 1, parent.height)
            sourceComponent: keyboard.boxMode ? boxField : lineField
            onLoaded: root.syncField()
        }
    }

    Component {
        id: lineField

        C.TextField {
            objectName: "lineEdit"
            focus: true
            color: theme.text
            placeholderText: keyboard.guideText
            placeholderTextColor: theme.placeholderText
            selectionColor: theme.highlight
            selectedTextColor: theme.highlightedText
            font.pixelSize: 26 * root.unit
            maximumLength: keyboard.maxLength
            echoMode: keyboard.passwordMode ? TextInput.Password : TextInput.Normal
            verticalAlignment: TextInput.AlignVCenter
            background: Rectangle {
                color: theme.base
                radius: theme.controlRadius
                border.width: 1
                border.color: theme.border
            }
            onTextEdited: {
                if (!root.syncing) {
                    keyboard.editText(text, cursorPosition);
                }
            }
            onCursorPositionChanged: {
                if (!root.syncing) {
                    keyboard.moveCursor(cursorPosition);
                }
            }
            onAccepted: Qt.callLater(keyboard.submitFromReturn)
        }
    }

    Component {
        id: boxField

        C.ScrollView {
            property alias text: area.text
            property alias cursorPosition: area.cursorPosition

            function forceActiveFocus() {
                area.forceActiveFocus();
            }

            C.TextArea {
                id: area
                objectName: "boxEdit"
                focus: true
                color: theme.text
                placeholderText: keyboard.guideText
                placeholderTextColor: theme.placeholderText
                selectionColor: theme.highlight
                selectedTextColor: theme.highlightedText
                font.pixelSize: 26 * root.unit
                wrapMode: TextEdit.Wrap
                background: Rectangle {
                    color: theme.base
                    radius: theme.controlRadius
                    border.width: 1
                    border.color: theme.border
                }
                onTextChanged: {
                    if (!root.syncing) {
                        keyboard.editText(text, cursorPosition);
                    }
                }
                onCursorPositionChanged: {
                    if (!root.syncing) {
                        keyboard.moveCursor(cursorPosition);
                    }
                }
            }
        }
    }

    Rectangle {
        id: keyArea

        x: 0
        y: topArea.height
        width: root.width
        height: root.height - topArea.height
        color: theme.alternateBase

        Repeater {
            model: root.layout.keys

            delegate: Item {
                id: keyItem

                required property int modelData
                readonly property var info: root.allKeys[modelData]
                readonly property bool keyEnabled: keyboard.keyEnabled[modelData]
                readonly property bool focused: keyboard.focusedKey === modelData
                readonly property bool labelKey: info.role !== "character"
                                                 && info.role !== "leftOptional"
                                                 && info.role !== "rightOptional"

                objectName: "key_" + root.layout.name + "_" + info.name
                visible: keyboard.keyVisible[modelData]
                x: root.offset(root.layout.columnStretch, info.column, keyArea.width)
                y: root.offset(root.layout.rowStretch, info.row, keyArea.height)
                width: root.span(root.layout.columnStretch, info.column, info.columnSpan,
                                 keyArea.width)
                height: root.span(root.layout.rowStretch, info.row, info.rowSpan, keyArea.height)

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: Math.max(2, 3 * root.unit)
                    radius: theme.compactRadius
                    opacity: keyItem.keyEnabled ? 1 : 0.4
                    color: keyMouse.pressed ? theme.mid
                                            : (keyItem.info.role === "ok" ? theme.highlight
                                                                          : theme.button)
                    border.width: keyItem.focused ? Math.max(2, 4 * root.unit) : 1
                    border.color: keyItem.focused ? theme.highlight : theme.border

                    Text {
                        anchors.centerIn: parent
                        visible: keyItem.info.role !== "backspace"
                                 && keyItem.info.role !== "shift"
                        text: keyItem.info.label
                        color: keyItem.info.role === "ok" ? theme.highlightedText : theme.buttonText
                        font.pixelSize: (keyItem.labelKey ? 18 : 28) * root.unit
                    }

                    Image {
                        anchors.centerIn: parent
                        visible: keyItem.info.role === "backspace" || keyItem.info.role === "shift"
                        width: 36 * root.unit * 3 / 4
                        height: width
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        source: {
                            if (keyItem.info.role === "backspace") {
                                return root.overlay("osk_button_backspace");
                            }
                            if (keyItem.info.role !== "shift") {
                                return "";
                            }
                            if (keyboard.layoutIndex === 0) {
                                return root.overlay("osk_button_shift");
                            }
                            return keyboard.capsLock ? "qrc:/overlay/osk_button_shift_lock_on.png"
                                                     : "qrc:/overlay/osk_button_shift_lock_off.png";
                        }
                    }
                }

                MouseArea {
                    id: keyMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: keyItem.keyEnabled
                    onEntered: keyboard.hoverKey(keyItem.modelData)
                    onClicked: keyboard.pressKey(keyItem.modelData)
                }
            }
        }

        Row {
            id: legend

            readonly property int legendRow: root.layout.rowStretch.length - 1
            readonly property real legendHeight: root.span(root.layout.rowStretch, legendRow, 1,
                                                           keyArea.height)
            readonly property real iconSize: legendHeight * 0.45

            anchors.right: parent.right
            anchors.rightMargin: root.offset(root.layout.columnStretch, 1, keyArea.width)
            y: root.offset(root.layout.rowStretch, legendRow, keyArea.height)
                + (legendHeight - height) / 2
            height: iconSize
            spacing: 8 * root.unit

            Repeater {
                model: [
                    { image: keyboard.controllerImage, wide: true, shown: keyboard.controllerImage.length > 0 },
                    { image: root.overlay("button_L") },
                    { image: root.overlay("arrow_left") },
                    { image: root.overlay("button_R") },
                    { image: root.overlay("arrow_right") },
                    { image: root.overlay("button_press_stick"), shown: !root.numberPad },
                    {
                        label: keyboard.layoutIndex === 0
                               ? qsTranslate("QtSoftwareKeyboardDialog", "Shift")
                               : (keyboard.capsLock
                                  ? qsTranslate("QtSoftwareKeyboardDialog", "Caps Lock Off")
                                  : qsTranslate("QtSoftwareKeyboardDialog", "Caps Lock")),
                        shown: !root.numberPad
                    },
                    { image: root.overlay("button_X") },
                    { label: qsTranslate("QtSoftwareKeyboardDialog", "Cancel") },
                    { image: root.overlay("button_A") },
                    { label: qsTranslate("QtSoftwareKeyboardDialog", "Enter") }
                ]

                delegate: Item {
                    id: legendEntry

                    required property var modelData

                    visible: modelData.shown === undefined || modelData.shown
                    height: legend.iconSize
                    width: modelData.label !== undefined
                           ? legendLabel.implicitWidth
                           : legend.iconSize * (modelData.wide ? 2 : 1)

                    Image {
                        anchors.fill: parent
                        visible: legendEntry.modelData.image !== undefined
                        source: legendEntry.modelData.image !== undefined
                                ? legendEntry.modelData.image : ""
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }

                    Text {
                        id: legendLabel
                        anchors.verticalCenter: parent.verticalCenter
                        visible: legendEntry.modelData.label !== undefined
                        text: legendEntry.modelData.label !== undefined
                              ? legendEntry.modelData.label : ""
                        color: theme.text
                        font.pixelSize: 18 * root.unit
                    }
                }
            }
        }
    }
}
