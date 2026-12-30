// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QColor>
#include <QIcon>
#include <QImage>
#include <QQuickImageProvider>
#include <QString>

namespace MenuIcons {

enum class Glyph {
    None,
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
    More,
};

QIcon Make(Glyph glyph);
QImage Render(Glyph glyph, const QColor& color, int size, qreal dpr);
QImage RenderMode(int mode, const QColor& color, int size, qreal dpr);
QImage RenderBackgroundKind(int kind, const QColor& color, int size, qreal dpr);
QImage RenderAction(const QString& name, const QColor& color, int size, qreal dpr);

class GlyphProvider final : public QQuickImageProvider {
public:
    GlyphProvider();

    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override;
};

}
