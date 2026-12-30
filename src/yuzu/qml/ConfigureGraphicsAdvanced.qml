// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

SettingsPage {
    spacing: theme.contentPadding

    SettingsCard {
        visible: page.accuracyRows.length > 0
        title: qsTr("Accuracy & Synchronization")

        SettingsRows { model: page.accuracyRows }
    }

    SettingsCard {
        visible: page.textureRows.length > 0
        title: qsTr("Textures & Filtering")

        SettingsRows { model: page.textureRows }
    }

    SettingsCard {
        visible: page.videoRows.length > 0
        title: qsTr("Video & Frame Pacing")

        SettingsRows { model: page.videoRows }
    }

    SettingsCard {
        visible: page.vramRows.length > 0
        title: qsTr("VRAM & Compatibility")

        SettingsRows { model: page.vramRows }
    }

    Item {
        width: 1
        height: 12
    }
}
