// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Layouts

Rectangle {
    id: root

    readonly property var profiles: frame.profileManager ? frame.profileManager.profiles : []
    readonly property int currentIndex: frame.profileManager
                                        ? frame.profileManager.currentProfileIndex : -1
    readonly property bool addEnabled: frame.profileManager
                                       ? frame.profileManager.addEnabled : false
    readonly property int profileRowHeight: Math.max(52, theme.fontSize + 38)

    implicitWidth: 324
    implicitHeight: content.implicitHeight + 28
    color: theme.alternateBase
    radius: 14
    border.width: 1
    border.color: theme.mid
    focus: true
    transformOrigin: Item.BottomLeft

    function animateOpen() {
        opening.restart();
    }

    ParallelAnimation {
        id: opening

        NumberAnimation {
            target: root
            property: "opacity"
            from: 0
            to: 1
            duration: theme.hoverDuration
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: root
            property: "scale"
            from: 0.96
            to: 1
            duration: theme.slideDuration
            easing.type: Easing.OutCubic
        }
    }

    Keys.onEscapePressed: frame.closeProfileSwitcher()

    onImplicitWidthChanged: frame.setProfileSwitcherSize(implicitWidth, implicitHeight)
    onImplicitHeightChanged: frame.setProfileSwitcherSize(implicitWidth, implicitHeight)
    Component.onCompleted: frame.setProfileSwitcherSize(implicitWidth, implicitHeight)

    function avatarSource(profile) {
        if (profile && profile.avatar && profile.avatar.length > 0) {
            return profile.avatar;
        }
        return theme.iconUrl("no_avatar", theme.disabledText);
    }

    ColumnLayout {
        id: content

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 14
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                objectName: "profileSwitcherTitle"
                Layout.fillWidth: true
                text: qsTr("Switch user")
                color: theme.text
                font.pixelSize: theme.fontSize + 5
                font.bold: true
                elide: Text.ElideRight
            }

            Rectangle {
                id: closeButton
                objectName: "profileSwitcherCloseButton"
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
                radius: width / 2
                color: closeMouse.containsMouse ? theme.midlight : theme.mid
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Close")

                Image {
                    anchors.centerIn: parent
                    width: 14
                    height: 14
                    source: theme.iconUrl("close", theme.text)
                    sourceSize.width: 14
                    sourceSize.height: 14
                    fillMode: Image.PreserveAspectFit
                }

                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: frame.closeProfileSwitcher()
                }
            }
        }

        ListView {
            id: profileList
            objectName: "profileSwitcherList"
            visible: root.profiles.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: visible
                                   ? Math.min(count, 6) * root.profileRowHeight
                                     + Math.max(0, Math.min(count, 6) - 1) * spacing
                                   : 0
            clip: true
            spacing: 4
            model: root.profiles
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            C.ScrollBar.vertical: C.ScrollBar {}

            delegate: Rectangle {
                id: profileRow
                objectName: "profileSwitcherRow"

                required property var modelData
                required property int index

                readonly property bool selected: modelData.index === root.currentIndex

                width: profileList.width
                height: root.profileRowHeight
                radius: theme.panelRadius
                color: selected ? theme.midlight
                                : (rowMouse.containsMouse ? theme.mid : "transparent")
                border.width: selected ? 1 : 0
                border.color: theme.highlight

                Accessible.role: Accessible.MenuItem
                Accessible.name: modelData.username
                Accessible.checkable: true
                Accessible.checked: selected

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 10

                    Rectangle {
                        Layout.preferredWidth: 38
                        Layout.preferredHeight: 38
                        Layout.alignment: Qt.AlignVCenter
                        radius: width / 2
                        clip: true
                        color: theme.base
                        border.width: 1
                        border.color: profileRow.selected ? theme.highlight : theme.mid

                        Image {
                            anchors.fill: parent
                            anchors.margins: 1
                            source: root.avatarSource(profileRow.modelData)
                            sourceSize.width: 38
                            sourceSize.height: 38
                            fillMode: profileRow.modelData.avatar
                                      && profileRow.modelData.avatar.length > 0
                                      ? Image.PreserveAspectCrop : Image.PreserveAspectFit
                            cache: false
                            smooth: true
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignVCenter
                        text: profileRow.modelData.username
                        color: theme.text
                        font.pixelSize: theme.fontSize + 1
                        font.bold: profileRow.selected
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        visible: profileRow.selected
                        Layout.preferredWidth: 20
                        Layout.preferredHeight: 20
                        Layout.alignment: Qt.AlignVCenter
                        radius: width / 2
                        color: theme.highlight

                        Image {
                            anchors.centerIn: parent
                            width: 12
                            height: 12
                            source: theme.iconUrl("checked", theme.highlightedText)
                            sourceSize.width: 12
                            sourceSize.height: 12
                            fillMode: Image.PreserveAspectFit
                        }
                    }
                }

                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: frame.selectProfile(profileRow.modelData.index)
                }
            }
        }

        Text {
            objectName: "profileSwitcherEmptyHint"
            visible: root.profiles.length === 0
            Layout.fillWidth: true
            Layout.topMargin: 8
            Layout.bottomMargin: 8
            text: qsTr("No profiles yet")
            color: theme.disabledText
            font.pixelSize: theme.fontSize
            horizontalAlignment: Text.AlignHCenter
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: theme.mid
            opacity: 0.45
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Rectangle {
                id: addButton
                objectName: "profileSwitcherAddButton"
                Layout.preferredHeight: 36
                Layout.preferredWidth: addRow.implicitWidth + 24
                radius: height / 2
                color: addMouse.containsMouse && root.addEnabled ? theme.midlight : "transparent"
                border.width: 1
                border.color: root.addEnabled ? theme.mid : theme.border
                opacity: root.addEnabled ? 1 : 0.5
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Add a profile")

                Row {
                    id: addRow
                    anchors.centerIn: parent
                    spacing: 6

                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16
                        height: 16
                        source: theme.iconUrl("circle-plus", theme.text)
                        sourceSize.width: 16
                        sourceSize.height: 16
                        fillMode: Image.PreserveAspectFit
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Add a profile")
                        color: theme.text
                        font.pixelSize: theme.fontSize
                    }
                }

                MouseArea {
                    id: addMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: root.addEnabled
                    onClicked: frame.addProfile()
                }
            }

            Item {
                Layout.fillWidth: true
            }

            Rectangle {
                id: manageButton
                objectName: "profileSwitcherManageButton"
                Layout.preferredHeight: 36
                Layout.preferredWidth: manageRow.implicitWidth + 8
                radius: theme.controlRadius
                color: manageMouse.containsMouse ? theme.mid : "transparent"
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Manage profiles")

                Row {
                    id: manageRow
                    anchors.centerIn: parent
                    spacing: 4

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Manage profiles")
                        color: theme.highlight
                        font.pixelSize: theme.fontSize
                    }

                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 14
                        height: 14
                        source: theme.iconUrl("chevron-right", theme.highlight)
                        sourceSize.width: 14
                        sourceSize.height: 14
                        fillMode: Image.PreserveAspectFit
                    }
                }

                MouseArea {
                    id: manageMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: frame.openProfileManager()
                }
            }
        }
    }
}
