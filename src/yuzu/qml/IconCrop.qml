// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    readonly property real fitScale: Math.min(360 / Math.max(1, dialog.imageWidth),
                                              360 / Math.max(1, dialog.imageHeight))

    implicitWidth: Math.max(400, area.width + 24)
    implicitHeight: column.implicitHeight + 24
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: dialog.accept()
    Keys.onEnterPressed: dialog.accept()

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        Text {
            Layout.fillWidth: true
            text: qsTr("Click or drag to move the square. Zoom to keep a smaller part.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Item {
            id: area
            objectName: "cropArea"
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: width
            Layout.preferredHeight: height
            width: Math.round(dialog.imageWidth * root.fitScale)
            height: Math.round(dialog.imageHeight * root.fitScale)

            readonly property rect shown: Qt.rect(dialog.selection.x * root.fitScale,
                                                  dialog.selection.y * root.fitScale,
                                                  dialog.selection.width * root.fitScale,
                                                  dialog.selection.height * root.fitScale)

            Image {
                anchors.fill: parent
                source: "image://crop/source"
                sourceSize.width: area.width
                sourceSize.height: area.height
                smooth: true
            }

            Rectangle {
                x: 0
                y: 0
                width: area.width
                height: area.shown.y
                color: Qt.rgba(0, 0, 0, 140 / 255)
            }

            Rectangle {
                x: 0
                y: area.shown.y + area.shown.height
                width: area.width
                height: area.height - y
                color: Qt.rgba(0, 0, 0, 140 / 255)
            }

            Rectangle {
                x: 0
                y: area.shown.y
                width: area.shown.x
                height: area.shown.height
                color: Qt.rgba(0, 0, 0, 140 / 255)
            }

            Rectangle {
                x: area.shown.x + area.shown.width
                y: area.shown.y
                width: area.width - x
                height: area.shown.height
                color: Qt.rgba(0, 0, 0, 140 / 255)
            }

            Rectangle {
                x: area.shown.x
                y: area.shown.y
                width: area.shown.width
                height: area.shown.height
                color: "transparent"
                border.width: 2
                border.color: "white"
            }

            MouseArea {
                property point last
                property point pressedAt

                anchors.fill: parent
                cursorShape: Qt.SizeAllCursor
                onPressed: function(mouse) {
                    last = Qt.point(mouse.x, mouse.y);
                    pressedAt = last;
                }
                onPositionChanged: function(mouse) {
                    if (!(mouse.buttons & Qt.LeftButton)) {
                        return;
                    }
                    dialog.moveBy((mouse.x - last.x) / root.fitScale,
                                  (mouse.y - last.y) / root.fitScale);
                    last = Qt.point(mouse.x, mouse.y);
                }
                onReleased: function(mouse) {
                    if (mouse.x === pressedAt.x && mouse.y === pressedAt.y) {
                        dialog.centerAt(mouse.x / root.fitScale, mouse.y / root.fitScale);
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                text: qsTr("Zoom:")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsSlider {
                id: zoom
                objectName: "zoomSlider"
                Layout.fillWidth: true
                from: 100
                to: 400
                stepSize: 1
                value: 100
                onMoved: dialog.setZoom(Math.round(value))
            }
        }

        DialogActions {
            targetDialog: dialog
        }
    }
}
