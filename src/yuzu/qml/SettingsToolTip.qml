// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.Popup {
    id: root

    property string text: ""
    property bool active: false
    property int delay: 500
    property Item anchorItem: null
    property Item host: null

    parent: host
    closePolicy: C.Popup.CloseOnEscape
    padding: 8
    width: Math.min(380, parent ? Math.max(160, parent.width - 16) : 380)
    height: tipText.implicitHeight + 16

    background: Rectangle {
        radius: 6
        color: theme.window
        border.width: 1
        border.color: theme.mid
    }

    contentItem: Text {
        id: tipText
        width: root.availableWidth
        text: root.text
        textFormat: root.text.indexOf("<") >= 0 ? Text.RichText : Text.PlainText
        color: theme.text
        font.pixelSize: theme.fontSize
        wrapMode: Text.WordWrap
    }

    Timer {
        id: timer
        interval: root.delay
        repeat: false
        onTriggered: {
            if (root.active && root.text.length > 0) {
                root.showTip();
            }
        }
    }

    onActiveChanged: {
        if (active) {
            timer.restart();
        } else {
            timer.stop();
            close();
        }
    }

    onTextChanged: {
        if (active) {
            timer.restart();
        }
    }

    function showTip() {
        if (anchorItem && parent) {
            const pos = anchorItem.mapToItem(parent, 0, anchorItem.height + 2);
            x = Math.max(8, Math.min(pos.x, Math.max(8, parent.width - width - 8)));
            y = Math.max(8, Math.min(pos.y, Math.max(8, parent.height - height - 8)));
        } else if (anchorItem) {
            x = 8;
            y = anchorItem.height + 2;
        } else {
            x = 8;
            y = 8;
        }
        open();
    }
}
