// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Rectangle {
    required property bool focused
    property bool highlighted: focused
    radius: theme.controlRadius
    color: enabled ? theme.base : theme.window
    border.width: focused ? theme.focusWidth : 1
    border.color: enabled && highlighted ? theme.highlight : theme.border
}
