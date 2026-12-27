// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Layouts

Rectangle {
    id: root

    color: theme.window

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        Text {
            Layout.fillWidth: true
            text: qsTr("Reports you chose to send from this PC. Delete removes the report from the report server using its private key. Forget removes only the local entry.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.Wrap
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: theme.base
            radius: 8
            border.width: 1
            border.color: theme.mid
            clip: true

            C.ScrollView {
                id: scroll

                anchors.fill: parent
                contentWidth: availableWidth
                clip: true
                C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff

                Column {
                    id: listColumn
                    width: scroll.availableWidth
                    spacing: 2

                    Repeater {
                        model: sentReports.reports

                        delegate: C.Button {
                            id: row
                            required property var modelData

                            width: listColumn.width
                            implicitHeight: 36
                            padding: 0
                            hoverEnabled: true
                            background: Rectangle {
                                radius: 6
                                color: sentReports.selectedId === row.modelData.id
                                       ? theme.highlight
                                       : (row.hovered ? theme.midlight : "transparent")
                            }
                            contentItem: RowLayout {
                                spacing: 10

                                Text {
                                    Layout.preferredWidth: 120
                                    text: row.modelData.id
                                    color: sentReports.selectedId === row.modelData.id
                                           ? theme.highlightedText : theme.text
                                    font.family: "monospace"
                                    font.pixelSize: theme.fontSize
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.preferredWidth: 92
                                    text: row.modelData.day
                                    color: sentReports.selectedId === row.modelData.id
                                           ? theme.highlightedText : theme.text
                                    font.pixelSize: theme.fontSize
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.preferredWidth: 150
                                    text: row.modelData.kind
                                    color: sentReports.selectedId === row.modelData.id
                                           ? theme.highlightedText : theme.text
                                    font.pixelSize: theme.fontSize
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: row.modelData.game
                                    color: sentReports.selectedId === row.modelData.id
                                           ? theme.highlightedText : theme.text
                                    font.pixelSize: theme.fontSize
                                    elide: Text.ElideRight
                                }
                            }
                            onClicked: sentReports.select(row.modelData.id)
                        }
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: sentReports.count === 0
                text: qsTr("No reports have been sent from this PC.")
                color: theme.disabledText
                font.pixelSize: theme.fontSize
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: sentReports.hasStatus

            C.BusyIndicator {
                Layout.preferredWidth: 18
                Layout.preferredHeight: 18
                running: sentReports.busy
                visible: sentReports.busy
            }

            Text {
                objectName: "sentReportsStatus"
                Layout.fillWidth: true
                text: sentReports.status
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.Wrap
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            SettingsButton {
                objectName: "sentReportsDeleteButton"
                text: qsTr("Delete from server")
                enabled: sentReports.hasSelection && !sentReports.busy
                onClicked: sentReports.deleteSelected()
            }

            SettingsButton {
                objectName: "sentReportsForgetButton"
                text: qsTr("Forget locally")
                enabled: sentReports.hasSelection && !sentReports.busy
                onClicked: sentReports.forgetSelected()
            }

            SettingsButton {
                objectName: "sentReportsFolderButton"
                text: qsTr("Open folder")
                enabled: !sentReports.busy
                onClicked: sentReports.openFolder()
            }

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "sentReportsCloseButton"
                text: qsTr("Close")
                enabled: !sentReports.busy
                onClicked: sentReports.finish()
            }
        }
    }
}
