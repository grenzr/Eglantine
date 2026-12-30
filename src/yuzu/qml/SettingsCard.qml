// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Item {
    id: root

    property string title
    property string subtitle: ""
    property string searchAnchor: title
    property bool highlighted: false
    property alias spacing: cardColumn.spacing
    default property alias content: cardColumn.data

    width: parent ? parent.width : implicitWidth
    implicitWidth: 200
    implicitHeight: cardColumn.y + cardColumn.implicitHeight + 12
    height: implicitHeight
    readonly property real chromeHeight: cardColumn.y + 12

    function findPage(item) {
        let current = item;
        while (current) {
            if (typeof current.registerAnchor === "function") {
                return current;
            }
            current = current.parent;
        }
        return null;
    }

    function pulseHighlight() {
        highlighted = true;
        highlightTimer.restart();
    }

    Component.onCompleted: {
        const page = findPage(root.parent);
        if (page && searchAnchor.length > 0) {
            page.registerAnchor(searchAnchor, root);
        }
    }

    Component.onDestruction: {
        const page = findPage(root.parent);
        if (page && searchAnchor.length > 0) {
            page.unregisterAnchor(searchAnchor, root);
        }
    }

    Timer {
        id: highlightTimer
        interval: 1600
        repeat: false
        onTriggered: root.highlighted = false
    }

    Rectangle {
        anchors.fill: parent
        radius: theme.controlRadius
        color: theme.alternateBase
        border.width: root.highlighted ? 2 : 1
        border.color: root.highlighted ? theme.highlight : theme.border
    }

    Text {
        id: titleText
        x: 14
        y: 12
        width: root.width - 28
        visible: root.title.length > 0
        text: root.title
        color: theme.text
        font.pixelSize: theme.fontSize + 1
        font.bold: true
        elide: Text.ElideRight
    }

    Text {
        id: subtitleText
        x: 14
        y: titleText.visible ? titleText.y + titleText.height + 3 : 12
        width: root.width - 28
        visible: root.subtitle.length > 0
        text: root.subtitle
        color: theme.placeholderText
        font.pixelSize: Math.max(11, theme.fontSize - 1)
        wrapMode: Text.WordWrap
    }

    Column {
        id: cardColumn
        x: 14
        y: subtitleText.visible
           ? subtitleText.y + subtitleText.height + 8
           : (titleText.visible ? titleText.y + titleText.height + 8 : 12)
        width: root.width - 28
        spacing: theme.smallSpacing
    }
}
