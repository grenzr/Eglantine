// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    spacing: theme.contentPadding

    SettingsCard {
        visible: page.deviceRows.length > 0
        title: qsTr("Output & Devices")

        SettingsRows { model: page.deviceRows }
    }

    SettingsCard {
        visible: page.playbackRows.length > 0
        title: qsTr("Volume & Latency")

        SettingsRows { model: page.playbackRows }
    }

    Item {
        width: 1
        height: 12
    }
}
