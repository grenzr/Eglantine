// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: 655
    implicitHeight: 551
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                objectName: "versionLabel"
                Layout.fillWidth: true
                text: dialog.versionText
                color: theme.text
                font.pixelSize: theme.fontSize
                wrapMode: Text.WordWrap
            }

            Text {
                objectName: "releaseLink"
                Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                text: "<a href=\"" + dialog.releaseUrl + "\">" + qsTr("View on GitHub") + "</a>"
                textFormat: Text.RichText
                linkColor: theme.link
                color: theme.text
                font.pixelSize: theme.fontSize
                onLinkActivated: function(link) {
                    Qt.openUrlExternally(link);
                }

                HoverHandler {
                    cursorShape: Qt.PointingHandCursor
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.controlRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            C.ScrollView {
                id: notesScroll
                anchors.fill: parent
                anchors.margins: 8
                clip: true
                contentWidth: availableWidth

                TextEdit {
                    objectName: "releaseNotes"
                    width: notesScroll.availableWidth
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.MarkdownText
                    wrapMode: TextEdit.Wrap
                    text: dialog.notes
                    color: theme.text
                    selectionColor: theme.highlight
                    selectedTextColor: theme.highlightedText
                    font.pixelSize: theme.fontSize
                    onLinkActivated: function(link) {
                        Qt.openUrlExternally(link);
                    }
                }
            }
        }

        SettingsCard {
            objectName: "assetChoices"
            Layout.fillWidth: true
            visible: dialog.assetNames.length > 0
            title: qsTr("Available Versions")

            Repeater {
                model: dialog.assetNames

                delegate: SettingsRadioButton {
                    required property string modelData
                    required property int index
                    width: parent ? parent.width : 0
                    text: modelData
                    checked: dialog.assetIndex === index
                    onToggled: if (checked) dialog.assetIndex = index
                }
            }
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("Would you like to download this update?")
            color: theme.text
            font.pixelSize: theme.fontSize
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 8

            SettingsButton {
                objectName: "acceptButton"
                text: dialog.acceptText
                focus: true
                Keys.onReturnPressed: dialog.accept()
                Keys.onEnterPressed: dialog.accept()
                onClicked: dialog.accept()
            }

            SettingsButton {
                objectName: "remindButton"
                text: qsTr("Remind Me Later")
                onClicked: dialog.reject()
            }

            SettingsButton {
                objectName: "skipButton"
                text: qsTr("Skip This Version")
                onClicked: dialog.skipVersion()
            }
        }
    }
}
