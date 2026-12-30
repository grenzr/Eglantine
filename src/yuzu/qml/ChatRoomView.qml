// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Item {
    id: root

    required property var chat

    function avatarUrl(source) {
        if (source.length > 0) {
            return source;
        }
        return theme.iconUrl("no_avatar", theme.text);
    }

    RowLayout {
        anchors.fill: parent
        spacing: 6

        Rectangle {
            Layout.preferredWidth: 240
            Layout.fillHeight: true
            color: theme.base
            border.width: 1
            border.color: theme.border
            radius: theme.smallRadius
            clip: true

            Rectangle {
                id: membersHeader
                width: parent.width
                height: 26
                color: theme.button
                radius: theme.smallRadius

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Members")
                    color: theme.buttonText
                    font.pixelSize: theme.fontSize
                }
            }

            ListView {
                id: memberList
                objectName: "memberList"
                anchors.top: membersHeader.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 1
                clip: true
                model: root.chat.members
                boundsBehavior: Flickable.StopAtBounds
                C.ScrollBar.vertical: C.ScrollBar {}

                delegate: Rectangle {
                    id: memberRow

                    required property var modelData
                    required property int index

                    width: memberList.width
                    height: 56
                    color: memberMouse.containsMouse ? theme.alternateBase : "transparent"

                    Image {
                        id: avatar
                        x: 4
                        anchors.verticalCenter: parent.verticalCenter
                        width: 48
                        height: 48
                        sourceSize.width: 48
                        sourceSize.height: 48
                        source: root.avatarUrl(memberRow.modelData.avatar)
                    }

                    Column {
                        anchors.left: avatar.right
                        anchors.leftMargin: 6
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Text {
                            width: parent.width
                            text: memberRow.modelData.name
                            color: theme.text
                            font.pixelSize: theme.fontSize
                            elide: Text.ElideRight
                        }

                        Text {
                            width: parent.width
                            leftPadding: 12
                            text: memberRow.modelData.game
                            color: theme.text
                            opacity: 0.8
                            font.pixelSize: theme.fontSize
                            elide: Text.ElideRight
                        }
                    }

                    MouseArea {
                        id: memberMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.RightButton
                        onClicked: function(mouse) {
                            const point = memberRow.mapToItem(null, mouse.x, mouse.y);
                            root.chat.openMemberMenu(memberRow.index, point.x, point.y);
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 6

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: theme.base
                border.width: 1
                border.color: theme.border
                radius: theme.smallRadius
                clip: true

                Flickable {
                    id: historyFlick
                    anchors.fill: parent
                    anchors.margins: 1
                    clip: true
                    contentWidth: width
                    contentHeight: history.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    C.ScrollBar.vertical: C.ScrollBar {}

                    property bool followTail: true

                    onContentYChanged: followTail = atYEnd || contentHeight <= height
                    onContentHeightChanged: {
                        if (followTail) {
                            contentY = Math.max(0, contentHeight - height);
                        }
                    }

                    TextEdit {
                        id: history
                        objectName: "chatHistory"
                        width: historyFlick.width
                        padding: 6
                        readOnly: true
                        selectByMouse: true
                        persistentSelection: true
                        textFormat: TextEdit.RichText
                        wrapMode: TextEdit.Wrap
                        color: theme.text
                        selectionColor: theme.highlight
                        selectedTextColor: theme.highlightedText
                        font.pointSize: 10
                        text: root.chat.chatHtml
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                SettingsTextField {
                    id: messageField
                    objectName: "chatMessage"
                    Layout.fillWidth: true
                    enabled: root.chat.enabled
                    placeholderText: qsTr("Send Chat Message")
                    maximumLength: root.chat.maxMessageSize
                    text: root.chat.message
                    onTextEdited: root.chat.message = text
                    onAccepted: root.chat.sendChat()
                }

                SettingsButton {
                    objectName: "sendMessage"
                    enabled: root.chat.enabled
                    text: qsTr("Send Message")
                    onClicked: root.chat.sendChat()
                }
            }
        }
    }
}
