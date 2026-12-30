// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Rectangle {
    id: root

    readonly property bool multiTab: frame.tabs.length > 1
    readonly property bool overflows: multiTab && tabs.contentWidth > tabs.width + 1
    readonly property bool canScrollLeft: overflows && tabs.contentX > 1
    readonly property bool canScrollRight: overflows && (tabs.contentX + tabs.width < tabs.contentWidth - 1)

    function scrollBy(delta) {
        const maxX = Math.max(0, tabs.contentWidth - tabs.width);
        tabs.contentX = Math.max(0, Math.min(maxX, tabs.contentX + delta));
    }

    function chevronUrl(hovered) {
        const c = hovered ? theme.highlight : theme.text;
        return theme.iconUrl("chevron-right", c);
    }

    color: theme.window

    Rectangle {
        anchors.left: parent.left
        anchors.leftMargin: 14
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.bottom: parent.bottom
        height: 1
        color: theme.border
    }

    Text {
        id: singleTitle
        objectName: "settingsSingleTitle"
        visible: !root.multiTab
        anchors.left: parent.left
        anchors.leftMargin: 16
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        text: frame.tabs.length === 1 ? frame.tabs[0] : frame.currentCategoryName
        color: theme.text
        font.pixelSize: theme.fontSize + 2
        font.bold: true
        elide: Text.ElideRight
    }

    Item {
        id: tabStripArea
        visible: root.multiTab
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.top: parent.top
        anchors.bottom: parent.bottom

        Rectangle {
            id: leftScrollBtn
            visible: root.canScrollLeft
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            z: 2
            width: 22
            height: 24
            radius: theme.compactRadius
            color: leftHover.hovered ? theme.alternateBase : theme.window

            Image {
                anchors.centerIn: parent
                width: 14
                height: 14
                source: leftScrollBtn.visible ? root.chevronUrl(leftHover.hovered) : ""
                sourceSize.width: 14
                sourceSize.height: 14
                rotation: 180
                smooth: true
            }

            HoverHandler {
                id: leftHover
            }

            TapHandler {
                onTapped: root.scrollBy(-140)
            }
        }

        ListView {
            id: tabs
            objectName: "settingsTabs"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            orientation: ListView.Horizontal
            spacing: 2
            clip: true
            model: frame.tabs
            currentIndex: frame.currentTab

            onCountChanged: positionViewAtIndex(frame.currentTab, ListView.Contain)
            onCurrentIndexChanged: positionViewAtIndex(frame.currentTab, ListView.Contain)
            keyNavigationEnabled: false
            activeFocusOnTab: true
            boundsBehavior: Flickable.StopAtBounds

            Keys.onLeftPressed: frame.selectTab(Math.max(0, frame.currentTab - 1))
            Keys.onRightPressed: frame.selectTab(Math.min(count - 1, frame.currentTab + 1))

            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: function(event) {
                    const delta = event.angleDelta.y !== 0 ? -event.angleDelta.y : -event.angleDelta.x;
                    if (root.overflows && delta !== 0) {
                        root.scrollBy(delta > 0 ? 72 : -72);
                        event.accepted = true;
                    }
                }
            }

            delegate: Item {
                id: tab

                required property string modelData
                required property int index
                readonly property bool current: index === frame.currentTab

                objectName: "tab_" + index
                width: label.implicitWidth + 24
                height: tabs.height

                Accessible.role: Accessible.PageTab
                Accessible.name: modelData
                Accessible.selected: current

                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 4
                    anchors.bottomMargin: 1
                    radius: theme.compactRadius
                    color: hover.hovered && !tab.current ? theme.alternateBase : "transparent"
                }

                Text {
                    id: label
                    anchors.centerIn: parent
                    text: tab.modelData
                    color: theme.text
                    font.pixelSize: theme.fontSize
                    font.bold: tab.current
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: 6
                    anchors.rightMargin: 6
                    height: 3
                    radius: 1.5
                    visible: tab.current
                    color: theme.highlight
                }

                HoverHandler {
                    id: hover
                    onHoveredChanged: {
                        if (hovered)
                            frame.preparePage(frame.currentCategory, tab.index);
                    }
                }

                SettingsNavigationHandler {
                    onActivated: {
                        frame.selectTab(tab.index);
                        tabs.forceActiveFocus();
                    }
                }
            }
        }

        Rectangle {
            id: rightScrollBtn
            visible: root.canScrollRight
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            z: 2
            width: 22
            height: 24
            radius: theme.compactRadius
            color: rightHover.hovered ? theme.alternateBase : theme.window

            Image {
                anchors.centerIn: parent
                width: 14
                height: 14
                source: rightScrollBtn.visible ? root.chevronUrl(rightHover.hovered) : ""
                sourceSize.width: 14
                sourceSize.height: 14
                smooth: true
            }

            HoverHandler {
                id: rightHover
            }

            TapHandler {
                onTapped: root.scrollBy(140)
            }
        }
    }
}
