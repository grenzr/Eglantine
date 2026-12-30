// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: 720
    implicitHeight: 480
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 16

            Image {
                Layout.preferredWidth: 96
                Layout.preferredHeight: 96
                source: "qrc:/icons/default/256x256/eglantine.png"
                sourceSize.width: 256
                sourceSize.height: 256
                fillMode: Image.PreserveAspectFit
                smooth: true
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                Text {
                    text: qsTr("Eglantine Dependencies")
                    color: theme.text
                    font.pixelSize: theme.fontSize * 2.2
                }

                Text {
                    text: qsTr("The projects that make Eglantine possible")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: theme.base
            border.width: 1
            border.color: theme.border
            radius: theme.compactRadius

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 1
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: 8

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Dependency")
                        color: theme.text
                        font.pixelSize: theme.fontSize
                        font.bold: true
                    }

                    Text {
                        Layout.preferredWidth: 220
                        text: qsTr("Version")
                        color: theme.text
                        font.pixelSize: theme.fontSize
                        font.bold: true
                    }
                }

                ListView {
                    id: list
                    objectName: "dependencyList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: deps.dependencies
                    boundsBehavior: Flickable.StopAtBounds
                    C.ScrollBar.vertical: C.ScrollBar {}

                    delegate: Rectangle {
                        id: row

                        required property var modelData
                        required property int index

                        width: ListView.view.width
                        height: 28
                        color: index % 2 === 0 ? theme.base : theme.alternateBase

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8

                            Text {
                                Layout.fillWidth: true
                                text: row.modelData.name
                                color: theme.link
                                font.pixelSize: theme.fontSize
                                font.underline: linkHover.hovered
                                elide: Text.ElideRight
                                Accessible.role: Accessible.Link
                                Accessible.name: row.modelData.name

                                HoverHandler {
                                    id: linkHover
                                    cursorShape: Qt.PointingHandCursor
                                }

                                TapHandler {
                                    onTapped: Qt.openUrlExternally(row.modelData.url)
                                }
                            }

                            TextEdit {
                                Layout.preferredWidth: 220
                                text: row.modelData.version
                                readOnly: true
                                selectByMouse: true
                                color: theme.text
                                selectionColor: theme.highlight
                                selectedTextColor: theme.highlightedText
                                font.pixelSize: theme.fontSize
                                font.family: "monospace"
                                clip: true
                            }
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
