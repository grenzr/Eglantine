// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 520
    implicitHeight: Math.max(200, column.implicitHeight + 24)
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 16

            Item {
                Layout.preferredWidth: 96
                Layout.preferredHeight: 96
                Layout.alignment: Qt.AlignTop

                Image {
                    objectName: "gameIcon"
                    anchors.fill: parent
                    visible: dialog.hasIcon
                    source: dialog.hasIcon ? "image://shaderwarm/icon" : ""
                    sourceSize.width: 96
                    sourceSize.height: 96
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: 6

                Text {
                    objectName: "gameName"
                    Layout.fillWidth: true
                    text: dialog.gameName
                    color: theme.text
                    font.pixelSize: Math.round(theme.fontSize * 1.3)
                    font.bold: true
                    wrapMode: Text.WordWrap
                }

                Text {
                    objectName: "stageLabel"
                    Layout.fillWidth: true
                    text: dialog.stageText
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                }

                SettingsProgressBar {
                    objectName: "progressBar"
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    value: dialog.progress
                }

                Text {
                    objectName: "timeLabel"
                    Layout.fillWidth: true
                    text: dialog.timeText
                    color: theme.placeholderText
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                }
            }
        }

        Text {
            objectName: "resultLabel"
            Layout.fillWidth: true
            visible: dialog.resultVisible
            text: dialog.resultText
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Item {
            Layout.fillHeight: true
        }

        RowLayout {
            Layout.fillWidth: true

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "actionButton"
                text: dialog.buttonText
                enabled: dialog.buttonEnabled
                onClicked: dialog.reject()
            }
        }
    }
}
