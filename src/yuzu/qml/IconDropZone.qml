// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Item {
    id: root

    property url source: ""
    property bool hasIcon: false
    property var resolveDrop: function(urls) { return ""; }
    property Item tooltipHost: null
    property bool dragging: false
    readonly property bool active: dragging || mouse.containsMouse

    signal clicked()
    signal fileDropped(string path)

    implicitWidth: 128
    implicitHeight: 128
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Drop an image here or click to browse")

    Keys.onSpacePressed: root.clicked()
    Keys.onReturnPressed: root.clicked()
    Keys.onEnterPressed: root.clicked()

    Rectangle {
        anchors.fill: parent
        anchors.margins: 1
        visible: !root.hasIcon
        radius: width / 8
        color: Qt.rgba((root.active ? theme.highlight : theme.mid).r,
                       (root.active ? theme.highlight : theme.mid).g,
                       (root.active ? theme.highlight : theme.mid).b,
                       root.active ? 40 / 255 : 20 / 255)
        border.width: root.activeFocus ? 3 : 2
        border.color: root.active || root.activeFocus ? theme.highlight : theme.border

        Text {
            anchors.fill: parent
            anchors.margins: 8
            text: root.dragging ? qsTr("Release to use this image")
                                : qsTr("Drop an icon here\nor click to browse")
            color: theme.placeholderText
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    Image {
        objectName: "iconImage"
        anchors.fill: parent
        visible: root.hasIcon
        source: root.source
        sourceSize.width: root.width * 2
        sourceSize.height: root.height * 2
        cache: false
        smooth: true
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: 1
        visible: root.hasIcon && (root.active || root.activeFocus)
        radius: width / 8
        color: Qt.rgba(0, 0, 0, root.active ? 120 / 255 : 0)
        border.width: root.activeFocus ? 2 : 0
        border.color: theme.highlight

        Text {
            anchors.fill: parent
            visible: root.active
            text: qsTr("Drop to replace")
            color: "white"
            font.pixelSize: theme.fontSize
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: {
            root.forceActiveFocus();
            root.clicked();
        }
    }

    DropArea {
        anchors.fill: parent
        onEntered: function(drag) {
            if (root.resolveDrop(drag.urls).length > 0) {
                root.dragging = true;
                drag.acceptProposedAction();
            } else {
                drag.accepted = false;
            }
        }
        onExited: root.dragging = false
        onDropped: function(drop) {
            root.dragging = false;
            const path = root.resolveDrop(drop.urls);
            if (path.length > 0) {
                drop.acceptProposedAction();
                root.fileDropped(path);
            }
        }
    }

    SettingsToolTip {
        host: root.tooltipHost ? root.tooltipHost : root.parent
        anchorItem: root
        active: mouse.containsMouse && !root.dragging
        text: qsTr("Drop an image here or click to browse")
    }
}
