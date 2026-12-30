// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    spacing: theme.contentPadding

    SettingsCard {
        visible: page.compilationRows.length > 0
        title: qsTr("Compilation")

        SettingsRows { model: page.compilationRows }
    }

    SettingsCard {
        visible: page.cacheRows.length > 0
        title: qsTr("Caches")

        SettingsRows { model: page.cacheRows }
    }

    Item {
        width: 1
        height: 12
    }
}
