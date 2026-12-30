// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 520
    implicitHeight: 460
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        SettingsCard {
            Layout.fillWidth: true
            title: qsTr("TAS")
            spacing: 8

            Repeater {
                model: [
                    qsTr("<html><head/><body><p>Reads controller input from scripts in the same format as TAS-nx scripts.<br/>For a more detailed explanation, please consult the user handbook.</p></body></html>"),
                    qsTr("To check which hotkeys control the playback/recording, please refer to the Hotkey settings (Configure -> General -> Hotkeys)."),
                    qsTr("WARNING: This is an experimental feature.<br/>It will not play back scripts frame perfectly with the current, imperfect syncing method.")
                ]

                delegate: Text {
                    required property string modelData

                    width: parent ? parent.width : 0
                    text: modelData
                    textFormat: modelData.indexOf("<") >= 0 ? Text.StyledText : Text.PlainText
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                }
            }
        }

        SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Settings")
            spacing: 6

            SettingsCheckBox {
                objectName: "tasEnableCheckBox"
                width: parent.width
                text: qsTr("Enable TAS features")
                checked: tas.tasEnabled
                onToggled: tas.tasEnabled = checked
            }

            SettingsCheckBox {
                objectName: "tasLoopScriptCheckBox"
                width: parent.width
                text: qsTr("Loop script")
                checked: tas.loopScript
                onToggled: tas.loopScript = checked
            }

            SettingsCheckBox {
                objectName: "tasPauseOnLoadCheckBox"
                width: parent.width
                enabled: false
                text: qsTr("Pause execution during loads")
                checked: tas.pauseOnLoad
                onToggled: tas.pauseOnLoad = checked
            }

            SettingsCheckBox {
                objectName: "tasShowRecordingDialogCheckBox"
                width: parent.width
                text: qsTr("Show recording dialog")
                checked: tas.showRecordingDialog
                onToggled: tas.showRecordingDialog = checked
            }
        }

        SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Script Directory")

            RowLayout {
                width: parent.width
                spacing: 8

                Text {
                    text: qsTr("Path")
                    color: theme.text
                    font.pixelSize: theme.fontSize
                }

                SettingsTextField {
                    objectName: "tasPathEdit"
                    Layout.fillWidth: true
                    text: tas.path
                    onTextEdited: tas.path = text
                }

                SettingsButton {
                    objectName: "tasPathButton"
                    implicitWidth: 40
                    text: qsTr("...")
                    onClicked: tas.browse()
                }
            }
        }

        Item {
            Layout.fillHeight: true
        }

        DialogActions {
            targetDialog: dialog
        }
    }
}
