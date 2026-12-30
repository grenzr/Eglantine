// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Rectangle {
    Behavior on color {
        ColorAnimation { duration: theme.hoverDuration; easing.type: Easing.OutCubic }
    }
}
