// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    readonly property int cell: 76

    implicitWidth: cell * 6 + 48
    implicitHeight: cell * 4.5 + 80
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: selectButton.clicked()
    Keys.onEnterPressed: selectButton.clicked()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            GridView {
                id: grid
                objectName: "avatarGrid"
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                cellWidth: root.cell
                cellHeight: root.cell
                model: avatars.count
                currentIndex: avatars.currentIndex
                keyNavigationEnabled: true
                focus: true
                boundsBehavior: Flickable.StopAtBounds
                C.ScrollBar.vertical: C.ScrollBar {}

                onCurrentIndexChanged: avatars.currentIndex = currentIndex

                delegate: Rectangle {
                    id: avatarCell

                    required property int index

                    width: root.cell
                    height: root.cell
                    radius: theme.compactRadius
                    color: GridView.isCurrentItem ? theme.highlight
                                                  : (cellMouse.containsMouse ? theme.alternateBase
                                                                             : "transparent")

                    Image {
                        anchors.centerIn: parent
                        width: 64
                        height: 64
                        cache: false
                        source: "image://avatars/" + avatarCell.index + "?r=" + avatars.revision
                    }

                    MouseArea {
                        id: cellMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            grid.currentIndex = avatarCell.index;
                            grid.forceActiveFocus();
                        }
                        onDoubleClicked: {
                            grid.currentIndex = avatarCell.index;
                            dialog.accept();
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            C.Button {
                id: colorButton
                objectName: "backgroundColorButton"
                implicitWidth: 60
                implicitHeight: 30
                hoverEnabled: true
                onClicked: avatars.chooseBackgroundColor()
                background: Rectangle {
                    radius: theme.controlRadius
                    color: avatars.backgroundColor
                    border.width: 1
                    border.color: colorButton.hovered || colorButton.visualFocus ? theme.highlight
                                                                                 : theme.border
                }
                contentItem: Item {}
            }

            Text {
                text: qsTr("Background Color")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                id: selectButton
                objectName: "selectButton"
                text: qsTr("Select")
                highlighted: true
                enabled: avatars.currentIndex >= 0
                onClicked: {
                    if (enabled) {
                        dialog.accept();
                    }
                }
            }

            SettingsButton {
                objectName: "cancelButton"
                text: qsTr("Cancel")
                onClicked: dialog.reject()
            }
        }
    }
}
