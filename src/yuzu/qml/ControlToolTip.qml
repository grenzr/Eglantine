// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

HoverHandler {
    id: hover
    required property Item control
    property SettingsToolTip tip: SettingsToolTip {
        host: hover.control.tooltipHost ?? hover.control.parent
        anchorItem: hover.control
        active: hover.hovered && hover.control.toolTip.length > 0
        text: hover.control.toolTip
    }
}
