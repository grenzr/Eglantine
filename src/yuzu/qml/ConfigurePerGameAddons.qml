// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    color: theme.window

    component HeaderCell: Rectangle {
        id: cell

        property string label
        property int column

        color: headerMouse.containsMouse ? theme.alternateBase : theme.button
        border.width: 1
        border.color: theme.border

        Text {
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.right: sortMark.left
            anchors.verticalCenter: parent.verticalCenter
            text: cell.label
            color: theme.buttonText
            font.pixelSize: theme.fontSize
            font.bold: true
            elide: Text.ElideRight
        }

        Text {
            id: sortMark
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            visible: page.sortColumn === cell.column
            text: page.sortAscending ? "\u25B4" : "\u25BE"
            color: theme.buttonText
            font.pixelSize: theme.fontSize
        }

        MouseArea {
            id: headerMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: page.sortBy(cell.column)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border
            enabled: page.listEnabled
            opacity: enabled ? 1 : 0.6
            clip: true

            Row {
                id: headerRow
                x: 1
                y: 1
                width: parent.width - 2
                height: 28

                HeaderCell {
                    width: headerRow.width - versionWidth.width
                    height: headerRow.height
                    label: qsTr("Patch Name")
                    column: 0
                }

                HeaderCell {
                    id: versionWidth
                    width: Math.max(150, headerRow.width * 0.25)
                    height: headerRow.height
                    label: qsTr("Version")
                    column: 1
                }
            }

            ListView {
                id: addonList
                objectName: "addonList"
                anchors.top: headerRow.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 1
                clip: true
                model: page.addons
                boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: true
                C.ScrollBar.vertical: C.ScrollBar {}

                delegate: Rectangle {
                    id: addonRow

                    required property var modelData
                    required property int index

                    width: addonList.width
                    height: 28
                    color: modelData.selected ? theme.highlight
                                              : (index % 2 === 1 ? theme.alternateBase : theme.base)

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onPressed: function(mouse) {
                            addonList.forceActiveFocus();
                            if (mouse.button === Qt.RightButton) {
                                if (page.prepareContextMenu(addonRow.index)) {
                                    contextMenu.openAt(addonRow, mouse.x, mouse.y);
                                }
                                return;
                            }
                            page.select(addonRow.index,
                                        (mouse.modifiers & Qt.ControlModifier) !== 0,
                                        (mouse.modifiers & Qt.ShiftModifier) !== 0);
                        }
                    }

                    SettingsCheckBox {
                        id: addonCheck
                        anchors.left: parent.left
                        anchors.leftMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - versionWidth.width - 16
                        text: addonRow.modelData.name
                        checked: addonRow.modelData.checked
                        onToggled: page.setChecked(addonRow.index, checked)
                    }

                    Text {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: versionWidth.width - 16
                        text: addonRow.modelData.version
                        color: addonRow.modelData.selected ? theme.highlightedText : theme.text
                        font.pixelSize: theme.fontSize
                        elide: Text.ElideRight
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            SettingsButton {
                objectName: "importZipButton"
                Layout.fillWidth: true
                text: qsTr("Import Mod from ZIP")
                onClicked: page.installModZip()
            }

            SettingsButton {
                objectName: "importFolderButton"
                Layout.fillWidth: true
                text: qsTr("Import Mod from Folder")
                onClicked: page.installModFolder()
            }
        }
    }

    SettingsContextMenu {
        id: contextMenu
        parent: root
        entries: page.canOpenSelected
                 ? [{ text: qsTr("Delete") }, { text: qsTr("Open in File Manager") }]
                 : [{ text: qsTr("Delete") }]
        onTriggered: function(index) {
            if (index === 0) {
                page.deleteSelected();
            } else {
                page.openSelectedInFileManager();
            }
        }
    }
}
