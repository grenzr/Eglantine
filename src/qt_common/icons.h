// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

namespace QtCommon::Icons {

/// Returns a bundled Lucide glyph (:/ui/icons) tinted with the palette's text colour.
QIcon Get(const QString& name);

/// Returns a bundled Lucide glyph tinted with a fixed colour.
QIcon Get(const QString& name, const QColor& color);

/// Renders a glyph at @p size logical pixels. An invalid colour uses the palette's text colour.
QPixmap Pixmap(const QString& name, int size, const QColor& color = {});

} // namespace QtCommon::Icons
