// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Layouts

Rectangle {
    id: root

    color: theme.window

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10

        Text {
            Layout.fillWidth: true
            text: qsTr("Reports you chose to send from this PC. Select a report to read messages from the Eglantine team and reply. Delete removes the report from the report server using its private key; Forget removes only the local entry.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.Wrap
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 140
            color: theme.base
            radius: theme.controlRadius
            border.width: 1
            border.color: theme.mid
            clip: true

            C.ScrollView {
                id: scroll

                anchors.fill: parent
                contentWidth: availableWidth
                clip: true
                C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff

                Column {
                    id: listColumn
                    width: scroll.availableWidth
                    spacing: 2

                    Repeater {
                        model: sentReports.reports

                        delegate: C.Button {
                            id: row
                            required property var modelData

                            width: listColumn.width
                            implicitHeight: 36
                            padding: 0
                            hoverEnabled: true
                            background: Rectangle {
                                radius: theme.compactRadius
                                color: sentReports.selectedId === row.modelData.id
                                       ? theme.highlight
                                       : (row.hovered ? theme.midlight : "transparent")
                            }
                            contentItem: RowLayout {
                                spacing: 10

                                Text {
                                    Layout.preferredWidth: 120
                                    text: row.modelData.id
                                    color: sentReports.selectedId === row.modelData.id
                                           ? theme.highlightedText : theme.text
                                    font.family: "monospace"
                                    font.pixelSize: theme.fontSize
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.preferredWidth: 92
                                    text: row.modelData.day
                                    color: sentReports.selectedId === row.modelData.id
                                           ? theme.highlightedText : theme.text
                                    font.pixelSize: theme.fontSize
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.preferredWidth: 150
                                    text: row.modelData.kind
                                    color: sentReports.selectedId === row.modelData.id
                                           ? theme.highlightedText : theme.text
                                    font.pixelSize: theme.fontSize
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: row.modelData.game
                                    color: sentReports.selectedId === row.modelData.id
                                           ? theme.highlightedText : theme.text
                                    font.pixelSize: theme.fontSize
                                    elide: Text.ElideRight
                                }
                            }
                            onClicked: sentReports.select(row.modelData.id)
                        }
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: sentReports.count === 0
                text: qsTr("No reports have been sent from this PC.")
                color: theme.disabledText
                font.pixelSize: theme.fontSize
            }
        }

        Rectangle {
            objectName: "sentReportsMessagesPanel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: theme.base
            radius: theme.controlRadius
            border.width: 1
            border.color: theme.mid
            clip: true

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: qsTr("Messages")
                        color: theme.text
                        font.pixelSize: theme.fontSize
                        font.bold: true
                    }

                    Item {
                        Layout.fillWidth: true
                    }

                    C.BusyIndicator {
                        Layout.preferredWidth: 18
                        Layout.preferredHeight: 18
                        running: sentReports.messagesLoading || sentReports.sendingReply
                        visible: running
                    }

                    SettingsButton {
                        objectName: "sentReportsRefreshButton"
                        text: qsTr("Refresh")
                        enabled: sentReports.hasSelection && !sentReports.messagesLoading && !sentReports.sendingReply
                        onClicked: sentReports.refreshMessages()
                    }
                }

                Text {
                    objectName: "sentReportsMessagesStatus"
                    Layout.fillWidth: true
                    visible: sentReports.hasMessagesStatus
                    text: sentReports.messagesStatus
                    color: theme.disabledText
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.Wrap
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: theme.compactRadius
                    color: theme.window
                    border.width: 1
                    border.color: theme.mid
                    clip: true

                    C.ScrollView {
                        id: messagesScroll

                        anchors.fill: parent
                        contentWidth: availableWidth
                        clip: true
                        C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff

                        Column {
                            id: messagesColumn
                            width: messagesScroll.availableWidth
                            spacing: 8

                            Repeater {
                                model: sentReports.messages

                                delegate: Rectangle {
                                    id: messageRow
                                    required property var modelData

                                    width: messagesColumn.width
                                    implicitHeight: messageLayout.implicitHeight + 16
                                    radius: theme.controlRadius
                                    color: messageRow.modelData.author === "maintainer"
                                           ? theme.alternateBase : theme.base
                                    border.width: 1
                                    border.color: theme.mid

                                    ColumnLayout {
                                        id: messageLayout
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 8
                                        spacing: 4

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8

                                            Text {
                                                text: messageRow.modelData.authorLabel
                                                color: theme.text
                                                font.pixelSize: theme.fontSize
                                                font.bold: true
                                                textFormat: Text.PlainText
                                            }

                                            Item {
                                                Layout.fillWidth: true
                                            }

                                            Text {
                                                text: messageRow.modelData.time
                                                color: theme.disabledText
                                                font.pixelSize: Math.max(10, theme.fontSize - 1)
                                                textFormat: Text.PlainText
                                            }
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            text: messageRow.modelData.body
                                            color: theme.text
                                            font.pixelSize: theme.fontSize
                                            wrapMode: Text.Wrap
                                            textFormat: Text.PlainText
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 40
                        horizontalAlignment: Text.AlignHCenter
                        visible: !sentReports.hasSelection || (sentReports.messages.length === 0 && !sentReports.messagesLoading && !sentReports.hasMessagesStatus)
                        text: sentReports.hasSelection
                              ? qsTr("No messages yet. You can send a message below.")
                              : qsTr("Select a report to read messages from the Eglantine team and reply.")
                        color: theme.disabledText
                        font.pixelSize: theme.fontSize
                        wrapMode: Text.Wrap
                    }
                }

                C.TextArea {
                    id: replyArea
                    objectName: "sentReportsReply"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 68
                    visible: sentReports.hasSelection
                    enabled: !sentReports.sendingReply
                    readOnly: sentReports.sendingReply
                    placeholderText: qsTr("Write a message to the Eglantine team...")
                    text: sentReports.replyText
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    color: theme.text
                    placeholderTextColor: theme.placeholderText
                    selectionColor: theme.highlight
                    selectedTextColor: theme.highlightedText
                    font.pixelSize: theme.fontSize
                    background: Rectangle {
                        color: theme.window
                        radius: theme.compactRadius
                        border.width: 1
                        border.color: replyArea.activeFocus ? theme.highlight : theme.mid
                    }
                    onTextChanged: {
                        if (text !== sentReports.replyText) {
                            sentReports.replyText = text
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: sentReports.hasSelection
                    spacing: 8

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Messages are kept with the report on the report server. Do not include private details.")
                        color: theme.disabledText
                        font.pixelSize: Math.max(10, theme.fontSize - 1)
                        wrapMode: Text.Wrap
                    }

                    SettingsButton {
                        objectName: "sentReportsSendButton"
                        text: sentReports.sendingReply ? qsTr("Sending...") : qsTr("Send reply")
                        enabled: sentReports.hasSelection && !sentReports.sendingReply && sentReports.replyText.trim().length > 0
                        onClicked: sentReports.sendReply()
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: sentReports.hasStatus

            C.BusyIndicator {
                Layout.preferredWidth: 18
                Layout.preferredHeight: 18
                running: sentReports.busy
                visible: sentReports.busy
            }

            Text {
                objectName: "sentReportsStatus"
                Layout.fillWidth: true
                text: sentReports.status
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.Wrap
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            SettingsButton {
                objectName: "sentReportsDeleteButton"
                text: qsTr("Delete from server")
                enabled: sentReports.hasSelection && !sentReports.busy
                onClicked: sentReports.deleteSelected()
            }

            SettingsButton {
                objectName: "sentReportsForgetButton"
                text: qsTr("Forget locally")
                enabled: sentReports.hasSelection && !sentReports.busy
                onClicked: sentReports.forgetSelected()
            }

            SettingsButton {
                objectName: "sentReportsFolderButton"
                text: qsTr("Open folder")
                enabled: !sentReports.busy
                onClicked: sentReports.openFolder()
            }

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "sentReportsCloseButton"
                text: qsTr("Close")
                enabled: !sentReports.busy
                onClicked: sentReports.finish()
            }
        }
    }
}
