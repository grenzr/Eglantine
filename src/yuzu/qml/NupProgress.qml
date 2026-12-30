// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 500
    implicitHeight: column.implicitHeight + 44
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.requestCancel()

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.leftMargin: 24
        anchors.rightMargin: 24
        anchors.topMargin: 24
        anchors.bottomMargin: 20
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 14

            Image {
                objectName: "progressIcon"
                Layout.preferredWidth: 56
                Layout.preferredHeight: 56
                visible: dialog.hasIcon
                source: dialog.hasIcon ? "image://nupprogress/icon" : ""
                sourceSize.width: 112
                sourceSize.height: 112
                smooth: true
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                spacing: 2

                Text {
                    objectName: "titleLabel"
                    Layout.fillWidth: true
                    text: dialog.titleText
                    color: theme.text
                    font.pixelSize: Math.round(theme.fontSize * 1.2)
                    font.bold: true
                    wrapMode: Text.WordWrap
                }

                Text {
                    objectName: "statusLabel"
                    Layout.fillWidth: true
                    text: dialog.statusText
                    color: theme.disabledText
                    font.pixelSize: theme.fontSize
                }
            }
        }

        SettingsProgressBar {
            objectName: "progressBar"
            Layout.fillWidth: true
            implicitHeight: 14
            showText: false
            indeterminate: dialog.indeterminate
            value: dialog.progress
        }

        Text {
            objectName: "detailsLabel"
            Layout.fillWidth: true
            Layout.minimumHeight: metrics.height * 2 + 4
            text: dialog.detailsText
            color: theme.text
            font.pixelSize: theme.fontSize
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter

            FontMetrics {
                id: metrics
                font.pixelSize: theme.fontSize
            }
        }

        RowLayout {
            Layout.fillWidth: true

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "cancelButton"
                text: qsTr("Cancel")
                enabled: dialog.cancelEnabled
                onClicked: dialog.requestCancel()
            }
        }
    }
}
