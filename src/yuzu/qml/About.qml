// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: 752
    implicitHeight: 340
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: dialog.accept()
    Keys.onEnterPressed: dialog.accept()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 16

            Image {
                objectName: "aboutLogo"
                Layout.preferredWidth: 200
                Layout.preferredHeight: 200
                Layout.alignment: Qt.AlignTop
                source: "qrc:/icons/default/256x256/eden.png"
                sourceSize.width: 256
                sourceSize.height: 256
                fillMode: Image.PreserveAspectFit
                smooth: true
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 8

                Text {
                    text: qsTr("Eglantine")
                    color: theme.text
                    font.pixelSize: theme.fontSize * 2.6
                }

                Text {
                    objectName: "aboutBuild"
                    Layout.fillWidth: true
                    text: about.buildName + "\n" + about.buildDetails
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    wrapMode: Text.WordWrap
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Eglantine is an experimental open-source emulator for the Nintendo Switch 2, based on the Eden emulator.\n\nThis software should not be used to play games you have not legally obtained.")
                    color: theme.text
                    font.pixelSize: theme.fontSize * 1.2
                    wrapMode: Text.WordWrap
                }

                Item {
                    Layout.fillHeight: true
                }

                Flow {
                    objectName: "aboutLinks"
                    Layout.fillWidth: true
                    spacing: 6

                    Repeater {
                        model: [
                            { text: qsTr("Website"), url: "https://eglantine-emu.org/" },
                            { text: qsTr("Source Code"), url: "https://git.eglantine-emu.org" },
                            { text: qsTr("Contributors"), url: "https://github.com/Eglantine-Community/Eglantine/graphs/contributors" },
                            { text: qsTr("Discord"), url: "https://discord.gg/eglantine" },
                            { text: qsTr("License"), url: "https://github.com/Eglantine-Community/Eglantine/blob/nx2/LICENSE.txt" }
                        ]

                        delegate: Text {
                            id: link

                            required property var modelData
                            required property int index

                            text: (index > 0 ? "|  " : "") + modelData.text
                            color: theme.link
                            font.pixelSize: theme.fontSize
                            font.underline: linkHover.hovered
                            Accessible.role: Accessible.Link
                            Accessible.name: modelData.text

                            HoverHandler {
                                id: linkHover
                                cursorShape: Qt.PointingHandCursor
                            }

                            TapHandler {
                                onTapped: Qt.openUrlExternally(link.modelData.url)
                            }
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("\"Nintendo Switch\" is a trademark of Nintendo. Eglantine is not affiliated with Nintendo in any way.")
                    color: theme.disabledText
                    font.pixelSize: Math.max(9, theme.fontSize - 3)
                    wrapMode: Text.WordWrap
                }
            }
        }

        DialogActions {
            targetDialog: dialog
            showCancel: false
            acceptFocus: true
        }
    }
}
