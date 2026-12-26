// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    spacing: 12

    SettingsCard {
        title: qsTr("Storage Directories")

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
        title: qsTr("Gamecard")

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
        title: qsTr("Patch Manager")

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

    SettingsCard {
        title: qsTr("Caching")

        RowLayout {
            width: parent.width
            spacing: 8

            SettingsCheckBox {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: qsTr("Cache Game List Metadata")
                checked: page.cacheGameList
                onToggled: page.cacheGameList = checked
            }

            SettingsButton {
                text: qsTr("Reset Metadata Cache")
                onClicked: page.resetMetadataCache()
            }
        }
    }

    Item {
        width: 1
        height: 12
    }
}
