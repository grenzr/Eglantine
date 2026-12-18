// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QPointer>
#include <QString>
#include <QWidget>

class GameOverlaySurface;
class QPainter;

class ShaderStatusOverlay final : public QWidget {
public:
    explicit ShaderStatusOverlay(QWidget* render_window);
    ~ShaderStatusOverlay() override;

    void SetStatus(const QString& text, const QRect& performance_geometry = {});

protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void Paint(QPainter& painter, const QSize& panel_size) const;

    QWidget* const render_window;
    const bool embedded;
    QPointer<GameOverlaySurface> surface;
    QString text;
};
