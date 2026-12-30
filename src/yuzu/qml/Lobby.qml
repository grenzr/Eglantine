// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    property var columnWidths: [260, 220, 90, 160]
    property int selectedRow: -1
    property var expandedRows: ({})

    implicitWidth: 903
    implicitHeight: 487
    color: theme.window

    Keys.onEscapePressed: dialog.reject()

    function columnX(column) {
        let x = 0;
        for (let i = 0; i < column; ++i) {
            x += columnWidths[i];
        }
        return x;
    }

    function setColumnWidth(column, width) {
        const widths = columnWidths.slice();
        widths[column] = Math.max(40, width);
        columnWidths = widths;
    }

    function toggleExpanded(row) {
        const expanded = Object.assign({}, expandedRows);
        expanded[row] = !expanded[row];
        expandedRows = expanded;
    }

    Connections {
        target: lobby
        function onFocusNickname() {
            nicknameField.forceActiveFocus();
            nicknameField.selectAll();
        }
    }

    Connections {
        target: lobby.rooms
        function onModelReset() {
            root.selectedRow = -1;
            root.expandedRows = ({});
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 9
        spacing: 3

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Text {
                text: qsTr("Nickname")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                id: nicknameField
                objectName: "nickname"
                Layout.preferredWidth: 150
                placeholderText: qsTr("Nickname")
                validator: lobby.nicknameValidator
                text: lobby.nickname
                onTextEdited: lobby.nickname = text
            }

            Item {
                Layout.fillWidth: true
            }

            Text {
                text: qsTr("Filters")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                id: searchField
                objectName: "search"
                Layout.preferredWidth: 180
                placeholderText: qsTr("Search")
                rightPadding: clearSearch.visible ? 26 : 8
                text: lobby.search
                onTextEdited: lobby.search = text

                Text {
                    id: clearSearch
                    objectName: "clearSearch"
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    visible: searchField.text.length > 0
                    text: "\u2715"
                    color: theme.placeholderText
                    font.pixelSize: theme.fontSize

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.ArrowCursor
                        onClicked: {
                            lobby.search = "";
                            searchField.forceActiveFocus();
                        }
                    }
                }
            }

            FittedCheckBox {
                objectName: "gamesOwned"
                text: qsTr("Games I Own")
                checked: lobby.gamesOwned
                onToggled: lobby.gamesOwned = checked
            }

            FittedCheckBox {
                objectName: "hideEmpty"
                text: qsTr("Hide Empty Rooms")
                checked: lobby.hideEmpty
                onToggled: lobby.hideEmpty = checked
            }

            FittedCheckBox {
                objectName: "hideFull"
                text: qsTr("Hide Full Rooms")
                checked: lobby.hideFull
                onToggled: lobby.hideFull = checked
            }

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "refreshButton"
                enabled: !lobby.refreshing
                text: lobby.refreshing ? qsTr("Refreshing")
                                       : (lobby.refreshedOnce ? qsTr("Refresh List")
                                                              : qsTr("Refresh Lobby"))
                onClicked: lobby.RefreshLobby()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 3
            color: theme.base
            border.width: 1
            border.color: roomList.activeFocus ? theme.highlight : theme.border
            radius: theme.smallRadius
            clip: true

            Flickable {
                id: horizontal
                anchors.fill: parent
                anchors.margins: 1
                contentWidth: Math.max(width, root.columnX(4) + 8)
                contentHeight: height
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentWidth > width
                C.ScrollBar.horizontal: C.ScrollBar {}

                Rectangle {
                    id: columnHeader
                    width: horizontal.contentWidth
                    height: 26
                    color: theme.button

                    Repeater {
                        model: [qsTr("Preferred Game"), qsTr("Room Name"), qsTr("Players"),
                                qsTr("Host")]

                        delegate: Item {
                            id: headerCell

                            required property string modelData
                            required property int index

                            x: root.columnX(index)
                            width: index === 3 ? Math.max(root.columnWidths[3],
                                                          columnHeader.width - root.columnX(3))
                                               : root.columnWidths[index]
                            height: columnHeader.height

                            Text {
                                anchors.left: parent.left
                                anchors.right: sortMark.left
                                anchors.leftMargin: 6
                                anchors.verticalCenter: parent.verticalCenter
                                text: headerCell.modelData
                                color: theme.buttonText
                                font.pixelSize: theme.fontSize
                                elide: Text.ElideRight
                            }

                            Text {
                                id: sortMark
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                visible: lobby.rooms.sortColumn === headerCell.index
                                text: lobby.rooms.sortAscending ? "\u25B4" : "\u25BE"
                                color: theme.buttonText
                                font.pixelSize: 11
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: lobby.rooms.sortBy(headerCell.index)
                            }

                            Rectangle {
                                anchors.right: parent.right
                                width: 1
                                height: parent.height
                                color: theme.mid
                            }

                            MouseArea {
                                visible: headerCell.index < 3
                                anchors.right: parent.right
                                anchors.rightMargin: -3
                                width: 6
                                height: parent.height
                                cursorShape: Qt.SplitHCursor
                                property real startX: 0
                                property real startWidth: 0
                                onPressed: function(mouse) {
                                    startX = mapToItem(columnHeader, mouse.x, 0).x;
                                    startWidth = root.columnWidths[headerCell.index];
                                }
                                onPositionChanged: function(mouse) {
                                    if (pressed) {
                                        const current = mapToItem(columnHeader, mouse.x, 0).x;
                                        root.setColumnWidth(headerCell.index,
                                                            startWidth + current - startX);
                                    }
                                }
                            }
                        }
                    }
                }

                ListView {
                    id: roomList
                    objectName: "roomList"
                    y: columnHeader.height
                    width: horizontal.contentWidth
                    height: horizontal.height - columnHeader.height
                    clip: true
                    focus: true
                    activeFocusOnTab: true
                    model: lobby.rooms
                    currentIndex: root.selectedRow
                    boundsBehavior: Flickable.StopAtBounds
                    C.ScrollBar.vertical: C.ScrollBar {}

                    Keys.onUpPressed: root.selectedRow = Math.max(0, root.selectedRow - 1)
                    Keys.onDownPressed: root.selectedRow = Math.min(count - 1, root.selectedRow + 1)
                    Keys.onReturnPressed: lobby.joinRoom(root.selectedRow)
                    Keys.onEnterPressed: lobby.joinRoom(root.selectedRow)
                    Keys.onRightPressed: {
                        if (root.selectedRow >= 0 && !root.expandedRows[root.selectedRow]) {
                            root.toggleExpanded(root.selectedRow);
                        }
                    }
                    Keys.onLeftPressed: {
                        if (root.selectedRow >= 0 && root.expandedRows[root.selectedRow]) {
                            root.toggleExpanded(root.selectedRow);
                        }
                    }

                    delegate: Rectangle {
                        id: roomRow

                        required property int index
                        required property string gameName
                        required property string gameIcon
                        required property string roomName
                        required property bool hasPassword
                        required property string playersText
                        required property color playersColor
                        required property string host
                        required property string description
                        required property string memberDetails
                        required property bool hasDetails

                        readonly property bool selected: index === root.selectedRow
                        readonly property bool expanded: hasDetails && !!root.expandedRows[index]

                        width: roomList.width
                        height: 38 + (expanded ? details.implicitHeight + 6 : 0)
                        color: selected ? theme.highlight
                                        : (index % 2 === 1 ? theme.alternateBase : theme.base)

                        readonly property color foreground: selected ? theme.highlightedText
                                                                     : theme.text

                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton
                            onClicked: {
                                root.selectedRow = roomRow.index;
                                roomList.forceActiveFocus();
                            }
                            onDoubleClicked: lobby.joinRoom(roomRow.index)
                        }

                        Item {
                            id: cells
                            width: parent.width
                            height: 38

                            Text {
                                id: expander
                                x: 4
                                width: 14
                                anchors.verticalCenter: parent.verticalCenter
                                visible: roomRow.hasDetails
                                text: roomRow.expanded ? "\u25BE" : "\u25B8"
                                color: roomRow.foreground
                                font.pixelSize: 11

                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    onClicked: {
                                        root.selectedRow = roomRow.index;
                                        root.toggleExpanded(roomRow.index);
                                    }
                                }
                            }

                            Image {
                                id: gameIconImage
                                x: 20
                                anchors.verticalCenter: parent.verticalCenter
                                width: 32
                                height: 32
                                source: roomRow.gameIcon
                                sourceSize.width: 32
                                sourceSize.height: 32
                                fillMode: Image.PreserveAspectFit
                            }

                            Text {
                                x: 58
                                width: root.columnWidths[0] - 62
                                anchors.verticalCenter: parent.verticalCenter
                                text: roomRow.gameName
                                color: roomRow.foreground
                                font.pixelSize: theme.fontSize
                                elide: Text.ElideRight
                            }

                            Image {
                                id: lockIcon
                                x: root.columnX(1) + 6
                                anchors.verticalCenter: parent.verticalCenter
                                visible: roomRow.hasPassword
                                width: 16
                                height: 16
                                source: roomRow.hasPassword ? theme.iconUrl("lock", theme.text) : ""
                                sourceSize.width: 16
                                sourceSize.height: 16
                            }

                            Text {
                                x: root.columnX(1) + (roomRow.hasPassword ? 26 : 6)
                                width: root.columnWidths[1] - (roomRow.hasPassword ? 30 : 10)
                                anchors.verticalCenter: parent.verticalCenter
                                text: roomRow.roomName
                                color: roomRow.foreground
                                font.pixelSize: theme.fontSize
                                elide: Text.ElideRight
                            }

                            Text {
                                x: root.columnX(2) + 6
                                width: root.columnWidths[2] - 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: roomRow.playersText
                                color: roomRow.selected ? roomRow.foreground : roomRow.playersColor
                                font.pixelSize: theme.fontSize
                                elide: Text.ElideRight
                            }

                            Text {
                                x: root.columnX(3) + 6
                                width: Math.max(root.columnWidths[3], roomRow.width - root.columnX(3)) - 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: roomRow.host
                                color: roomRow.foreground
                                font.pixelSize: theme.fontSize
                                elide: Text.ElideRight
                            }
                        }

                        Column {
                            id: details
                            visible: roomRow.expanded
                            x: 20
                            y: cells.height
                            width: roomRow.width - 28
                            spacing: 4

                            Text {
                                width: parent.width
                                visible: roomRow.description.length > 0
                                text: roomRow.description
                                color: roomRow.foreground
                                font.pixelSize: theme.fontSize
                                wrapMode: Text.WordWrap
                                textFormat: Text.PlainText
                            }

                            Text {
                                width: parent.width
                                visible: roomRow.memberDetails.length > 0
                                text: roomRow.memberDetails
                                color: roomRow.foreground
                                font.pixelSize: theme.fontSize
                                wrapMode: Text.WordWrap
                                textFormat: Text.PlainText
                            }
                        }
                    }
                }
            }
        }
    }
}
