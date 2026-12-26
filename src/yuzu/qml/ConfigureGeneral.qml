// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    id: pageRoot

    spacing: 12

    SettingsCard {
        title: qsTr("General")

        Repeater {
            model: page.rows
            delegate: SettingRow {
                required property var modelData
                row: modelData
            }
        }
    }

    SettingsCard {
        title: qsTr("External Content")

        Text {
            width: parent.width
            text: qsTr("Add directories to scan for DLCs and Updates without installing to NAND")
            color: theme.disabledText
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Rectangle {
            width: parent.width
            height: 150
            radius: 6
            color: theme.base
            border.width: 1
            border.color: theme.mid

            ListView {
                id: externalList
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                spacing: 2
                currentIndex: -1
                model: page.externalDirectories

                delegate: Rectangle {
                    required property var modelData
                    required property int index

                    width: externalList.width
                    height: 26
                    radius: 4
                    color: ListView.isCurrentItem || externalMouse.containsMouse
                               ? (ListView.isCurrentItem ? theme.highlight : theme.alternateBase)
                               : "transparent"

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 8
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData
                        color: ListView.isCurrentItem ? theme.highlightedText : theme.text
                        font.pixelSize: theme.fontSize
                        elide: Text.ElideRight
                    }

                    MouseArea {
                        id: externalMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: externalList.currentIndex = index
                    }
                }
            }
        }

        Row {
            spacing: 8

            SettingsButton {
                text: qsTr("Add Directory")
                onClicked: page.addExternalContentDirectory()
            }

            SettingsButton {
                text: qsTr("Remove Selected")
                enabled: externalList.currentIndex >= 0
                onClicked: {
                    page.removeExternalContentDirectory(externalList.currentIndex);
                    externalList.currentIndex = -1;
                }
            }
        }
    }

    SettingsButton {
        visible: page.canReset
        text: qsTr("Reset All Settings")
        onClicked: page.resetDefaults()
    }

    Item {
        width: 1
        height: 12
    }
}
