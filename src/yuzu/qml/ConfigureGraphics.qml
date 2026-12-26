// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

SettingsPage {
    id: graphicsRoot

    spacing: 12

    SettingsCard {
        title: qsTr("API Settings")

        Repeater {
            model: page.apiRows
            delegate: SettingRow {
                required property var modelData
                width: parent ? parent.width : 0
                row: modelData
            }
        }
    }

    SettingsCard {
        visible: page.pathRows.length > 0
        title: qsTr("Graphics Path")

        Repeater {
            model: page.pathRows
            delegate: SettingRow {
                required property var modelData
                width: parent ? parent.width : 0
                row: modelData
            }
        }
    }

    SettingsCard {
        title: qsTr("Graphics Settings")

        Repeater {
            model: page.graphicsRows

            delegate: Column {
                id: graphicsRowDelegate

                required property var modelData

                width: parent ? parent.width : 0
                spacing: 4

                SettingRow {
                    width: graphicsRowDelegate.width
                    row: graphicsRowDelegate.modelData
                }

                SettingsButton {
                    visible: graphicsRowDelegate.modelData === page.postShaderRow
                             && page.postShaderRow !== null
                             && page.postShaderRow.checked
                    text: qsTr("Configure Effects...")
                    onClicked: page.configurePostProcessing()
                }

                Item {
                    readonly property bool shown:
                        graphicsRowDelegate.modelData === page.dlssRow
                        && page.dlssRow !== null
                        && page.dlssRow.checked
                        && page.dlssPanel !== null

                    visible: shown
                    width: graphicsRowDelegate.width
                    height: shown ? dlssPanelColumn.implicitHeight + 8 : 0

                    Column {
                        id: dlssPanelColumn

                        x: 24
                        y: 0
                        width: parent.width - 24
                        spacing: 8

                        RowLayout {
                            width: parent.width
                            spacing: 8

                            Text {
                                Layout.alignment: Qt.AlignTop
                                text: page.dlssPanel ? page.dlssPanel.iconText : ""
                                textFormat: Text.RichText
                                color: theme.text
                                font.pixelSize: theme.fontSize
                            }

                            Text {
                                id: dlssStatusText

                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                text: page.dlssPanel ? page.dlssPanel.status : ""
                                textFormat: Text.RichText
                                color: theme.text
                                font.pixelSize: theme.fontSize
                                wrapMode: Text.WordWrap

                                HoverHandler {
                                    id: dlssStatusHover
                                }

                                SettingsToolTip {
                                    host: graphicsRoot
                                    anchorItem: dlssStatusText
                                    active: dlssStatusHover.hovered
                                    text: page.dlssPanel ? page.dlssPanel.folderToolTip : ""
                                }
                            }
                        }

                        RowLayout {
                            width: parent.width
                            spacing: 8

                            SettingsButton {
                                visible: page.dlssPanel ? page.dlssPanel.downloadVisible : false
                                text: page.dlssPanel ? page.dlssPanel.downloadText : ""
                                onClicked: {
                                    if (page.dlssPanel) {
                                        page.dlssPanel.download();
                                    }
                                }
                            }

                            SettingsButton {
                                text: qsTr("Open Folder")
                                onClicked: {
                                    if (page.dlssPanel) {
                                        page.dlssPanel.openFolder();
                                    }
                                }
                            }

                            Item {
                                Layout.fillWidth: true
                            }

                            Text {
                                Layout.alignment: Qt.AlignVCenter
                                text: qsTr("<a href=\"https://github.com/NVIDIA-RTX/Streamline/releases\">Where do these files come from?</a>")
                                textFormat: Text.RichText
                                color: theme.text
                                linkColor: theme.highlight
                                font.pixelSize: theme.fontSize
                                onLinkActivated: function(link) {
                                    Qt.openUrlExternally(link);
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    SettingsCard {
        title: qsTr("Display")

        Repeater {
            model: page.displayRows
            delegate: SettingRow {
                required property var modelData
                width: parent ? parent.width : 0
                row: modelData
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignVCenter
                text: qsTr("Background Color:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            C.Button {
                id: bgButton

                Layout.preferredWidth: 40
                Layout.preferredHeight: 30
                text: ""
                hoverEnabled: true

                onClicked: page.chooseBackgroundColor()

                background: Rectangle {
                    radius: 8
                    color: page.backgroundColor
                    border.width: bgButton.visualFocus ? 2 : 1
                    border.color: bgButton.hovered || bgButton.visualFocus
                                  ? theme.highlight : theme.mid
                    opacity: bgButton.enabled ? 1 : 0.5
                }
            }

            C.Button {
                id: bgRestoreButton

                visible: page.backgroundColorCustom
                Layout.preferredWidth: 26
                Layout.preferredHeight: 26
                Layout.alignment: Qt.AlignVCenter
                padding: 0
                hoverEnabled: true
                text: "\u21BA"

                onClicked: page.restoreBackgroundColor()

                background: Rectangle {
                    radius: 6
                    color: bgRestoreButton.down ? theme.mid
                         : (bgRestoreButton.hovered ? theme.midlight : theme.button)
                    border.width: 1
                    border.color: bgRestoreButton.hovered || bgRestoreButton.visualFocus
                                  ? theme.highlight : theme.mid
                }

                contentItem: Text {
                    text: bgRestoreButton.text
                    color: theme.buttonText
                    font.pixelSize: 15
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    Item {
        width: 1
        height: 12
    }
}
