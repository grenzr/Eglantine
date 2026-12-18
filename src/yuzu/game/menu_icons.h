// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QIcon>

namespace MenuIcons {

/// Glyphs for the game list's context menus. They are painted in the application palette's ink
/// (and its highlighted ink while their row is selected) rather than taken from the icon theme, so
/// they read the same on every theme and on both light and dark palettes.
enum class Glyph {
    StarOutline,
    StarFilled,
    Play,
    Configure,
    Folder,
    SaveData,
    ModData,
    PipelineCache,
    Sparkles,
    Trash,
    Clock,
    Dump,
    Verify,
    Copy,
    Convert,
    Shortcut,
    Pencil,
    Info,
    Archive,
};

QIcon Make(Glyph glyph);

} // namespace MenuIcons
