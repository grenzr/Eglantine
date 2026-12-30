// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.Popup {
    id: root

    property var entries: []

    signal triggered(int index)

    function openAt(item, px, py) {
        const pos = item.mapToItem(parent, px, py);
        const host = parent;
        x = Math.max(4, Math.min(pos.x, host ? host.width - width - 4 : pos.x));
        y = Math.max(4, Math.min(pos.y, host ? host.height - height - 4 : pos.y));
        open();
        entryList.forceActiveFocus();
    }

    padding: theme.smallSpacing
    width: Math.max(160, entryList.contentWidthHint + 8)
    height: Math.min(entryList.contentHeight + 8, 360)
    modal: false
    focus: true
    closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside

    background: Rectangle {
        color: theme.window
        border.width: 1
        border.color: theme.border
        radius: theme.controlRadius
    }

    contentItem: ListView {
        id: entryList

        property real contentWidthHint: 0

        clip: true
        implicitHeight: contentHeight
        model: root.entries
        currentIndex: -1
        keyNavigationEnabled: true
        boundsBehavior: Flickable.StopAtBounds
        C.ScrollIndicator.vertical: C.ScrollIndicator {}

        function activateCurrent() {
            if (currentIndex >= 0 && root.entries[currentIndex].enabled !== false) {
                const chosen = currentIndex;
                root.close();
                root.triggered(chosen);
            }
        }

        Keys.onReturnPressed: activateCurrent()
        Keys.onEnterPressed: activateCurrent()

        delegate: Rectangle {
            id: entryRow

            required property var modelData
            required property int index
            readonly property bool entryEnabled: modelData.enabled !== false

            width: entryList.width
            height: 28
            radius: 5
            color: entryEnabled && (entryMouse.containsMouse || ListView.isCurrentItem)
                       ? theme.highlight : "transparent"

            Text {
                id: entryText
                anchors.left: parent.left
                anchors.leftMargin: 10
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: entryRow.modelData.text
                color: !entryRow.entryEnabled ? theme.disabledText
                                              : (entryMouse.containsMouse || entryRow.ListView.isCurrentItem
                                                 ? theme.highlightedText : theme.text)
                font.pixelSize: theme.fontSize
                elide: Text.ElideRight
                Component.onCompleted: entryList.contentWidthHint =
                    Math.max(entryList.contentWidthHint, implicitWidth + 20)
            }

            SettingsToolTip {
                host: root.parent
                anchorItem: entryRow
                active: entryMouse.containsMouse && (entryRow.modelData.toolTip || "").length > 0
                text: entryRow.modelData.toolTip || ""
            }

            MouseArea {
                id: entryMouse
                anchors.fill: parent
                hoverEnabled: true
                enabled: entryRow.entryEnabled
                onClicked: {
                    root.close();
                    root.triggered(entryRow.index);
                }
            }
        }
    }
}
