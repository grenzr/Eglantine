// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

Item {
    id: root

    default property alias content: contentColumn.data
    property alias spacing: contentColumn.spacing
    property int margin: 12
    property var registeredRows: []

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

    function revealSetting(rowObject) {
        for (let i = 0; i < registeredRows.length; ++i) {
            const entry = registeredRows[i];
            if (entry.row !== rowObject || !entry.item) {
                continue;
            }
            const pos = entry.item.mapToItem(contentColumn, 0, 0);
            const maxY = Math.max(0, contentColumn.height - flick.height + margin * 2);
            const targetY = margin + pos.y - Math.min(80, flick.height / 3);
            flick.contentY = Math.max(0, Math.min(maxY, targetY));
            break;
        }
        if (rowObject && rowObject.highlight) {
            rowObject.highlight();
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
            x: root.margin
            y: root.margin
            width: flick.width - root.margin * 2
            spacing: 8
        }

        C.ScrollBar.vertical: C.ScrollBar {}
    }
}
