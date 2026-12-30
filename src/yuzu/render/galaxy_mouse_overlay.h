// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QPointer>
#include <QString>
#include <QWidget>

class GameOverlaySurface;
class QPainter;
class QTimer;

class GalaxyMouseOverlay final : public QWidget {
public:
    explicit GalaxyMouseOverlay(QWidget* render_window);
    ~GalaxyMouseOverlay() override;

    void RefreshOverlay();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void Paint(QPainter& painter, const QSize& panel_size) const;

    QWidget* const render_window;
    const bool embedded;
    QPointer<GameOverlaySurface> surface;
    QTimer* refresh_timer{};
    QString toast_text;
    QString telemetry_text;
};
