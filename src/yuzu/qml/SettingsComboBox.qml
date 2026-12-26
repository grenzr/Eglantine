// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

Item {
    id: root

    property var options: []
    property int currentIndex: -1
    property string placeholder: ""
    property int highlightedIndex: -1
    property bool hovered: fieldHover.hovered
    property string toolTip: ""
    property Item tooltipHost: null

    readonly property string displayText: currentIndex >= 0 && currentIndex < options.length
                                           ? options[currentIndex].text
                                           : placeholder

    signal activated(int index)
    signal popupAboutToOpen()

    focus: true
    activeFocusOnTab: true
    opacity: enabled ? 1 : 0.7
    implicitHeight: 30

    function openPopup() {
        if (!enabled || options.length === 0) {
            return;
        }
        popupAboutToOpen();
        highlightedIndex = currentIndex >= 0 && currentIndex < options.length ? currentIndex : 0;
        popup.open();
        optionList.positionViewAtIndex(highlightedIndex, ListView.Contain);
    }

    function closePopup() {
        popup.close();
    }

    Keys.onPressed: function(event) {
        if (!enabled) {
            return;
        }
        if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            if (popup.visible) {
                if (highlightedIndex >= 0 && highlightedIndex < options.length) {
                    root.activated(highlightedIndex);
                }
                popup.close();
            } else {
                root.openPopup();
            }
            event.accepted = true;
        } else if (event.key === Qt.Key_Down) {
            if (!popup.visible) {
                root.openPopup();
            } else if (highlightedIndex < options.length - 1) {
                ++highlightedIndex;
                optionList.positionViewAtIndex(highlightedIndex, ListView.Contain);
            }
            event.accepted = true;
        } else if (event.key === Qt.Key_Up) {
            if (!popup.visible) {
                root.openPopup();
            } else if (highlightedIndex > 0) {
                --highlightedIndex;
                optionList.positionViewAtIndex(highlightedIndex, ListView.Contain);
            }
            event.accepted = true;
        } else if (event.key === Qt.Key_Escape && popup.visible) {
            popup.close();
            event.accepted = true;
        }
    }

    Rectangle {
        id: field
        anchors.fill: parent
        radius: 8
        color: root.enabled ? theme.base : theme.window
        border.width: root.activeFocus ? 2 : 1
        border.color: !root.enabled ? theme.midlight
                                    : (root.hovered || popup.visible ? theme.highlight : theme.mid)

        Text {
            anchors.left: parent.left
            anchors.right: arrow.left
            anchors.leftMargin: 10
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            text: root.displayText
            color: root.enabled ? theme.text : theme.disabledText
            font.pixelSize: theme.fontSize
            elide: Text.ElideRight
        }

        Text {
            id: arrow
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: "\u25BE"
            color: root.enabled ? theme.text : theme.disabledText
            font.pixelSize: 11
        }
    }

    HoverHandler {
        id: fieldHover
        enabled: root.enabled
    }

    SettingsToolTip {
        host: root.tooltipHost ? root.tooltipHost : root.parent
        anchorItem: root
        active: fieldHover.hovered && root.toolTip.length > 0
        text: root.toolTip
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.enabled
        onClicked: {
            root.forceActiveFocus();
            if (popup.visible) {
                popup.close();
            } else {
                root.openPopup();
            }
        }
    }

    C.Popup {
        id: popup
        x: 2
        y: root.height + 2
        width: Math.max(0, root.width - 4)
        height: Math.min(optionList.contentHeight + 8, 240)
        padding: 4
        modal: true
        closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside
        background: Rectangle {
            color: theme.window
            border.width: 1
            border.color: theme.mid
            radius: 8
        }
        contentItem: ListView {
            id: optionList
            clip: true
            implicitHeight: contentHeight
            model: root.options
            currentIndex: root.highlightedIndex
            highlightMoveDuration: 0
            boundsBehavior: Flickable.StopAtBounds
            C.ScrollIndicator.vertical: C.ScrollIndicator {}

            delegate: Rectangle {
                id: optionRow
                required property var modelData
                required property int index
                width: optionList.width
                height: 30
                radius: 5
                color: index === root.currentIndex
                           ? theme.highlight
                           : (index === root.highlightedIndex || optionMouse.containsMouse
                              ? theme.alternateBase : "transparent")

                Text {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: optionRow.modelData.text
                    color: optionRow.index === root.currentIndex ? theme.highlightedText : theme.text
                    font.pixelSize: theme.fontSize
                    elide: Text.ElideRight
                }

                MouseArea {
                    id: optionMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        root.activated(optionRow.index);
                        popup.close();
                        root.forceActiveFocus();
                    }
                }
            }
        }
    }
}
