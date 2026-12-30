// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    readonly property bool hasTitle: dialog.titleText.length > 0
    readonly property int horizontalAlign: (dialog.textAlignment & 0x0f) !== 0
                                           ? (dialog.textAlignment & 0x0f) : Text.AlignLeft
    readonly property int verticalAlign: (dialog.textAlignment & 0xe0) !== 0
                                         ? (dialog.textAlignment & 0xe0) : Text.AlignTop

    color: Qt.rgba(14 / 255, 8 / 255, 11 / 255, 0.62)

    function buttons() {
        const list = [];
        if (leftButton.visible) {
            list.push(leftButton);
        }
        if (rightButton.visible) {
            list.push(rightButton);
        }
        return list;
    }

    function move(forward) {
        const list = buttons();
        if (list.length === 0) {
            return;
        }
        let current = list.findIndex(button => button.activeFocus);
        if (current < 0) {
            current = forward ? -1 : list.length;
        }
        const next = forward ? Math.min(list.length - 1, current + 1) : Math.max(0, current - 1);
        list[next].forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason);
    }

    function activate() {
        if (leftButton.activeFocus) {
            dialog.pressLeft();
        } else if (rightButton.activeFocus) {
            dialog.pressRight();
        }
    }

    Connections {
        target: dialog
        function onNavigateRequested(forward) {
            root.move(forward);
        }
        function onActivateRequested() {
            root.activate();
        }
    }

    component OverlayButton: C.Button {
        id: button

        hoverEnabled: true
        font.pointSize: Math.max(1, dialog.buttonFontSize)
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        Keys.onLeftPressed: root.move(false)
        Keys.onRightPressed: root.move(true)

        background: Rectangle {
            radius: theme.panelRadius
            color: button.down ? theme.mid
                               : (button.hovered ? theme.midlight : theme.button)
            border.width: button.activeFocus ? 2 : 1
            border.color: button.activeFocus || button.hovered ? theme.highlight : theme.border
        }

        contentItem: Text {
            text: button.text
            color: theme.buttonText
            font: button.font
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }

    Rectangle {
        id: content
        objectName: "overlayContent"

        width: root.width * (dialog.richText ? 950 / 1280 : 780 / 1280)
        height: root.height * (dialog.richText ? 520 / 720 : 300 / 720)
        anchors.centerIn: parent
        radius: 16
        color: theme.alternateBase

        readonly property real unit: height / (dialog.richText ? 520 : 301)

        Column {
            anchors.fill: parent

            Text {
                objectName: "overlayTitle"
                width: parent.width
                height: root.hasTitle ? content.unit * 70 : 0
                visible: root.hasTitle
                leftPadding: 14
                rightPadding: 14
                text: dialog.titleText
                color: theme.windowText
                font.pointSize: Math.max(1, dialog.titleFontSize)
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignBottom
                elide: Text.ElideRight
            }

            Item {
                width: parent.width
                height: content.unit * (dialog.richText ? (root.hasTitle ? 368 : 438)
                                                        : (root.hasTitle ? 149 : 219))
                        + (dialog.hasButtons ? 0 : content.unit * 82)

                Text {
                    objectName: "overlayBody"
                    anchors.fill: parent
                    anchors.margins: 14
                    visible: !dialog.richText
                    text: dialog.richText ? "" : dialog.bodyText
                    textFormat: Text.AutoText
                    color: theme.windowText
                    font.pointSize: Math.max(1, dialog.bodyFontSize)
                    wrapMode: Text.WordWrap
                    horizontalAlignment: root.horizontalAlign
                    verticalAlignment: root.verticalAlign
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 14
                    visible: dialog.richText
                    radius: theme.panelRadius
                    color: theme.base

                    Flickable {
                        id: richFlick
                        anchors.fill: parent
                        anchors.margins: 8
                        clip: true
                        contentWidth: width
                        contentHeight: richBody.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds
                        C.ScrollBar.vertical: C.ScrollBar {}

                        Text {
                            id: richBody
                            objectName: "overlayRichBody"
                            width: richFlick.width
                            text: dialog.richText ? dialog.bodyText : ""
                            textFormat: Text.RichText
                            color: theme.windowText
                            linkColor: theme.link
                            font.pointSize: Math.max(1, dialog.bodyFontSize)
                            wrapMode: Text.WordWrap
                            horizontalAlignment: root.horizontalAlign
                            onLinkActivated: function(link) {
                                Qt.openUrlExternally(link);
                            }
                        }
                    }
                }
            }

            Row {
                id: buttonRow
                width: parent.width
                height: dialog.hasButtons ? content.unit * 82 : 0
                visible: dialog.hasButtons
                spacing: 0

                readonly property int count: (leftButton.visible ? 1 : 0)
                                             + (rightButton.visible ? 1 : 0)

                OverlayButton {
                    id: leftButton
                    objectName: "overlayLeftButton"
                    visible: dialog.leftButtonText.length > 0
                    width: buttonRow.width / Math.max(1, buttonRow.count)
                    height: buttonRow.height
                    text: dialog.leftButtonText
                    focus: visible
                    onClicked: dialog.pressLeft()
                }

                OverlayButton {
                    id: rightButton
                    objectName: "overlayRightButton"
                    visible: dialog.rightButtonText.length > 0
                    width: buttonRow.width / Math.max(1, buttonRow.count)
                    height: buttonRow.height
                    text: dialog.rightButtonText
                    focus: visible && !leftButton.visible
                    onClicked: dialog.pressRight()
                }
            }
        }
    }
}
