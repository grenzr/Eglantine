// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    color: theme.window

    Rectangle {
        id: panel
        anchors.fill: parent
        anchors.leftMargin: 4
        anchors.topMargin: 4
        anchors.bottomMargin: 4
        anchors.rightMargin: 0
        radius: theme.controlRadius
        color: theme.alternateBase
        border.width: 1
        border.color: theme.border
        clip: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: theme.spacing
            spacing: theme.spacing

            Loader {
                objectName: "settingsSearchField"
                Layout.fillWidth: true
                Layout.preferredHeight: theme.controlHeight
                active: frame.searchVisible
                visible: active
                source: "qrc:/qml/SettingsSearchField.qml"
            }

            Item {
                id: gameHeaderBox
                visible: frame.gameHeader !== null
                Layout.fillWidth: true
                Layout.preferredHeight: visible ? headerCol.implicitHeight + 10 : 0

                Column {
                    id: headerCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    spacing: theme.spacing

                    RowLayout {
                        width: parent.width
                        spacing: 10

                        Rectangle {
                            Layout.preferredWidth: 52
                            Layout.preferredHeight: 52
                            radius: theme.controlRadius
                            color: theme.base
                            border.width: 1
                            border.color: theme.border
                            clip: true

                            Image {
                                objectName: "gameIcon"
                                anchors.fill: parent
                                anchors.margins: 1
                                source: frame.gameHeader ? frame.gameHeader.iconSource : ""
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                cache: false
                                visible: frame.gameHeader !== null
                                         && frame.gameHeader.iconSource.length > 0
                            }
                        }

                        Column {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 2

                            Text {
                                width: parent.width
                                text: frame.gameHeader ? frame.gameHeader.gameName : ""
                                color: theme.text
                                font.pixelSize: theme.fontSize
                                font.bold: true
                                wrapMode: Text.WordWrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }

                            Text {
                                width: parent.width
                                text: {
                                    if (!frame.gameHeader) {
                                        return "";
                                    }
                                    const ver = frame.gameHeader.version;
                                    const tid = frame.gameHeader.titleId;
                                    if (ver.length > 0 && tid.length > 0) {
                                        return "v" + ver + " \u00B7 " + tid;
                                    }
                                    return tid.length > 0 ? tid : ver;
                                }
                                color: theme.placeholderText
                                font.pixelSize: Math.max(10, theme.fontSize - 2)
                                elide: Text.ElideRight
                            }
                        }
                    }

                    Rectangle {
                        width: parent.width
                        height: 1
                        color: theme.mid
                        opacity: 0.45
                    }
                }
            }

            ListView {
                id: list
                objectName: "selectorList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 2
                clip: true
                model: frame.categoryItems
                currentIndex: frame.currentCategory

                onCountChanged: positionViewAtIndex(frame.currentCategory, ListView.Contain)
                keyNavigationEnabled: false
                activeFocusOnTab: true
                boundsBehavior: Flickable.StopAtBounds

                Keys.onUpPressed: frame.selectCategory(Math.max(0, frame.currentCategory - 1))
                Keys.onDownPressed: frame.selectCategory(Math.min(count - 1, frame.currentCategory + 1))

                delegate: Item {
                    id: wrapper

                    required property var modelData
                    required property int index
                    readonly property bool hasSep: Boolean(modelData.separator) && index > 0

                    width: list.width
                    height: theme.controlHeight + (hasSep ? 13 : 0) + subpages.implicitHeight

                    Rectangle {
                        visible: wrapper.hasSep
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        y: 6
                        height: 1
                        color: theme.mid
                        opacity: 0.45
                    }

                    Rectangle {
                        id: item

                        readonly property bool current: wrapper.index === frame.currentCategory

                        objectName: "category_" + wrapper.index
                        anchors.left: parent.left
                        anchors.right: parent.right
                        y: wrapper.hasSep ? 13 : 0
                        height: theme.controlHeight
                        radius: theme.compactRadius
                        color: current ? theme.highlight
                                       : (hover.hovered ? theme.midlight : "transparent")

                        Accessible.role: Accessible.ListItem
                        Accessible.name: wrapper.modelData.name
                        Accessible.selected: current

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 4
                            spacing: 6

                            Image {
                                visible: Boolean(wrapper.modelData.icon)
                                         && wrapper.modelData.icon.length > 0
                                Layout.preferredWidth: 16
                                Layout.preferredHeight: 16
                                Layout.alignment: Qt.AlignVCenter
                                source: visible ? theme.iconUrl(wrapper.modelData.icon, item.current ? theme.highlightedText : theme.text)
                                                : ""
                                sourceSize.width: 16
                                sourceSize.height: 16
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                            }

                            Text {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignVCenter
                                text: wrapper.modelData.name
                                color: item.current ? theme.highlightedText : theme.text
                                font.pixelSize: theme.fontSize
                                elide: Text.ElideRight
                            }
                        }

                        HoverHandler {
                            id: hover
                            onHoveredChanged: {
                                if (hovered)
                                    frame.preparePage(wrapper.index);
                            }
                        }

                        SettingsNavigationHandler {
                            onActivated: {
                                frame.selectCategory(wrapper.index);
                                list.forceActiveFocus();
                            }
                        }
                    }

                    Column {
                        id: subpages
                        anchors.top: item.bottom
                        anchors.left: parent.left
                        anchors.leftMargin: 22
                        anchors.right: parent.right
                        spacing: theme.smallSpacing

                        Repeater {
                            model: item.current ? frame.tabs : []

                            delegate: Rectangle {
                                id: subpage
                                required property int index
                                required property string modelData
                                readonly property bool selected: frame.currentTab === index

                                objectName: "settingsSubpage_" + wrapper.index + "_" + index
                                width: subpages.width
                                height: theme.compactHeight
                                radius: theme.compactRadius
                                activeFocusOnTab: true
                                color: selected ? theme.alternateBase
                                                : (subpageHover.hovered ? theme.midlight : "transparent")
                                border.width: activeFocus ? theme.focusWidth : 0
                                border.color: theme.highlight

                                Accessible.role: Accessible.ListItem
                                Accessible.name: modelData
                                Accessible.selected: selected
                                Accessible.onPressAction: frame.selectTab(index)
                                Keys.onReturnPressed: frame.selectTab(index)
                                Keys.onSpacePressed: frame.selectTab(index)

                                Text {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 4
                                    text: subpage.modelData
                                    color: subpage.selected ? theme.text : theme.placeholderText
                                    font.pixelSize: theme.fontSize
                                    elide: Text.ElideRight
                                    verticalAlignment: Text.AlignVCenter
                                }

                                HoverHandler {
                                    id: subpageHover
                                    onHoveredChanged: {
                                        if (hovered)
                                            frame.preparePage(wrapper.index, subpage.index);
                                    }
                                }

                                SettingsNavigationHandler {
                                    onActivated: frame.selectTab(subpage.index)
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                id: profileDivider
                objectName: "settingsProfileDivider"
                visible: frame.profileManager !== null
                Layout.fillWidth: true
                Layout.preferredHeight: visible ? 1 : 0
                Layout.topMargin: 2
                color: theme.mid
                opacity: 0.45
            }

            Item {
                id: profileFooter
                objectName: "settingsProfileFooter"
                visible: frame.profileManager !== null
                Layout.fillWidth: true
                Layout.preferredHeight: visible ? implicitHeight : 0
                implicitHeight: Math.max(52, theme.fontSize + 40)

                Rectangle {
                    id: profileRow
                    anchors.fill: parent
                    radius: theme.controlRadius
                    color: profileMouse.containsMouse ? theme.midlight : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 4
                        anchors.rightMargin: 4
                        anchors.topMargin: 8
                        anchors.bottomMargin: 8
                        spacing: theme.smallSpacing

                        Rectangle {
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28
                            Layout.alignment: Qt.AlignVCenter
                            radius: width / 2
                            color: theme.base
                            border.width: 1
                            border.color: theme.mid
                            clip: true

                            Image {
                                objectName: "settingsProfileAvatar"
                                anchors.fill: parent
                                anchors.margins: 1
                                source: frame.profileManager
                                        && frame.profileManager.currentAvatar.length > 0
                                        ? frame.profileManager.currentAvatar
                                        : theme.iconUrl("no_avatar", theme.disabledText)
                                sourceSize.width: 36
                                sourceSize.height: 36
                                fillMode: frame.profileManager
                                          && frame.profileManager.currentAvatar.length > 0
                                          ? Image.PreserveAspectCrop : Image.PreserveAspectFit
                                cache: false
                                smooth: true
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 1

                            Text {
                                objectName: "settingsProfileName"
                                Layout.fillWidth: true
                                text: frame.profileManager
                                      && frame.profileManager.currentUsername.length > 0
                                      ? frame.profileManager.currentUsername : qsTr("No profile")
                                color: theme.text
                                font.pixelSize: theme.fontSize + 1
                                font.bold: true
                                elide: Text.ElideRight
                            }

                            Text {
                                objectName: "settingsProfileSubtitle"
                                Layout.fillWidth: true
                                text: qsTr("Switch user")
                                color: theme.disabledText
                                font.pixelSize: Math.max(10, theme.fontSize - 2)
                                elide: Text.ElideRight
                            }
                        }

                        Image {
                            Layout.preferredWidth: 16
                            Layout.preferredHeight: 16
                            Layout.alignment: Qt.AlignVCenter
                            source: theme.iconUrl("chevron-down", theme.disabledText)
                            sourceSize.width: 16
                            sourceSize.height: 16
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }
                    }

                    MouseArea {
                        id: profileMouse
                        objectName: "settingsProfileButton"
                        anchors.fill: parent
                        hoverEnabled: true
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Switch user")
                        onClicked: frame.showProfileSwitcher()
                    }
                }
            }
        }
    }
}
