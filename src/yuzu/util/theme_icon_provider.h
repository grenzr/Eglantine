// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QImage>
#include <QQuickImageProvider>

class QWidget;

class ThemeIconProvider final : public QQuickImageProvider {
public:
    explicit ThemeIconProvider(QWidget* window);

    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override;

private:
    QWidget* window_;
};
