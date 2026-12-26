// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Item {
    id: hotkeysRoot

    property int selectedGroup: -1
    property int selectedAction: -1

    readonly property real rowHeight: 30
    readonly property real headerHeight: 30
    readonly property real scrollReserve: 12
    readonly property real hotkeyColumnWidth:
        Math.max(120, Math.min(360, Math.max(page.hotkeyWidthHint,
                                             hotkeyHeader.implicitWidth + 24)))
    readonly property real controllerColumnWidth:
        Math.max(120, Math.min(360, Math.max(page.controllerWidthHint,
                                             controllerHeader.implicitWidth + 24)))

    function visibleActions() {
        const result = [];
        const groups = page.hotkeyGroups;
        for (let g = 0; g < groups.length; ++g) {
            const actions = groups[g].actions;
            for (let a = 0; a < actions.length; ++a) {
                result.push({ group: g, action: a });
            }
        }
        return result;
    }

    function actionRowOffset(groupIndex, actionIndex) {
        const groups = page.hotkeyGroups;
        let offset = 0;
        for (let g = 0; g < groups.length && g <= groupIndex; ++g) {
            offset += rowHeight;
            if (g === groupIndex) {
                return offset + actionIndex * rowHeight;
            }
            offset += groups[g].actions.length * rowHeight;
        }
        return -1;
    }

    function ensureActionVisible(groupIndex, actionIndex) {
        const offset = actionRowOffset(groupIndex, actionIndex);
        if (offset < 0) {
            return;
        }
        const viewHeight = tableFlick.height;
        const maxY = Math.max(0, tableFlick.contentHeight - viewHeight);
        const top = tableFlick.contentY;
        if (offset < top) {
            tableFlick.contentY = Math.min(maxY, offset);
        } else if (offset + rowHeight > top + viewHeight) {
            tableFlick.contentY = Math.min(maxY, offset + rowHeight - viewHeight);
        }
    }

    function selectAction(groupIndex, actionIndex) {
        selectedGroup = groupIndex;
        selectedAction = actionIndex;
        tableFlick.forceActiveFocus();
        ensureActionVisible(groupIndex, actionIndex);
    }

    function activateSelectedAction() {
        if (selectedGroup >= 0 && selectedAction >= 0) {
            page.configureHotkey(selectedGroup, selectedAction);
        }
    }

    function showSelectedContextMenu() {
        if (selectedGroup < 0 || selectedAction < 0) {
            return;
        }
        const offset = actionRowOffset(selectedGroup, selectedAction);
        if (offset < 0) {
            return;
        }
        const viewY = Math.max(1, Math.min(tableFlick.height - 1,
                                          offset - tableFlick.contentY + rowHeight / 2));
        const point = tableFlick.mapToGlobal(120, viewY);
        page.showContextMenu(selectedGroup, selectedAction, 1,
                             Math.round(point.x), Math.round(point.y));
    }

    SettingsCard {
        id: card

        x: 12
        y: 12
        width: parent.width - 24
        height: parent.height - 24
        spacing: 8
        title: qsTr("Hotkey Settings")

        RowLayout {
            id: introRow

            width: parent.width
            spacing: 8

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Double-click on a binding to change it.")
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }

            SettingsButton {
                text: qsTr("Clear All")
                onClicked: page.clearAll()
            }

            SettingsButton {
                text: qsTr("Restore Defaults")
                onClicked: page.restoreDefaults()
            }
        }

        Rectangle {
            id: tableFrame

            width: parent.width
            height: Math.max(90, hotkeysRoot.height - 24 - card.chromeHeight
                                 - introRow.height - card.spacing)
            radius: 6
            color: theme.base
            border.width: 1
            border.color: tableFlick.activeFocus ? theme.highlight : theme.mid
            clip: true

            Rectangle {
                id: headerRow

                x: 0
                y: 0
                width: parent.width
                height: hotkeysRoot.headerHeight
                color: theme.window

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8 + (tableFlick.needsScrollBar
                                             ? hotkeysRoot.scrollReserve : 0)
                    spacing: 8

                    Text {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.alignment: Qt.AlignVCenter
                        text: qsTr("Action")
                        color: theme.text
                        font.pixelSize: theme.fontSize
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Text {
                        id: hotkeyHeader

                        Layout.preferredWidth: hotkeysRoot.hotkeyColumnWidth
                        Layout.maximumWidth: hotkeysRoot.hotkeyColumnWidth
                        Layout.alignment: Qt.AlignVCenter
                        text: qsTr("Hotkey")
                        color: theme.text
                        font.pixelSize: theme.fontSize
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Text {
                        id: controllerHeader

                        Layout.preferredWidth: hotkeysRoot.controllerColumnWidth
                        Layout.maximumWidth: hotkeysRoot.controllerColumnWidth
                        Layout.alignment: Qt.AlignVCenter
                        text: qsTr("Controller Hotkey")
                        color: theme.text
                        font.pixelSize: theme.fontSize
                        font.bold: true
                        elide: Text.ElideRight
                    }
                }
            }

            Flickable {
                id: tableFlick

                x: 0
                y: headerRow.height
                width: parent.width
                height: parent.height - headerRow.height
                contentWidth: width
                contentHeight: rowsColumn.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                activeFocusOnTab: true
                focus: true
                readonly property bool needsScrollBar: contentHeight > height

                C.ScrollBar.vertical: C.ScrollBar {
                    policy: tableFlick.needsScrollBar
                            ? C.ScrollBar.AlwaysOn : C.ScrollBar.AlwaysOff
                    width: 10
                }

                Keys.onPressed: function(event) {
                    const groups = page.hotkeyGroups;
                    if (groups.length === 0) {
                        return;
                    }

                    if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                        const visible = hotkeysRoot.visibleActions();
                        if (visible.length === 0) {
                            event.accepted = true;
                            return;
                        }
                        let position = -1;
                        for (let i = 0; i < visible.length; ++i) {
                            if (visible[i].group === hotkeysRoot.selectedGroup
                                && visible[i].action === hotkeysRoot.selectedAction) {
                                position = i;
                                break;
                            }
                        }
                        let next = 0;
                        if (event.key === Qt.Key_Down) {
                            next = position < 0 ? 0 : Math.min(visible.length - 1, position + 1);
                        } else {
                            next = position < 0 ? visible.length - 1 : Math.max(0, position - 1);
                        }
                        hotkeysRoot.selectAction(visible[next].group, visible[next].action);
                        event.accepted = true;
                        return;
                    }

                    if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                        const visible = hotkeysRoot.visibleActions();
                        if (visible.length > 0) {
                            const target = event.key === Qt.Key_Home
                                           ? visible[0] : visible[visible.length - 1];
                            hotkeysRoot.selectAction(target.group, target.action);
                        }
                        event.accepted = true;
                        return;
                    }

                    if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                        hotkeysRoot.activateSelectedAction();
                        event.accepted = true;
                        return;
                    }

                    if (event.key === Qt.Key_Menu
                        || (event.key === Qt.Key_F10
                            && (event.modifiers & Qt.ShiftModifier))) {
                        hotkeysRoot.showSelectedContextMenu();
                        event.accepted = true;
                    }
                }

                Column {
                    id: rowsColumn

                    width: tableFlick.width - (tableFlick.needsScrollBar
                                               ? hotkeysRoot.scrollReserve : 0)
                    spacing: 0

                    Repeater {
                        model: page.hotkeyGroups

                        delegate: Column {
                            id: groupDelegate

                            required property var modelData
                            required property int index

                            width: rowsColumn.width
                            spacing: 0

                            Rectangle {
                                id: groupHeader

                                width: parent.width
                                height: hotkeysRoot.rowHeight
                                color: theme.alternateBase

                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 8
                                    anchors.right: parent.right
                                    anchors.rightMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: groupDelegate.modelData.name
                                    color: theme.text
                                    font.pixelSize: theme.fontSize
                                    font.bold: true
                                    elide: Text.ElideRight
                                }
                            }

                            Repeater {
                                model: groupDelegate.modelData.actions

                                delegate: Rectangle {
                                    id: actionRow

                                    required property var modelData
                                    required property int index

                                    readonly property bool selected:
                                        hotkeysRoot.selectedGroup === groupDelegate.index
                                        && hotkeysRoot.selectedAction === index

                                    width: groupDelegate.width
                                    height: hotkeysRoot.rowHeight
                                    color: selected ? theme.highlight
                                                    : (rowHover.hovered ? theme.alternateBase
                                                                        : "transparent")

                                    Accessible.role: Accessible.ListItem
                                    Accessible.name: actionRow.modelData.actionName + ", "
                                                     + actionRow.modelData.hotkey + ", "
                                                     + actionRow.modelData.controllerHotkey

                                    HoverHandler {
                                        id: rowHover
                                    }

                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: 1
                                        color: theme.mid
                                        opacity: 0.35
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 8
                                        anchors.rightMargin: 8
                                        spacing: 8

                                        Item {
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            Layout.fillHeight: true

                                            Text {
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: actionRow.modelData.actionName
                                                color: actionRow.selected
                                                       ? theme.highlightedText : theme.text
                                                font.pixelSize: theme.fontSize
                                                elide: Text.ElideRight
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                                onDoubleClicked: {
                                                    hotkeysRoot.selectAction(groupDelegate.index,
                                                                             actionRow.index);
                                                    page.configureHotkey(groupDelegate.index,
                                                                         actionRow.index);
                                                }
                                                onClicked: function(mouse) {
                                                    hotkeysRoot.selectAction(groupDelegate.index,
                                                                             actionRow.index);
                                                    if (mouse.button === Qt.RightButton) {
                                                        const point = mapToGlobal(mouse.x, mouse.y);
                                                        page.showContextMenu(
                                                            groupDelegate.index, actionRow.index, 0,
                                                            Math.round(point.x), Math.round(point.y));
                                                    }
                                                }
                                            }
                                        }

                                        Item {
                                            Layout.preferredWidth: hotkeysRoot.hotkeyColumnWidth
                                            Layout.maximumWidth: hotkeysRoot.hotkeyColumnWidth
                                            Layout.fillHeight: true

                                            Text {
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: actionRow.modelData.hotkey
                                                color: actionRow.selected
                                                       ? theme.highlightedText : theme.text
                                                font.pixelSize: theme.fontSize
                                                elide: Text.ElideRight
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                                onDoubleClicked: {
                                                    hotkeysRoot.selectAction(groupDelegate.index,
                                                                             actionRow.index);
                                                    page.configureHotkey(groupDelegate.index,
                                                                         actionRow.index);
                                                }
                                                onClicked: function(mouse) {
                                                    hotkeysRoot.selectAction(groupDelegate.index,
                                                                             actionRow.index);
                                                    if (mouse.button === Qt.RightButton) {
                                                        const point = mapToGlobal(mouse.x, mouse.y);
                                                        page.showContextMenu(
                                                            groupDelegate.index, actionRow.index, 1,
                                                            Math.round(point.x), Math.round(point.y));
                                                    }
                                                }
                                            }
                                        }

                                        Item {
                                            Layout.preferredWidth: hotkeysRoot.controllerColumnWidth
                                            Layout.maximumWidth: hotkeysRoot.controllerColumnWidth
                                            Layout.fillHeight: true

                                            Text {
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: actionRow.modelData.controllerHotkey
                                                color: actionRow.selected
                                                       ? theme.highlightedText : theme.text
                                                font.pixelSize: theme.fontSize
                                                elide: Text.ElideRight
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                                onDoubleClicked: {
                                                    hotkeysRoot.selectAction(groupDelegate.index,
                                                                             actionRow.index);
                                                    page.configureController(
                                                        groupDelegate.index, actionRow.index);
                                                }
                                                onClicked: function(mouse) {
                                                    hotkeysRoot.selectAction(groupDelegate.index,
                                                                             actionRow.index);
                                                    if (mouse.button === Qt.RightButton) {
                                                        const point = mapToGlobal(mouse.x, mouse.y);
                                                        page.showContextMenu(
                                                            groupDelegate.index, actionRow.index, 2,
                                                            Math.round(point.x), Math.round(point.y));
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
