// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls.Basic as C

C.TextField {
    id: root

    property string toolTip: ""
    property Item tooltipHost: null

    implicitHeight: theme.controlHeight
    color: enabled ? theme.text : theme.disabledText
    placeholderTextColor: theme.placeholderText
    selectionColor: theme.highlight
    selectedTextColor: theme.highlightedText
    font.pixelSize: theme.fontSize
    selectByMouse: true

    background: FieldBackground { focused: root.activeFocus }

    ControlToolTip { control: root }
}
