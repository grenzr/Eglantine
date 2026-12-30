// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: 500
    implicitHeight: 300
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 9
        spacing: 8

        Text {
            text: qsTr("Ban List")
            color: theme.text
            font.pixelSize: theme.fontSize
            font.bold: true
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "refreshButton"
                enabled: !moderation.refreshing
                text: moderation.refreshing ? qsTr("Refreshing") : qsTr("Refresh")
                onClicked: moderation.refresh()
            }

            SettingsButton {
                objectName: "unbanButton"
                enabled: moderation.selectedRow >= 0
                text: qsTr("Unban")
                onClicked: moderation.unban()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: theme.base
            border.width: 1
            border.color: banList.activeFocus ? theme.highlight : theme.border
            radius: theme.smallRadius
            clip: true

            Rectangle {
                id: columnHeader
                width: parent.width
                height: 26
                color: theme.button
                radius: theme.smallRadius

                Text {
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Subject")
                    color: theme.buttonText
                    font.pixelSize: theme.fontSize
                }

                Text {
                    x: parent.width * 0.6
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Type")
                    color: theme.buttonText
                    font.pixelSize: theme.fontSize
                }
            }

            ListView {
                id: banList
                objectName: "banList"
                anchors.top: columnHeader.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 1
                clip: true
                activeFocusOnTab: true
                model: moderation.bans
                currentIndex: moderation.selectedRow
                boundsBehavior: Flickable.StopAtBounds
                C.ScrollBar.vertical: C.ScrollBar {}

                Keys.onUpPressed: moderation.selectedRow = Math.max(0, moderation.selectedRow - 1)
                Keys.onDownPressed: moderation.selectedRow = Math.min(count - 1,
                                                                      moderation.selectedRow + 1)

                delegate: Rectangle {
                    id: banRow

                    required property var modelData
                    required property int index

                    readonly property bool selected: index === moderation.selectedRow

                    width: banList.width
                    height: 26
                    color: selected ? theme.highlight
                                    : (index % 2 === 1 ? theme.alternateBase : "transparent")

                    Text {
                        x: 8
                        width: banList.width * 0.6 - 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: banRow.modelData.subject
                        color: banRow.selected ? theme.highlightedText : theme.text
                        font.pixelSize: theme.fontSize
                        elide: Text.ElideRight
                    }

                    Text {
                        x: banList.width * 0.6
                        width: banList.width * 0.4 - 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: banRow.modelData.type
                        color: banRow.selected ? theme.highlightedText : theme.text
                        font.pixelSize: theme.fontSize
                        elide: Text.ElideRight
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            moderation.selectedRow = banRow.index;
                            banList.forceActiveFocus();
                        }
                    }
                }
            }
        }

        DialogActions {
            targetDialog: dialog
            showCancel: false
        }
    }
}
