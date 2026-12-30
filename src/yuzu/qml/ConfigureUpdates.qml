// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsPage {
    id: pageRoot

    readonly property var builds: page.experimental.builds
    readonly property var columnWidths: [0.46, 0.18, 0.2, 0.16]

    spacing: theme.contentPadding

    SettingsCard {
        title: qsTr("Updates")
        spacing: 8

        SettingsRows { model: page.rows }

        SettingsButton {
            objectName: "checkForUpdatesButton"
            text: qsTr("Check for Updates")
            enabled: !page.updates.checking
            onClicked: page.updates.checkForUpdates()
        }

        Text {
            objectName: "updateStatus"
            width: parent.width
            visible: page.updates.status.length > 0
            text: page.updates.status
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }
    }

    SettingsCard {
        title: qsTr("Experimental Builds")
        spacing: 8

        RowLayout {
            width: parent.width
            spacing: 8

            Text {
                text: qsTr("Folder")
                color: theme.text
                font.pixelSize: theme.fontSize
            }

            SettingsTextField {
                id: folderField
                objectName: "experimentalFolderField"
                Layout.fillWidth: true
                text: page.experimental.folder
                enabled: page.experimental.folderEditable
                toolTip: page.experimental.folderToolTip
                tooltipHost: pageRoot
                onEditingFinished: page.experimental.changeFolder(text)

                Connections {
                    target: page.experimental
                    function onChanged() {
                        if (!folderField.activeFocus) {
                            folderField.text = page.experimental.folder;
                        }
                    }
                }
            }

            SettingsButton {
                objectName: "experimentalBrowseButton"
                text: qsTr("Browse...")
                enabled: page.experimental.folderEditable
                toolTip: page.experimental.folderToolTip
                tooltipHost: pageRoot
                onClicked: page.experimental.browse()
            }
        }

        Rectangle {
            width: parent.width
            height: 28 + 26 * 4 + 2
            visible: pageRoot.builds.length > 0
            radius: theme.compactRadius
            color: theme.base
            border.width: 1
            border.color: theme.border
            clip: true

            HoverHandler {
                id: buildsHover
            }

            SettingsToolTip {
                host: pageRoot
                anchorItem: buildList
                active: buildsHover.hovered
                text: qsTr("Select a build to launch or delete it.")
            }

            Row {
                id: buildHeader
                x: 1
                y: 1
                width: parent.width - 2
                height: 28

                Repeater {
                    model: [qsTr("Branch"), qsTr("Commit"), qsTr("Built"), qsTr("Status")]

                    delegate: Rectangle {
                        required property var modelData
                        required property int index

                        width: buildHeader.width * pageRoot.columnWidths[index]
                        height: buildHeader.height
                        color: theme.button
                        border.width: 1
                        border.color: theme.border

                        Text {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            verticalAlignment: Text.AlignVCenter
                            text: modelData
                            color: theme.buttonText
                            font.pixelSize: theme.fontSize
                            font.bold: true
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            ListView {
                id: buildList
                objectName: "experimentalBuildList"
                anchors.top: buildHeader.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 1
                clip: true
                model: pageRoot.builds
                currentIndex: page.experimental.selectedIndex
                keyNavigationEnabled: true
                activeFocusOnTab: true
                boundsBehavior: Flickable.StopAtBounds

                onCurrentIndexChanged: page.experimental.selectedIndex = currentIndex
                Keys.onReturnPressed: page.experimental.launchSelected()
                Keys.onEnterPressed: page.experimental.launchSelected()

                delegate: Rectangle {
                    id: buildRow

                    required property var modelData
                    required property int index
                    readonly property bool current: ListView.isCurrentItem
                    readonly property var cells: [modelData.branch, modelData.commit,
                                                  modelData.built, modelData.status]

                    width: buildList.width
                    height: 26
                    color: current ? theme.highlight
                                   : (index % 2 === 1 ? theme.alternateBase : theme.base)

                    Row {
                        anchors.fill: parent

                        Repeater {
                            model: buildRow.cells

                            delegate: Item {
                                id: cell

                                required property var modelData
                                required property int index

                                width: buildRow.width * pageRoot.columnWidths[index]
                                height: buildRow.height

                                Text {
                                    id: cellText
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    verticalAlignment: Text.AlignVCenter
                                    text: cell.modelData
                                    color: buildRow.current ? theme.highlightedText : theme.text
                                    font.pixelSize: theme.fontSize
                                    font.bold: buildRow.modelData.bold
                                    elide: Text.ElideRight
                                }

                                HoverHandler {
                                    id: cellHover
                                    enabled: cell.index === 1
                                }

                                SettingsToolTip {
                                    host: pageRoot
                                    anchorItem: cell
                                    active: cellHover.hovered
                                    text: buildRow.modelData.commitToolTip
                                }
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            buildList.currentIndex = buildRow.index;
                            buildList.forceActiveFocus();
                        }
                        onDoubleClicked: {
                            buildList.currentIndex = buildRow.index;
                            page.experimental.launchSelected();
                        }
                    }
                }
            }
        }

        Text {
            objectName: "experimentalEmpty"
            width: parent.width
            visible: pageRoot.builds.length === 0
            text: qsTr("No experimental builds are installed. Build one from Help > Version Manager.")
            color: theme.disabledText
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        Row {
            visible: pageRoot.builds.length > 0
            spacing: 8

            SettingsButton {
                objectName: "experimentalLaunchButton"
                text: qsTr("Launch")
                enabled: page.experimental.selectionActionsEnabled
                toolTip: page.experimental.launchToolTip
                tooltipHost: pageRoot
                onClicked: page.experimental.launchSelected()
            }

            SettingsButton {
                objectName: "experimentalDeleteButton"
                text: qsTr("Delete")
                enabled: page.experimental.selectionActionsEnabled
                toolTip: page.experimental.deleteToolTip
                tooltipHost: pageRoot
                onClicked: page.experimental.deleteSelected()
            }
        }
    }

    SettingsCard {
        title: qsTr("Actions")

        Row {
            spacing: 8

            SettingsButton {
                objectName: "openVersionManagerButton"
                text: qsTr("Open Version Manager...")
                toolTip: qsTr("Saves the settings and closes this window.")
                tooltipHost: pageRoot
                onClicked: page.experimental.openVersionManager()
            }

            SettingsButton {
                objectName: "deleteExperimentalButton"
                text: page.experimental.deleteAllText
                enabled: page.experimental.deleteAllEnabled
                toolTip: page.experimental.deleteAllToolTip
                tooltipHost: pageRoot
                onClicked: page.experimental.deleteBuilds()
            }
        }
    }

    Item {
        width: 1
        height: 12
    }
}
