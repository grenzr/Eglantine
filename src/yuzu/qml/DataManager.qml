// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 480
    implicitHeight: 320
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: theme.spacing

        SettingsTabBar {
            id: tabs
            objectName: "dataTabs"
            Layout.fillWidth: true
            titles: dialog.pages.map(page => page.title)
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.controlRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            StackLayout {
                anchors.fill: parent
                anchors.margins: 10
                currentIndex: tabs.currentIndex

                Repeater {
                    model: dialog.pages

                    delegate: ColumnLayout {
                        id: page

                        required property var modelData
                        required property int index

                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: theme.spacing

                            Text {
                                Layout.fillWidth: true
                                Layout.horizontalStretchFactor: 3
                                text: page.modelData.tooltip
                                color: theme.text
                                font.pixelSize: theme.fontSize
                                wrapMode: Text.WordWrap
                                horizontalAlignment: Text.AlignHCenter
                            }

                            Text {
                                objectName: "sizeLabel" + page.index
                                Layout.fillWidth: true
                                Layout.horizontalStretchFactor: 2
                                text: dialog.sizes[page.index] || ""
                                color: theme.text
                                font.pixelSize: theme.fontSize
                                font.bold: true
                                wrapMode: Text.WordWrap
                                horizontalAlignment: Text.AlignHCenter
                            }
                        }

                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: theme.spacing

                            IconButton {
                                objectName: "openButton" + page.index
                                iconName: "folder"
                                iconSize: 28
                                tooltipHost: root
                                toolTip: qsTr("Open with your system file manager")
                                onClicked: dialog.open(page.index)
                            }

                            IconButton {
                                objectName: "clearButton" + page.index
                                iconName: "user-trash"
                                iconSize: 28
                                tooltipHost: root
                                toolTip: qsTr("Delete all data in this directory. THIS IS 100% IRREVERSABLE!")
                                onClicked: dialog.clear(page.index)
                            }

                            IconButton {
                                objectName: "uploadButton" + page.index
                                iconName: "upload"
                                iconSize: 28
                                tooltipHost: root
                                toolTip: qsTr("Export all data in this directory. This may take a while!")
                                onClicked: dialog.upload(page.index)
                            }

                            IconButton {
                                objectName: "downloadButton" + page.index
                                iconName: "download"
                                iconSize: 28
                                tooltipHost: root
                                toolTip: qsTr("Import data for this directory. This may take a while, and will delete ALL EXISTING DATA!")
                                onClicked: dialog.download(page.index)
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 10
            spacing: theme.spacing

            DialogLabel {
                text: qsTr("Deleting ANY data is IRREVERSABLE!")
            }

            SettingsButton {
                objectName: "okButton"
                text: qsTr("OK")
                onClicked: dialog.accept()
            }
        }
    }
}
