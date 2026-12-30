// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    readonly property bool busy: progress.maximum <= progress.minimum

    implicitWidth: 400
    implicitHeight: layout.implicitHeight + 24
    color: theme.window
    focus: true

    Keys.onEscapePressed: progress.cancel()

    ColumnLayout {
        id: layout
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Text {
            objectName: "progressLabel"
            Layout.fillWidth: true
            text: progress.label
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        C.ProgressBar {
            id: bar
            objectName: "progressBar"
            Layout.fillWidth: true
            from: progress.minimum
            to: root.busy ? 1 : progress.maximum
            value: progress.value
            indeterminate: root.busy

            background: Rectangle {
                implicitHeight: 8
                radius: theme.smallRadius
                color: theme.base
                border.width: 1
                border.color: theme.border
            }

            contentItem: Item {
                implicitHeight: 8

                Rectangle {
                    visible: !root.busy
                    width: bar.visualPosition * parent.width
                    height: parent.height
                    radius: theme.smallRadius
                    color: theme.highlight
                }

                Rectangle {
                    id: runner
                    visible: root.busy
                    width: parent.width / 4
                    height: parent.height
                    radius: theme.smallRadius
                    color: theme.highlight

                    NumberAnimation on x {
                        running: root.busy && root.visible
                        loops: Animation.Infinite
                        from: 0
                        to: bar.width - runner.width
                        duration: 900
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: progress.cancelText.length > 0

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "progressCancelButton"
                text: progress.cancelText
                onClicked: progress.cancel()
            }
        }
    }
}
