// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: 520
    implicitHeight: 420
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()
    Keys.onReturnPressed: dialog.accept()
    Keys.onEnterPressed: dialog.accept()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: theme.contentPadding
        spacing: theme.spacing

        DialogLabel {
            objectName: "iconChoicePrompt"
            text: dialog.prompt
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.controlRadius
            color: theme.base
            border.width: 1
            border.color: theme.border

            GridView {
                id: grid
                objectName: "iconChoiceGrid"
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                focus: true
                model: dialog.choices
                cellWidth: dialog.iconWidth + 16
                cellHeight: dialog.iconHeight + (dialog.iconWidth === dialog.iconHeight ? 36 : 16)
                currentIndex: dialog.currentIndex
                boundsBehavior: Flickable.StopAtBounds
                keyNavigationEnabled: true
                onCurrentIndexChanged: dialog.currentIndex = currentIndex
                C.ScrollBar.vertical: C.ScrollBar {}

                delegate: Rectangle {
                    id: cell
                    required property var modelData
                    required property int index

                    objectName: "iconChoice" + index
                    width: grid.cellWidth - 8
                    height: grid.cellHeight - 8
                    radius: theme.compactRadius
                    color: index === grid.currentIndex ? theme.highlight
                                                       : (cellMouse.containsMouse
                                                          ? theme.alternateBase : "transparent")

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 4
                        spacing: 4

                        Image {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.preferredWidth: dialog.iconWidth
                            Layout.preferredHeight: dialog.iconHeight
                            source: cell.modelData.source
                            sourceSize.width: dialog.iconWidth
                            sourceSize.height: dialog.iconHeight
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: cell.modelData.label.length > 0
                            text: cell.modelData.label
                            horizontalAlignment: Text.AlignHCenter
                            color: cell.index === grid.currentIndex ? theme.highlightedText
                                                                    : theme.text
                            font.pixelSize: theme.fontSize
                        }
                    }

                    MouseArea {
                        id: cellMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            grid.forceActiveFocus();
                            grid.currentIndex = cell.index;
                        }
                        onDoubleClicked: {
                            grid.currentIndex = cell.index;
                            dialog.accept();
                        }
                    }
                }
            }
        }

        DialogActions {
            targetDialog: dialog
            highlighted: true
        }
    }
}
