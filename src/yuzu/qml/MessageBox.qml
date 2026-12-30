// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    readonly property var iconGlyphs: ({
        "information": "i",
        "warning": "!",
        "critical": "\u2715",
        "question": "?"
    })
    readonly property bool hasIcon: messageBox.iconName.length > 0
    readonly property bool hasInput: messageBox.inputKind.length > 0

    readonly property bool hasDetails: messageBox.detailedText.length > 0

    implicitWidth: hasDetails ? 700
                              : Math.min(560, Math.max(hasInput ? 440 : 360,
                                                       bodyText.implicitWidth + 96))
    implicitHeight: layout.implicitHeight + 24
    color: theme.window
    focus: true

    Keys.onEscapePressed: messageBox.escape()
    Keys.onReturnPressed: messageBox.click(messageBox.defaultButton)
    Keys.onEnterPressed: messageBox.click(messageBox.defaultButton)

    ColumnLayout {
        id: layout
        anchors.fill: parent
        anchors.margins: 12
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: !root.hasDetails
            spacing: 12

            Rectangle {
                objectName: "messageIcon"
                visible: root.hasIcon
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 32
                Layout.preferredHeight: 32
                radius: 16
                color: messageBox.iconColor.length > 0 ? messageBox.iconColor : theme.highlight

                Text {
                    anchors.centerIn: parent
                    text: root.hasIcon ? root.iconGlyphs[messageBox.iconName] : ""
                    color: "white"
                    font.pixelSize: 18
                    font.bold: true
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    id: bodyText
                    objectName: "messageText"
                    Layout.fillWidth: true
                    Layout.maximumWidth: root.hasDetails ? 620 : 460
                    visible: text.length > 0
                    text: messageBox.text
                    textFormat: messageBox.textFormat
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                    onLinkActivated: function(link) {
                        Qt.openUrlExternally(link);
                    }
                }

                Text {
                    objectName: "messageInformativeText"
                    Layout.fillWidth: true
                    visible: messageBox.informativeText.length > 0
                    text: messageBox.informativeText
                    textFormat: messageBox.textFormat
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                    onLinkActivated: function(link) {
                        Qt.openUrlExternally(link);
                    }
                }

                Text {
                    objectName: "messageInputLabel"
                    Layout.fillWidth: true
                    visible: root.hasInput && messageBox.inputLabel.length > 0
                    text: messageBox.inputLabel
                    textFormat: Text.AutoText
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                }

                SettingsTextField {
                    objectName: "messageInput"
                    Layout.fillWidth: true
                    visible: messageBox.inputKind === "text" || messageBox.inputKind === "password"
                    echoMode: messageBox.inputKind === "password" ? TextInput.Password
                                                                  : TextInput.Normal
                    text: messageBox.inputText
                    placeholderText: messageBox.inputPlaceholder
                    focus: visible
                    onTextEdited: messageBox.inputText = text
                    onAccepted: messageBox.click(messageBox.defaultButton)
                }

                SettingsComboBox {
                    objectName: "messageItemInput"
                    Layout.fillWidth: true
                    visible: messageBox.inputKind === "item"
                    options: messageBox.inputItems.map(function(item) {
                        return { text: item };
                    })
                    currentIndex: messageBox.inputIndex
                    focus: visible
                    onActivated: function(index) {
                        messageBox.inputIndex = index;
                    }
                }

                SettingsSpinBox {
                    objectName: "messageIntInput"
                    Layout.fillWidth: true
                    visible: messageBox.inputKind === "integer"
                    from: messageBox.inputMinimum
                    to: messageBox.inputMaximum
                    value: messageBox.inputValue
                    focus: visible
                    onValueModified: function(value) {
                        messageBox.inputValue = value;
                    }
                }

                SettingsCheckBox {
                    objectName: "messageCheckBox"
                    Layout.fillWidth: true
                    visible: messageBox.checkBoxText.length > 0
                    text: messageBox.checkBoxText
                    checked: messageBox.checked
                    onToggled: messageBox.checked = checked
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 380
            visible: root.hasDetails
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            C.ScrollView {
                anchors.fill: parent
                anchors.margins: 4
                clip: true

                C.TextArea {
                    objectName: "messageDetails"
                    readOnly: true
                    text: messageBox.detailedText
                    color: theme.text
                    selectionColor: theme.highlight
                    selectedTextColor: theme.highlightedText
                    font.pixelSize: theme.fontSize
                    font.family: "monospace"
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    background: null
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            Repeater {
                model: messageBox.buttons

                delegate: SettingsButton {
                    required property var modelData
                    required property int index

                    objectName: modelData.objectName.length > 0 ? modelData.objectName
                                                                : "messageButton" + index
                    visible: modelData.visible
                    text: modelData.text
                    focus: !root.hasInput && index === messageBox.defaultButton
                    highlighted: index === messageBox.defaultButton
                    onClicked: messageBox.click(index)
                    Keys.onReturnPressed: messageBox.click(index)
                    Keys.onEnterPressed: messageBox.click(index)
                    Keys.onLeftPressed: nextItemInFocusChain(false).forceActiveFocus()
                    Keys.onRightPressed: nextItemInFocusChain(true).forceActiveFocus()
                }
            }
        }
    }
}
