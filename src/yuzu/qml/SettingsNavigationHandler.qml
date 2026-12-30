// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

TapHandler {
    signal activated()

    onPressedChanged: {
        if (pressed && point.device.type === PointerDevice.Mouse)
            activated();
    }
    onTapped: {
        if (point.device.type !== PointerDevice.Mouse)
            activated();
    }
}
