// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    spacing: 12

    SettingsCard {
        title: qsTr("Storage Directories")
        spacing: 8

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 110
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("NAND")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: page.nandPath
                onTextEdited: page.nandPath = text
            }

            SettingsButton {
                Layout.preferredWidth: 44
                Layout.maximumWidth: 44
                text: "..."
                onClicked: page.browseNand()
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 110
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("SD Card")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: page.sdmcPath
                onTextEdited: page.sdmcPath = text
            }

            SettingsButton {
                Layout.preferredWidth: 44
                Layout.maximumWidth: 44
                text: "..."
                onClicked: page.browseSdmc()
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 110
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Save Data")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: page.savePath
                onTextEdited: page.savePath = text
            }

            SettingsButton {
                Layout.preferredWidth: 44
                Layout.maximumWidth: 44
                text: "..."
                onClicked: page.browseSaveData()
            }
        }
    }

    SettingsCard {
        title: qsTr("External Content")
        subtitle: qsTr("Add directories to scan for DLCs and updates without installing to NAND.")
        spacing: 8

        Rectangle {
            width: parent.width
            height: 132
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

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
                    radius: theme.smallRadius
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

    SettingsCard {
        title: qsTr("Gamecard")
        spacing: 6

        SettingsCheckBox {
            width: parent.width
            text: qsTr("Inserted")
            checked: page.gamecardInserted
            onToggled: page.gamecardInserted = checked
        }

        SettingsCheckBox {
            width: parent.width
            enabled: page.gamecardInserted
            text: qsTr("Current Game")
            checked: page.gamecardCurrentGame
            onToggled: page.gamecardCurrentGame = checked
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 110
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Path")
                color: page.gamecardInserted && !page.gamecardCurrentGame
                       ? theme.text : theme.disabledText
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                enabled: page.gamecardInserted && !page.gamecardCurrentGame
                text: page.gamecardPath
                onTextEdited: page.gamecardPath = text
            }

            SettingsButton {
                Layout.preferredWidth: 44
                Layout.maximumWidth: 44
                enabled: page.gamecardInserted && !page.gamecardCurrentGame
                text: "..."
                onClicked: page.browseGamecard()
            }
        }
    }

    SettingsCard {
        title: qsTr("Mods & Dumps")
        spacing: 8

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 110
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Mod Load Root")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: page.loadPath
                onTextEdited: page.loadPath = text
            }

            SettingsButton {
                Layout.preferredWidth: 44
                Layout.maximumWidth: 44
                text: "..."
                onClicked: page.browseLoad()
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.preferredWidth: 110
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Dump Root")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: page.dumpPath
                onTextEdited: page.dumpPath = text
            }

            SettingsButton {
                Layout.preferredWidth: 44
                Layout.maximumWidth: 44
                text: "..."
                onClicked: page.browseDump()
            }
        }

        RowLayout {
            width: parent.width
            spacing: 24

            SettingsCheckBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: qsTr("Dump Decompressed NSOs")
                checked: page.dumpNso
                onToggled: page.dumpNso = checked
            }

            SettingsCheckBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: qsTr("Dump ExeFS")
                checked: page.dumpExefs
                onToggled: page.dumpExefs = checked
            }
        }
    }

    Item {
        width: 1
        height: 12
    }
}
