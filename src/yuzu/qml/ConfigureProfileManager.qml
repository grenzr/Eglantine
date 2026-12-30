// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    spacing: 12

    SettingsCard {
        title: qsTr("Profile Manager")

        RowLayout {
            width: parent.width
            spacing: 12

            Text {
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Current User")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            Image {
                Layout.preferredWidth: 64
                Layout.preferredHeight: 64
                source: page.currentAvatar
                fillMode: Image.PreserveAspectFit
            }

            Text {
                Layout.alignment: Qt.AlignVCenter
                Layout.fillWidth: true
                text: page.currentUsername
                color: theme.text
                font.pixelSize: theme.fontSize
                elide: Text.ElideRight
            }
        }

        Text {
            text: qsTr("Users")
            color: theme.text
            font.pixelSize: theme.fontSize
            font.bold: true
        }

        Rectangle {
            width: parent.width
            height: profileColumn.implicitHeight + 12
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            Column {
                id: profileColumn
                x: 4
                y: 6
                width: parent.width - 8
                spacing: 2

                Repeater {
                    model: page.profiles

                    delegate: Rectangle {
                        id: profileItem
                        required property var modelData
                        required property int index

                        readonly property bool selected: modelData.index === page.currentProfileIndex

                        width: profileColumn.width
                        height: 76
                        radius: theme.smallRadius
                        color: selected ? theme.highlight
                                        : (profileMouse.containsMouse ? theme.alternateBase
                                                                      : "transparent")

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 10

                            Image {
                                Layout.preferredWidth: 64
                                Layout.preferredHeight: 64
                                source: profileItem.modelData.avatar
                                fillMode: Image.PreserveAspectFit
                            }

                            Column {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignVCenter
                                spacing: 2

                                Text {
                                    width: parent.width
                                    text: profileItem.modelData.username
                                    color: profileItem.selected ? theme.highlightedText
                                                                : theme.text
                                    font.pixelSize: theme.fontSize
                                    elide: Text.ElideRight
                                }

                                Text {
                                    width: parent.width
                                    text: profileItem.modelData.uuid
                                    color: profileItem.selected ? theme.highlightedText
                                                                : theme.disabledText
                                    font.pixelSize: Math.max(10, theme.fontSize - 2)
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        MouseArea {
                            id: profileMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: function(mouse) {
                                if (mouse.button === Qt.RightButton) {
                                    const point = mapToGlobal(mouse.x, mouse.y);
                                    page.showProfileMenu(profileItem.modelData.index,
                                                         Math.round(point.x),
                                                         Math.round(point.y));
                                } else {
                                    page.selectProfile(profileItem.modelData.index);
                                }
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                text: qsTr("Add")
                enabled: page.addEnabled
                onClicked: page.addUser()
            }
        }
    }

    Text {
        width: parent.width
        text: qsTr("Profile management is available only when game is not running.")
        color: theme.text
        font.pixelSize: theme.fontSize
        wrapMode: Text.WordWrap
    }

    Item {
        width: 1
        height: 12
    }
}
