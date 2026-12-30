// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

QtObject {
    function mix(a, b, t) {
        return Qt.rgba(a.r * (1 - t) + b.r * t, a.g * (1 - t) + b.g * t,
                       a.b * (1 - t) + b.b * t, a.a * (1 - t) + b.a * t);
    }

    function withAlpha(c, alpha) {
        return Qt.rgba(c.r, c.g, c.b, alpha);
    }
    readonly property color text: theme.text
    readonly property color baseCard: theme.libraryCard
    readonly property color card: theme.libraryCard
    readonly property color hover: theme.libraryHover
    readonly property color selected: theme.librarySelected
    readonly property color selectedUnfocused: theme.libraryUnfocused
    readonly property color muted: theme.librarySecondary
    readonly property color divider: withAlpha(mix(baseCard, theme.text, 0.16), 1)
    readonly property color pill: theme.librarySelected
    readonly property color mutedWindowText: theme.muted
}
