// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

SettingsCheckBox {
    id: root
    Layout.preferredWidth: metrics.advanceWidth + indicator.width + spacing + theme.smallSpacing

    TextMetrics {
        id: metrics
        text: root.text
        font.pixelSize: theme.fontSize
    }
}
