// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: root

    implicitWidth: 920
    implicitHeight: 620
    color: theme.window
    focus: true

    Keys.onEscapePressed: dialog.reject()

    component Badge: Rectangle {
        id: badge

        property string label
        property color fill: "transparent"
        property color outline: "transparent"
        property color textColor: theme.text

        implicitWidth: badgeText.implicitWidth + 12
        implicitHeight: badgeText.implicitHeight + 2
        radius: 3
        color: fill
        border.width: outline.a > 0 ? 1 : 0
        border.color: outline

        Text {
            id: badgeText
            anchors.centerIn: parent
            text: badge.label
            color: badge.textColor
            font.pixelSize: Math.round(theme.fontSize * 0.85)
            font.bold: true
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        anchors.topMargin: 20
        anchors.bottomMargin: 16
        spacing: 12

        Text {
            Layout.fillWidth: true
            text: qsTr("Version Manager")
            color: theme.text
            font.pixelSize: Math.round(theme.fontSize * 1.35)
            font.bold: true
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("Experimental builds of branches and pull requests, installed beside this release. Pick a commit to build it, or switch to a build you already have.")
            color: theme.text
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            ColumnLayout {
                Layout.preferredWidth: 220
                Layout.fillHeight: true
                spacing: 6

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: theme.controlRadius
                    color: theme.base
                    border.width: branchList.activeFocus ? 2 : 1
                    border.color: branchList.activeFocus ? theme.highlight : theme.border

                    ListView {
                        id: branchList
                        objectName: "branchList"
                        anchors.fill: parent
                        anchors.margins: 4
                        clip: true
                        model: dialog.branches
                        currentIndex: dialog.branchIndex
                        activeFocusOnTab: true
                        highlightMoveDuration: 0
                        boundsBehavior: Flickable.StopAtBounds
                        C.ScrollBar.vertical: C.ScrollBar {}

                        Keys.onUpPressed: dialog.branchIndex = Math.max(0, dialog.branchIndex - 1)
                        Keys.onDownPressed: dialog.branchIndex = Math.min(count - 1, dialog.branchIndex + 1)

                        delegate: Rectangle {
                            id: branchRow

                            required property var modelData
                            required property int index

                            width: branchList.width
                            height: 28
                            radius: 5
                            color: index === dialog.branchIndex ? theme.highlight
                                   : (branchMouse.containsMouse ? theme.alternateBase : "transparent")

                            Text {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                verticalAlignment: Text.AlignVCenter
                                text: branchRow.modelData.text
                                elide: Text.ElideMiddle
                                font.pixelSize: theme.fontSize
                                font.bold: branchRow.modelData.bold
                                color: branchRow.index === dialog.branchIndex ? theme.highlightedText
                                                                              : theme.text
                            }

                            MouseArea {
                                id: branchMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                onClicked: function(mouse) {
                                    branchList.forceActiveFocus();
                                    if (mouse.button === Qt.RightButton) {
                                        if (branchRow.modelData.removable) {
                                            branchMenu.row = branchRow.index;
                                            branchMenu.popup();
                                        }
                                        return;
                                    }
                                    dialog.branchIndex = branchRow.index;
                                }
                            }

                            SettingsToolTip {
                                host: root
                                anchorItem: branchRow
                                active: branchMouse.containsMouse && branchRow.modelData.toolTip.length > 0
                                text: branchRow.modelData.toolTip
                            }
                        }
                    }

                    C.Menu {
                        id: branchMenu

                        property int row: -1

                        C.MenuItem {
                            objectName: "removeBranchAction"
                            text: qsTr("Remove from List")
                            onTriggered: dialog.removeBranch(branchMenu.row)
                        }
                    }
                }

                SettingsButton {
                    objectName: "addBranchButton"
                    Layout.fillWidth: true
                    text: qsTr("Add Branch...")
                    enabled: dialog.buttons.addEnabled === true
                    toolTip: qsTr("List another branch or pull request here.")
                    tooltipHost: root
                    onClicked: dialog.addBranch()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: theme.controlRadius
                color: theme.base
                border.width: commitList.activeFocus ? 2 : 1
                border.color: commitList.activeFocus ? theme.highlight : theme.border

                ListView {
                    id: commitList
                    objectName: "commitList"
                    anchors.fill: parent
                    anchors.margins: 4
                    clip: true
                    spacing: 1
                    model: dialog.commits
                    currentIndex: dialog.commitIndex
                    activeFocusOnTab: true
                    highlightMoveDuration: 0
                    boundsBehavior: Flickable.StopAtBounds
                    C.ScrollBar.vertical: C.ScrollBar {}

                    Keys.onUpPressed: dialog.commitIndex = Math.max(0, dialog.commitIndex - 1)
                    Keys.onDownPressed: dialog.commitIndex = Math.min(count - 1, dialog.commitIndex + 1)

                    onCountChanged: positionViewAtBeginning()

                    delegate: Rectangle {
                        id: commitRow

                        required property var modelData
                        required property int index
                        readonly property bool selected: index === dialog.commitIndex
                        readonly property color textColor: selected ? theme.highlightedText : theme.text

                        width: commitList.width
                        height: commitColumn.implicitHeight + 12
                        radius: 5
                        color: selected ? theme.highlight
                               : (modelData.current ? theme.withAlpha(theme.highlight, 45 / 255)
                                                    : (commitMouse.containsMouse ? theme.alternateBase
                                                                                 : "transparent"))

                        ColumnLayout {
                            id: commitColumn
                            x: 10
                            y: 6
                            width: parent.width - 20
                            spacing: 2

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                Text {
                                    Layout.fillWidth: true
                                    text: commitRow.modelData.subject
                                    color: commitRow.textColor
                                    font.pixelSize: theme.fontSize
                                    font.bold: true
                                    elide: Text.ElideRight
                                }

                                Badge {
                                    visible: commitRow.modelData.latest
                                    label: qsTr("Latest")
                                    fill: theme.success
                                    textColor: theme.onSuccess
                                }

                                Badge {
                                    visible: commitRow.modelData.newest
                                    label: qsTr("Newest fetched")
                                    outline: commitRow.selected ? commitRow.textColor : theme.success
                                    textColor: commitRow.selected ? commitRow.textColor : theme.success
                                }

                                Badge {
                                    visible: commitRow.modelData.current
                                    label: qsTr("Current build")
                                    fill: commitRow.selected ? commitRow.textColor : theme.highlight
                                    textColor: commitRow.selected ? theme.highlight
                                                                  : theme.highlightedText
                                }

                                Badge {
                                    visible: commitRow.modelData.built
                                    label: qsTr("Built")
                                    outline: theme.withAlpha(commitRow.textColor, 0.5)
                                    textColor: commitRow.textColor
                                }

                                Badge {
                                    visible: commitRow.modelData.running
                                    label: qsTr("Running")
                                    outline: theme.withAlpha(commitRow.textColor, 0.5)
                                    textColor: commitRow.textColor
                                }

                                Text {
                                    text: commitRow.modelData.meta
                                    color: theme.withAlpha(commitRow.textColor,
                                                      commitRow.selected ? 0.8 : 0.6)
                                    font.pixelSize: theme.fontSize
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                visible: commitRow.modelData.details.length > 0
                                text: commitRow.modelData.details
                                color: theme.withAlpha(commitRow.textColor,
                                                  commitRow.selected ? 0.8 : 0.6)
                                font.pixelSize: theme.fontSize
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            id: commitMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                commitList.forceActiveFocus();
                                dialog.commitIndex = commitRow.index;
                            }
                        }

                        SettingsToolTip {
                            host: root
                            anchorItem: commitRow
                            active: commitMouse.containsMouse && commitRow.modelData.toolTip.length > 0
                            text: commitRow.modelData.toolTip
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

            SettingsButton {
                objectName: "buildButton"
                text: dialog.buttons.buildText || qsTr("Build")
                enabled: dialog.buttons.buildEnabled === true
                toolTip: dialog.buttons.buildToolTip || ""
                tooltipHost: root
                onClicked: dialog.build()
            }

            SettingsButton {
                objectName: "deleteButton"
                text: qsTr("Delete Instance")
                enabled: dialog.buttons.deleteEnabled === true
                toolTip: dialog.buttons.deleteToolTip || ""
                tooltipHost: root
                onClicked: dialog.deleteInstance()
            }

            SettingsButton {
                objectName: "launchButton"
                text: qsTr("Launch")
                enabled: dialog.buttons.launchEnabled === true
                toolTip: dialog.buttons.launchToolTip || ""
                tooltipHost: root
                onClicked: dialog.launch()
            }

            Item {
                Layout.fillWidth: true
            }

            SettingsButton {
                objectName: "closeButton"
                text: qsTr("Close")
                onClicked: dialog.reject()
            }
        }
    }
}
