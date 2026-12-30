// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: 480
    implicitHeight: 520
    color: theme.window

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        anchors.topMargin: 20
        anchors.bottomMargin: 16
        spacing: 10

        Text {
            Layout.fillWidth: true
            text: qsTr("Add a branch or pull request")
            color: theme.text
            font.pixelSize: Math.round(theme.fontSize * 1.2)
            font.bold: true
        }

        SettingsTextField {
            objectName: "searchField"
            Layout.fillWidth: true
            placeholderText: qsTr("Search branches, or type a pull request number")
            text: dialog.searchText
            focus: true
            onTextEdited: dialog.searchText = text
            Keys.onReturnPressed: dialog.confirm()
            Keys.onEnterPressed: dialog.confirm()
            Keys.onEscapePressed: dialog.reject()
            Keys.onDownPressed: dialog.matchIndex = Math.min(matchList.count - 1, dialog.matchIndex + 1)
            Keys.onUpPressed: dialog.matchIndex = Math.max(0, dialog.matchIndex - 1)
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.controlRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            ListView {
                id: matchList
                objectName: "matchList"
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                model: dialog.matches
                currentIndex: dialog.matchIndex
                highlightMoveDuration: 0
                boundsBehavior: Flickable.StopAtBounds
                C.ScrollBar.vertical: C.ScrollBar {}

                delegate: Rectangle {
                    id: matchRow

                    required property string modelData
                    required property int index

                    width: matchList.width
                    height: 28
                    radius: 5
                    color: index === dialog.matchIndex ? theme.highlight
                           : (matchMouse.containsMouse ? theme.alternateBase : "transparent")

                    Text {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        verticalAlignment: Text.AlignVCenter
                        text: matchRow.modelData
                        elide: Text.ElideMiddle
                        color: matchRow.index === dialog.matchIndex ? theme.highlightedText
                                                                    : theme.text
                        font.pixelSize: theme.fontSize
                    }

                    MouseArea {
                        id: matchMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: dialog.matchIndex = matchRow.index
                        onDoubleClicked: {
                            dialog.matchIndex = matchRow.index;
                            dialog.confirm();
                        }
                    }
                }
            }
        }

        Text {
            objectName: "statusLabel"
            Layout.fillWidth: true
            text: dialog.statusText
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "addButton"
                text: qsTr("Add")
                enabled: dialog.matchIndex >= 0
                onClicked: dialog.confirm()
            }

            SettingsButton {
                objectName: "cancelButton"
                text: qsTr("Cancel")
                onClicked: dialog.reject()
            }
        }
    }
}
