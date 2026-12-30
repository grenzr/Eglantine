// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    spacing: theme.contentPadding

    SettingsCard {
        visible: page.extensionRows.length > 0
        title: qsTr("Vulkan Extensions")

        SettingsRows { model: page.extensionRows }
    }

    SettingsCard {
        visible: page.unswizzleRows.length > 0
        title: qsTr("GPU Unswizzle")
        subtitle: qsTr("Compute-assisted BCn 3D texture decoding. Disable if you hit driver timeouts or glitches.")

        SettingsRows { model: page.unswizzleRows }
    }

    SettingsCard {
        visible: page.hackRows.length > 0
        title: qsTr("Hacks")
        subtitle: qsTr("Changing these options from their defaults may cause instability or visual issues.")

        SettingsRows { model: page.hackRows }
    }

    Item {
        width: 1
        height: 12
    }
}
