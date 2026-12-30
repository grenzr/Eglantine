// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: Math.max(560, table.implicitWidth + 64)
    implicitHeight: column.implicitHeight + 36
    color: theme.window

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        anchors.topMargin: 20
        anchors.bottomMargin: 16
        spacing: 12

        Text {
            Layout.fillWidth: true
            text: qsTr("Recommended settings for %1").arg(dialog.gameName)
            color: theme.text
            font.pixelSize: Math.round(theme.fontSize * 1.35)
            font.bold: true
            wrapMode: Text.WordWrap
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("These settings are known to work well with %1. Untick any setting you want to keep as it is.").arg(dialog.gameName)
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Math.min(table.implicitHeight + 16, 420)
            Layout.minimumHeight: Math.min(table.implicitHeight + 16, 160)
            radius: theme.controlRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            C.ScrollView {
                id: scroll
                objectName: "recommendedScroll"
                anchors.fill: parent
                anchors.margins: 1
                clip: true
                contentWidth: availableWidth
                C.ScrollBar.horizontal.policy: C.ScrollBar.AlwaysOff

                Item {
                    width: scroll.availableWidth
                    implicitHeight: table.implicitHeight + 16

                    RecommendedSettingsTable {
                        id: table
                        objectName: "recommendedTable"
                        x: 12
                        y: 8
                        width: parent.width - 24
                        model: recommended
                        tooltipHost: root
                    }
                }
            }
        }

        Text {
            objectName: "allSetNote"
            Layout.fillWidth: true
            visible: !recommended.hasChanges
            text: qsTr("All recommended settings are already in use.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Options")

            SettingsCheckBox {
                objectName: "saveForGameCheck"
                width: parent.width
                text: qsTr("Save the selected settings to this game's configuration")
                enabled: dialog.canSave
                checked: dialog.saveForGame
                toolTip: dialog.canSave ? qsTr("Otherwise they are only used for this launch.")
                                        : qsTr("This game has no per-game configuration to save to.")
                tooltipHost: root
                onToggled: dialog.saveForGame = checked
            }

            SettingsCheckBox {
                objectName: "skipPromptCheck"
                width: parent.width
                text: qsTr("Don't ask again for this game")
                checked: dialog.skipPrompt
                toolTip: qsTr("Future launches use your saved settings without asking.")
                tooltipHost: root
                onToggled: dialog.skipPrompt = checked
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                id: keepButton
                objectName: "keepButton"
                text: qsTr("Keep Current Settings")
                focus: true
                Keys.onReturnPressed: dialog.keep()
                Keys.onEnterPressed: dialog.keep()
                onClicked: dialog.keep()
            }

            SettingsButton {
                objectName: "applyButton"
                text: qsTr("Apply Selected")
                enabled: recommended.anySelected
                Keys.onReturnPressed: dialog.apply()
                Keys.onEnterPressed: dialog.apply()
                onClicked: dialog.apply()
            }
        }
    }
}
