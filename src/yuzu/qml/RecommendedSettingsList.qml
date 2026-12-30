// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

Rectangle {
    id: root

    implicitWidth: table.implicitWidth + 24
    implicitHeight: table.implicitHeight + 16
    color: theme.window

    RecommendedSettingsTable {
        id: table
        objectName: "recommendedTable"
        x: 12
        y: 8
        width: root.width - 24
        model: recommended
        tooltipHost: root
    }
}
