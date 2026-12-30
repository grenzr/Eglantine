// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    id: root

    spacing: 12

    SettingsCard {
        title: qsTr("Game Details")
        spacing: 10

        RowLayout {
            width: parent.width
            spacing: 16

            Rectangle {
                Layout.preferredWidth: 96
                Layout.preferredHeight: 96
                radius: theme.panelRadius
                color: theme.base
                border.width: 1
                border.color: theme.border
                clip: true

                Image {
                    objectName: "detailsGameIcon"
                    anchors.fill: parent
                    anchors.margins: 1
                    source: game.iconSource
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    cache: false
                    visible: game.iconSource.length > 0
                }
            }

            Column {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                spacing: 4

                Text {
                    width: parent.width
                    text: game.gameName
                    color: theme.text
                    font.pixelSize: theme.fontSize + 4
                    font.bold: true
                    wrapMode: Text.WordWrap
                }

                Text {
                    width: parent.width
                    visible: game.developer.length > 0
                    text: game.developer
                    color: theme.placeholderText
                    font.pixelSize: theme.fontSize
                    elide: Text.ElideRight
                }

                Text {
                    width: parent.width
                    text: qsTr("%1 \u00B7 v%2 \u00B7 %3")
                              .arg(game.format)
                              .arg(game.version)
                              .arg(game.size)
                    color: theme.placeholderText
                    font.pixelSize: Math.max(11, theme.fontSize - 1)
                    elide: Text.ElideRight
                }
            }
        }

        Rectangle {
            width: parent.width
            height: 1
            color: theme.mid
            opacity: 0.45
        }

        Column {
            id: fields
            width: parent.width
            spacing: 8

            Repeater {
                model: [
                    { label: qsTr("Name"), value: game.gameName, name: "display_name" },
                    { label: qsTr("Title ID"), value: game.titleId, name: "display_title_id" },
                    { label: qsTr("Filename"), value: game.fileName, name: "display_filename" },
                    { label: qsTr("Format"), value: game.format, name: "display_format" },
                    { label: qsTr("Version"), value: game.version, name: "display_version" },
                    { label: qsTr("Size"), value: game.size, name: "display_size" },
                    { label: qsTr("Developer"), value: game.developer, name: "display_developer" }
                ]

                delegate: RowLayout {
                    id: entry

                    required property var modelData

                    width: fields.width
                    spacing: 12

                    Text {
                        Layout.preferredWidth: 100
                        Layout.maximumWidth: 100
                        Layout.alignment: Qt.AlignVCenter
                        text: entry.modelData.label
                        color: theme.text
                        font.pixelSize: theme.fontSize
                    }

                    SettingsTextField {
                        objectName: entry.modelData.name
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        readOnly: true
                        text: entry.modelData.value
                        cursorPosition: 0
                    }
                }
            }
        }
    }

    Item {
        width: 1
        height: 12
    }
}
