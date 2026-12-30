// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 420
    implicitHeight: 300
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: dialog.accept()
    Keys.onEnterPressed: dialog.accept()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Text {
            Layout.fillWidth: true
            text: qsTr("Warning: The settings in this page affect the inner workings of Eglantine's emulated touchscreen. Changing them may result in undesirable behavior, such as the touchscreen partially or not working. You should only use this page if you know what you are doing.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Touch Parameters")

            Repeater {
                model: [
                    { label: qsTr("Touch Diameter X"), field: "diameterX" },
                    { label: qsTr("Touch Diameter Y"), field: "diameterY" },
                    { label: qsTr("Rotational Angle"), field: "rotationAngle" }
                ]

                delegate: RowLayout {
                    id: parameterRow

                    required property var modelData

                    width: parent ? parent.width : 0
                    spacing: 8

                    Text {
                        Layout.fillWidth: true
                        text: parameterRow.modelData.label
                        color: theme.text
                        font.pixelSize: theme.fontSize
                    }

                    SettingsSpinBox {
                        objectName: parameterRow.modelData.field + "SpinBox"
                        Layout.preferredWidth: 120
                        from: 0
                        to: 99
                        value: touchscreen[parameterRow.modelData.field]
                        onValueModified: function(value) {
                            touchscreen[parameterRow.modelData.field] = value;
                        }
                    }
                }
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
                onClicked: touchscreen.restoreDefaults()
            }

            DialogActions {
                targetDialog: dialog
            }
        }
    }
}
