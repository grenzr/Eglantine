// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    readonly property int padding: 6
    readonly property int borderWidth: 1
    readonly property int itemHorizontalPadding: 24
    readonly property int itemVerticalPadding: 6
    readonly property int iconPadding: 8
    readonly property int iconSize: 16
    readonly property int iconSpacing: 8
    readonly property int separatorMarginVertical: 3
    readonly property int separatorMarginHorizontal: 7

    FontMetrics {
        id: textMetrics

        font.pixelSize: theme.fontSize
    }

    readonly property int rowHeight: textMetrics.height + 2 * itemVerticalPadding
    readonly property bool hasIndicators: {
        for (const entry of popup.entries) {
            if (entry.checkable || entry.icon.length > 0) {
                return true;
            }
        }
        return false;
    }
    readonly property int labelLeftPadding: hasIndicators
                                           ? iconPadding + iconSize + iconSpacing
                                           : itemHorizontalPadding

    function itemFor(index) {
        return repeater.itemAt(index);
    }

    function openCurrent() {
        const item = itemFor(popup.currentIndex);
        if (item) {
            popup.openSubmenu(popup.currentIndex, item.y + column.y, item.height, true);
        }
    }

    implicitWidth: Math.max(180, column.implicitWidth + 2 * (padding + borderWidth))
    implicitHeight: column.implicitHeight + 2 * (padding + borderWidth)
    color: theme.window
    border.width: borderWidth
    border.color: theme.mid
    radius: theme.panelRadius
    focus: true

    Accessible.role: Accessible.PopupMenu

    Keys.onPressed: function(event) {
        const item = itemFor(popup.currentIndex);
        const y = item ? item.y + column.y : 0;
        const h = item ? item.height : root.rowHeight;
        switch (event.key) {
        case Qt.Key_Up:
            popup.moveCurrent(-1);
            break;
        case Qt.Key_Down:
            popup.moveCurrent(1);
            break;
        case Qt.Key_Home:
            popup.currentIndex = -1;
            popup.moveCurrent(1);
            break;
        case Qt.Key_End:
            popup.currentIndex = 0;
            popup.moveCurrent(-1);
            break;
        case Qt.Key_Left:
            popup.stepLeft();
            break;
        case Qt.Key_Right:
            popup.stepRight(y, h);
            break;
        case Qt.Key_Escape:
            popup.closeLevel();
            break;
        case Qt.Key_Return:
        case Qt.Key_Enter:
        case Qt.Key_Space:
            if (popup.currentIndex >= 0 && popup.entries[popup.currentIndex].hasSubmenu) {
                root.openCurrent();
            } else {
                popup.activate(popup.currentIndex);
            }
            break;
        default:
            if (!popup.activateMnemonic(event.text)) {
                return;
            }
        }
        event.accepted = true;
    }

    ColumnLayout {
        id: column

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: root.padding + root.borderWidth
        spacing: 0

        Repeater {
            id: repeater

            model: popup.entries

            delegate: Item {
                id: entryItem

                required property var modelData
                required property int index

                readonly property bool current: popup.currentIndex === index
                readonly property bool usable: !modelData.separator && modelData.enabled

                Layout.fillWidth: true
                Layout.preferredHeight: modelData.separator
                                        ? 1 + 2 * root.separatorMarginVertical
                                        : root.rowHeight
                implicitWidth: modelData.separator
                               ? 0
                               : root.labelLeftPadding + label.implicitWidth
                                 + (modelData.shortcut.length > 0 ? shortcut.implicitWidth + 16 : 0)
                                 + root.itemHorizontalPadding

                Accessible.role: modelData.separator ? Accessible.Separator : Accessible.MenuItem
                Accessible.name: modelData.separator ? "" : modelData.text
                Accessible.checkable: !modelData.separator && modelData.checkable
                Accessible.checked: !modelData.separator && modelData.checked

                Rectangle {
                    visible: entryItem.modelData.separator
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: root.separatorMarginHorizontal
                    anchors.rightMargin: root.separatorMarginHorizontal
                    height: 1
                    color: theme.midlight
                }

                Rectangle {
                    visible: !entryItem.modelData.separator && entryItem.current
                             && entryItem.modelData.enabled
                    anchors.fill: parent
                    radius: 7
                    color: theme.highlight
                }

                Item {
                    id: indicator

                    visible: !entryItem.modelData.separator && root.hasIndicators
                    anchors.left: parent.left
                    anchors.leftMargin: root.iconPadding
                    anchors.verticalCenter: parent.verticalCenter
                    width: root.iconSize
                    height: root.iconSize

                    Image {
                        anchors.fill: parent
                        visible: !entryItem.modelData.separator && !entryItem.modelData.checkable
                                 && entryItem.modelData.icon.length > 0
                        source: visible ? entryItem.modelData.icon : ""
                        sourceSize: Qt.size(16, 16)
                        opacity: entryItem.modelData.enabled ? 1 : theme.disabledOpacity
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        visible: !entryItem.modelData.separator && entryItem.modelData.checkable
                        width: 14
                        height: 14
                        radius: entryItem.modelData.radio ? 7 : 3
                        color: "transparent"
                        border.width: 1
                        border.color: entryItem.current ? theme.highlightedText : theme.border

                        Rectangle {
                            anchors.centerIn: parent
                            visible: !entryItem.modelData.separator && entryItem.modelData.checked
                            width: 8
                            height: 8
                            radius: entryItem.modelData.radio ? 4 : 2
                            color: entryItem.current ? theme.highlightedText : theme.highlight
                        }
                    }
                }

                Text {
                    id: label

                    visible: !entryItem.modelData.separator
                    anchors.left: parent.left
                    anchors.leftMargin: root.labelLeftPadding
                    anchors.verticalCenter: parent.verticalCenter
                    text: entryItem.modelData.separator ? "" : entryItem.modelData.text
                    font.pixelSize: theme.fontSize
                    color: !entryItem.usable ? theme.disabledText
                                             : (entryItem.current ? theme.highlightedText
                                                                  : theme.text)
                }

                Text {
                    id: shortcut

                    visible: !entryItem.modelData.separator && entryItem.modelData.shortcut.length > 0
                    anchors.right: arrow.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: entryItem.modelData.separator ? "" : entryItem.modelData.shortcut
                    font.pixelSize: theme.fontSize
                    color: label.color
                    opacity: 0.75
                }

                Text {
                    id: arrow

                    anchors.right: parent.right
                    anchors.rightMargin: root.iconPadding
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8
                    text: !entryItem.modelData.separator && entryItem.modelData.hasSubmenu ? "\u203A" : ""
                    font.pixelSize: theme.fontSize + 2
                    color: label.color
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: !entryItem.modelData.separator
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onEntered: popup.hoverEntry(entryItem.index, entryItem.y + column.y,
                                                entryItem.height)
                    onReleased: function(mouse) {
                        if (!containsMouse) {
                            return;
                        }
                        if (entryItem.modelData.hasSubmenu) {
                            popup.openSubmenu(entryItem.index, entryItem.y + column.y,
                                              entryItem.height, false);
                        } else {
                            popup.activate(entryItem.index);
                        }
                    }
                }
            }
        }
    }
}
