// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import Eglantine.Items

Rectangle {
    id: root

    implicitWidth: 400
    implicitHeight: 520
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Text {
            Layout.fillWidth: true
            text: qsTr("Select where the image of the emulated camera comes from. It may be a virtual camera or a real camera.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Camera Image Source:")

            RowLayout {
                width: parent.width
                spacing: 8

                Text {
                    text: qsTr("Input device:")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }

                SettingsComboBox {
                    objectName: "irSensorComboBox"
                    Layout.fillWidth: true
                    options: camera.devices.map(name => ({ text: name }))
                    currentIndex: camera.deviceIndex
                    onActivated: function(index) {
                        camera.deviceIndex = index;
                    }
                }
            }
        }

        SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Preview")
            spacing: 8

            ImageItem {
                id: previewBox
                objectName: "previewBox"
                anchors.horizontalCenter: parent.horizontalCenter
                width: 320
                height: 240
                image: camera.frame

                HoverHandler {
                    id: previewHover
                }

                SettingsToolTip {
                    host: root
                    anchorItem: previewBox
                    active: previewHover.hovered
                    text: qsTr("Resolution: 320*240")
                }
            }

            SettingsButton {
                objectName: "previewButton"
                width: parent.width
                text: qsTr("Click to preview")
                onClicked: camera.previewCamera()
            }
        }

        Item {
            Layout.fillHeight: true
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            SettingsButton {
                objectName: "restoreDefaultsButton"
                text: qsTr("Restore Defaults")
                onClicked: camera.restoreDefaults()
            }

            DialogActions {
                targetDialog: dialog
            }
        }
    }
}
