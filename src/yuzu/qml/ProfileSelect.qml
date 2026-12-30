// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    property int sortOrder: 0
    property int selectedProfile: profiles.currentIndex
    property bool resorting: false
    readonly property var sortedUsers: {
        const list = profiles.users.slice();
        if (sortOrder !== 0) {
            list.sort(function(a, b) {
                return sortOrder * a.text.localeCompare(b.text);
            });
        }
        return list;
    }

    implicitWidth: 550
    implicitHeight: 400
    color: theme.window

    onSortOrderChanged: {
        resorting = true;
        userList.model = sortedUsers;
        userList.currentIndex = rowOfProfile(selectedProfile);
        resorting = false;
    }

    function rowOfProfile(index) {
        for (let row = 0; row < sortedUsers.length; ++row) {
            if (sortedUsers[row].index === index) {
                return row;
            }
        }
        return -1;
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Text {
            objectName: "instructionLabel"
            Layout.fillWidth: true
            text: profiles.instruction
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: theme.base
            border.width: 1
            border.color: userList.activeFocus ? theme.highlight : theme.border
            radius: theme.compactRadius
            clip: true

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 1
                spacing: 0

                Rectangle {
                    objectName: "usersHeader"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
                    color: headerMouse.containsMouse ? theme.alternateBase : "transparent"
                    radius: 5

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Users")
                        color: theme.text
                        font.pixelSize: theme.fontSize
                        font.bold: true
                    }

                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        visible: root.sortOrder !== 0
                        text: root.sortOrder > 0 ? "\u25B4" : "\u25BE"
                        color: theme.text
                        font.pixelSize: theme.fontSize
                    }

                    MouseArea {
                        id: headerMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: root.sortOrder = root.sortOrder > 0 ? -1 : 1
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: theme.mid
                }

                ListView {
                    id: userList
                    objectName: "userList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    focus: true
                    Component.onCompleted: {
                        model = root.sortedUsers;
                        currentIndex = root.rowOfProfile(root.selectedProfile);
                    }
                    highlightMoveDuration: 0
                    boundsBehavior: Flickable.StopAtBounds
                    keyNavigationEnabled: true
                    C.ScrollBar.vertical: C.ScrollBar {}

                    onCurrentIndexChanged: {
                        if (!root.resorting && currentIndex >= 0
                                && currentIndex < root.sortedUsers.length) {
                            profiles.currentIndex = root.sortedUsers[currentIndex].index;
                        }
                    }

                    Keys.onReturnPressed: dialog.accept()
                    Keys.onEnterPressed: dialog.accept()
                    Keys.onEscapePressed: dialog.reject()

                    delegate: Rectangle {
                        id: userRow

                        required property var modelData
                        required property int index

                        width: userList.width
                        height: 72
                        color: ListView.isCurrentItem
                                   ? theme.highlight
                                   : (index % 2 === 1 ? theme.alternateBase : theme.base)

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 4
                            anchors.rightMargin: 8
                            spacing: 8

                            Image {
                                Layout.preferredWidth: 64
                                Layout.preferredHeight: 64
                                source: "image://profileavatar/" + userRow.modelData.uuid
                                sourceSize.width: 64
                                sourceSize.height: 64
                                cache: false
                            }

                            Text {
                                Layout.fillWidth: true
                                text: userRow.modelData.text
                                color: userRow.ListView.isCurrentItem ? theme.highlightedText
                                                                      : theme.text
                                font.pixelSize: theme.fontSize
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                userList.forceActiveFocus();
                                userList.currentIndex = userRow.index;
                            }
                            onDoubleClicked: {
                                userList.currentIndex = userRow.index;
                                dialog.accept();
                            }
                        }
                    }
                }
            }
        }

        DialogActions {
            targetDialog: dialog
        }
    }
}
