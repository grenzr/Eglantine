// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 760
    implicitHeight: Math.max(420, content.implicitHeight + 24)
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: dialog.accept()
    Keys.onEnterPressed: dialog.accept()

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 12
        spacing: 12

        Text {
            objectName: "descriptionLabel"
            Layout.fillWidth: true
            text: amiibo.description
            color: theme.text
            font.pixelSize: theme.fontSize + 4
            font.bold: true
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 15

            Image {
                objectName: "amiiboImage"
                visible: amiibo.imageVisible
                Layout.preferredWidth: 250
                Layout.preferredHeight: 350
                Layout.alignment: Qt.AlignTop
                source: amiibo.imageSource
                fillMode: Image.PreserveAspectFit
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: 10

                SettingsCard {
                    objectName: "amiiboInfoGroup"
                    Layout.fillWidth: true
                    visible: amiibo.infoVisible
                    title: qsTranslate("QtAmiiboSettingsDialog", "Amiibo Info")

                    GridLayout {
                        width: parent.width
                        columns: 2
                        columnSpacing: 10
                        rowSpacing: 6

                        FormLabel { text: qsTranslate("QtAmiiboSettingsDialog", "Series") }
                        SettingsTextField {
                            Layout.fillWidth: true
                            readOnly: true
                            text: amiibo.series
                        }
                        FormLabel { text: qsTranslate("QtAmiiboSettingsDialog", "Type") }
                        SettingsTextField {
                            Layout.fillWidth: true
                            readOnly: true
                            text: amiibo.amiiboType
                        }
                        FormLabel { text: qsTranslate("QtAmiiboSettingsDialog", "Name") }
                        SettingsTextField {
                            Layout.fillWidth: true
                            readOnly: true
                            text: amiibo.amiiboName
                        }
                    }
                }

                SettingsCard {
                    objectName: "amiiboDataGroup"
                    Layout.fillWidth: true
                    title: qsTranslate("QtAmiiboSettingsDialog", "Amiibo Data")

                    GridLayout {
                        width: parent.width
                        columns: 2
                        columnSpacing: 10
                        rowSpacing: 6

                        FormLabel { text: qsTranslate("QtAmiiboSettingsDialog", "Custom Name") }
                        SettingsTextField {
                            objectName: "customNameField"
                            Layout.fillWidth: true
                            readOnly: amiibo.namesReadOnly
                            maximumLength: 10
                            text: amiibo.customName
                            focus: !amiibo.namesReadOnly
                            onTextEdited: amiibo.customName = text
                        }
                        FormLabel { text: qsTranslate("QtAmiiboSettingsDialog", "Owner") }
                        SettingsTextField {
                            objectName: "ownerField"
                            Layout.fillWidth: true
                            readOnly: amiibo.namesReadOnly
                            maximumLength: 10
                            text: amiibo.owner
                            onTextEdited: amiibo.owner = text
                        }
                        FormLabel { text: qsTranslate("QtAmiiboSettingsDialog", "Creation Date") }
                        SettingsTextField {
                            objectName: "creationDateField"
                            Layout.fillWidth: true
                            readOnly: true
                            enabled: amiibo.creationDateEnabled
                            text: amiibo.creationDate
                        }
                        FormLabel {
                            text: qsTranslate("QtAmiiboSettingsDialog", "Modification Date")
                        }
                        SettingsTextField {
                            objectName: "modificationDateField"
                            Layout.fillWidth: true
                            readOnly: true
                            enabled: amiibo.modificationDateEnabled
                            text: amiibo.modificationDate
                        }
                    }
                }

                SettingsCard {
                    objectName: "gameDataGroup"
                    Layout.fillWidth: true
                    title: qsTranslate("QtAmiiboSettingsDialog", "Game Data")

                    RowLayout {
                        width: parent.width
                        spacing: 10

                        FormLabel {
                            objectName: "gameIdLabel"
                            text: amiibo.gameIdLabel
                        }
                        SettingsTextField {
                            objectName: "gameIdField"
                            Layout.fillWidth: true
                            visible: amiibo.gameIdVisible
                            readOnly: true
                            text: amiibo.gameId
                        }
                    }
                }

                SettingsCard {
                    objectName: "mountAmiiboGroup"
                    Layout.fillWidth: true
                    title: qsTranslate("QtAmiiboSettingsDialog", "Mount Amiibo")

                    RowLayout {
                        width: parent.width
                        spacing: 10

                        FormLabel { text: qsTranslate("QtAmiiboSettingsDialog", "File Path") }
                        SettingsTextField {
                            objectName: "filePathField"
                            Layout.fillWidth: true
                            text: amiibo.filePath
                            onTextEdited: amiibo.filePath = text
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
