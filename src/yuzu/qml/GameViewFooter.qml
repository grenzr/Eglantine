// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

MouseArea {
    required property Item hostView

    width: hostView.width
    height: 24
    acceptedButtons: Qt.LeftButton | Qt.RightButton
    onPressed: (mouse) => {
        hostView.forceActiveFocus();
        library.pressedEmpty();
        if (mouse.button === Qt.RightButton) {
            const pos = mapToItem(null, mouse.x, mouse.y);
            library.contextMenu(-1, pos.x, pos.y);
        }
    }
}
