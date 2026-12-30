// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

Item {
    id: root

    default property alias content: contentColumn.data
    property alias spacing: contentColumn.spacing
    property int margin: 14
    property var registeredRows: []
    property var registeredAnchors: []

    function registerRow(rowObject, item) {
        for (let i = 0; i < registeredRows.length; ++i) {
            if (registeredRows[i].row === rowObject) {
                registeredRows[i].item = item;
                return;
            }
        }
        registeredRows.push({ row: rowObject, item: item });
    }

    function unregisterRow(rowObject, item) {
        for (let i = registeredRows.length - 1; i >= 0; --i) {
            if (registeredRows[i].row === rowObject && registeredRows[i].item === item) {
                registeredRows.splice(i, 1);
                return;
            }
        }
    }

    function registerAnchor(key, item) {
        if (!key || key.length === 0) {
            return;
        }
        for (let i = 0; i < registeredAnchors.length; ++i) {
            if (registeredAnchors[i].key === key) {
                registeredAnchors[i].item = item;
                return;
            }
        }
        registeredAnchors.push({ key: key, item: item });
    }

    function unregisterAnchor(key, item) {
        for (let i = registeredAnchors.length - 1; i >= 0; --i) {
            if (registeredAnchors[i].key === key && registeredAnchors[i].item === item) {
                registeredAnchors.splice(i, 1);
                return;
            }
        }
    }

    function scrollItemIntoView(item) {
        if (!item) {
            return;
        }
        const pos = item.mapToItem(contentColumn, 0, 0);
        const maxY = Math.max(0, contentColumn.height - flick.height + margin * 2);
        const targetY = margin + pos.y - Math.min(80, flick.height / 3);
        flick.contentY = Math.max(0, Math.min(maxY, targetY));
    }

    function revealSetting(rowObject) {
        for (let i = 0; i < registeredRows.length; ++i) {
            const entry = registeredRows[i];
            if (entry.row !== rowObject || !entry.item) {
                continue;
            }
            scrollItemIntoView(entry.item);
            break;
        }
        if (rowObject && rowObject.highlight) {
            rowObject.highlight();
        }
    }

    function revealAnchor(anchorKey) {
        if (!anchorKey || anchorKey.length === 0) {
            return;
        }
        const lower = anchorKey.toLowerCase();
        for (let i = 0; i < registeredAnchors.length; ++i) {
            const entry = registeredAnchors[i];
            if (entry.item && entry.key.toLowerCase() === lower) {
                scrollItemIntoView(entry.item);
                if (typeof entry.item.pulseHighlight === "function") {
                    entry.item.pulseHighlight();
                }
                return;
            }
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: contentColumn.height + root.margin * 2
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        Column {
            id: contentColumn
            readonly property real availableWidth: Math.max(0, flick.width - root.margin * 2)
            x: root.margin
            y: root.margin
            width: Math.min(availableWidth, 920)
            spacing: 10
        }

        C.ScrollBar.vertical: C.ScrollBar {}
    }
}
