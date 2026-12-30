// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/render/galaxy_mouse_overlay.h"

#include <algorithm>

#include <QFontDatabase>
#include <QGuiApplication>
#include <QPainter>
#include <QStringList>
#include <QTimer>

#include "common/galaxy_mouse.h"
#include "yuzu/render/game_overlay_surface.h"

namespace {
constexpr int Margin = 12;
constexpr int PaddingX = 10;
constexpr int PaddingY = 6;
}

GalaxyMouseOverlay::GalaxyMouseOverlay(QWidget* render_window_)
    : QWidget(render_window_), render_window{render_window_},
      embedded{QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))} {
    if (!embedded) {
        setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                       Qt::WindowTransparentForInput);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    auto f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    f.setPixelSize(12);
    setFont(f);
    refresh_timer = new QTimer(this);
    connect(refresh_timer, &QTimer::timeout, this, &GalaxyMouseOverlay::RefreshOverlay);
    refresh_timer->start(60);
}

GalaxyMouseOverlay::~GalaxyMouseOverlay() {
    if (refresh_timer != nullptr) {
        refresh_timer->stop();
    }
    delete surface.data();
}

void GalaxyMouseOverlay::RefreshOverlay() {
    auto& g = Common::Input::GalaxyMouseModule::Instance();
    const auto cfg = g.GetConfig();
    const auto snap = g.GetTelemetrySnapshot();
    const QString new_toast =
        snap.active ? QString::fromStdString(g.GetActiveToastText()) : QString{};

    QString new_tel;
    if (snap.active && cfg.show_calibration_overlay) {
        const char* p1_m =
            snap.p1_mode == Common::Input::GalaxyControllerMode::MouseMode ? "MOUSE" : "BTN";
        const char* p2_m =
            snap.p2_mode == Common::Input::GalaxyControllerMode::MouseMode ? "MOUSE" : "BTN";
        const char* rec =
            snap.recenter_stage == Common::Input::GalaxyRecenterStage::Idle
                ? "IDLE"
                : (snap.recenter_stage == Common::Input::GalaxyRecenterStage::SyncHold ? "HOLD_R"
                                                                                     : "SYNC");
        QStringList lines;
        lines << QStringLiteral("GALAXY %1 | P1:%2 P2:%3 | Lock:%4 | Rec:%5")
                     .arg(snap.routing_mode == Common::Input::GalaxyRoutingMode::DualCoop
                              ? QStringLiteral("DUAL")
                          : snap.routing_mode == Common::Input::GalaxyRoutingMode::EitherSwap
                              ? (snap.swap_target == Common::Input::GalaxySwapTarget::Player1
                                     ? QStringLiteral("EITHER->P1")
                                     : QStringLiteral("EITHER->P2"))
                              : QStringLiteral("SINGLE"))
                     .arg(QString::fromLatin1(p1_m))
                     .arg(QString::fromLatin1(p2_m))
                     .arg(snap.gyro_locked ? QStringLiteral("ON") : QStringLiteral("OFF"))
                     .arg(QString::fromLatin1(rec));
        lines << QStringLiteral("Raw(%1,%2) Pose(%3,%4) Edge(%5/%6)")
                     .arg(snap.raw_dx, 0, 'f', 1)
                     .arg(snap.raw_dy, 0, 'f', 1)
                     .arg(static_cast<double>(snap.yaw_deg), 0, 'f', 1)
                     .arg(static_cast<double>(snap.pitch_deg), 0, 'f', 1)
                     .arg(snap.at_edge_x ? QStringLiteral("X") : QStringLiteral("-"))
                     .arg(snap.at_edge_y ? QStringLiteral("Y") : QStringLiteral("-"));
        lines << QStringLiteral("Bat P1L:%1% P1R:%2% P2:%3% | Desk:%4 Drop:%5")
                     .arg(snap.battery[0].connected ? snap.battery[0].percent : 0)
                     .arg(snap.battery[1].connected ? snap.battery[1].percent : 0)
                     .arg(snap.battery[2].connected ? snap.battery[2].percent : 0)
                     .arg(snap.desk_dampened ? QStringLiteral("ON") : QStringLiteral("OFF"))
                     .arg(snap.dropped_pkts);
        lines << QStringLiteral("Vib P1L[%1Hz@%2|%3Hz@%4] P1R[%5Hz@%6|%7Hz@%8] P2[%9Hz@%10|%11Hz@%12]")
                     .arg(static_cast<double>(snap.rumble[0].low_freq), 0, 'f', 0)
                     .arg(static_cast<double>(snap.rumble[0].low_amp), 0, 'f', 2)
                     .arg(static_cast<double>(snap.rumble[0].high_freq), 0, 'f', 0)
                     .arg(static_cast<double>(snap.rumble[0].high_amp), 0, 'f', 2)
                     .arg(static_cast<double>(snap.rumble[1].low_freq), 0, 'f', 0)
                     .arg(static_cast<double>(snap.rumble[1].low_amp), 0, 'f', 2)
                     .arg(static_cast<double>(snap.rumble[1].high_freq), 0, 'f', 0)
                     .arg(static_cast<double>(snap.rumble[1].high_amp), 0, 'f', 2)
                     .arg(static_cast<double>(snap.rumble[2].low_freq), 0, 'f', 0)
                     .arg(static_cast<double>(snap.rumble[2].low_amp), 0, 'f', 2)
                     .arg(static_cast<double>(snap.rumble[2].high_freq), 0, 'f', 0)
                     .arg(static_cast<double>(snap.rumble[2].high_amp), 0, 'f', 2);
        new_tel = lines.join(QLatin1Char{'\n'});
    }

    QWidget* const top = render_window->window();
    QWindow* const parent_window = top->windowHandle();
    if ((new_toast.isEmpty() && new_tel.isEmpty()) || !render_window->isVisible() ||
        top->isMinimized() ||
        (embedded && (!parent_window || !GameOverlaySurface::IsGameSurfaceExposed(*render_window)))) {
        delete surface.data();
        hide();
        return;
    }

    toast_text = new_toast;
    telemetry_text = new_tel;
    QString combined;
    if (!toast_text.isEmpty() && !telemetry_text.isEmpty()) {
        combined = QStringLiteral("%1\n%2").arg(toast_text, telemetry_text);
    } else if (!toast_text.isEmpty()) {
        combined = toast_text;
    } else {
        combined = telemetry_text;
    }
    const QFontMetrics fm(font());
    const QRect bounds = fm.boundingRect(QRect(0, 0, 900, 400), Qt::AlignLeft | Qt::AlignTop, combined);
    resize(bounds.width() + 2 * PaddingX, bounds.height() + 2 * PaddingY);

    const QPoint origin = render_window->mapToGlobal(QPoint{Margin, Margin});
    if (!embedded) {
        move(origin);
        show();
        update();
        return;
    }
    if (surface && surface->parent() != parent_window) {
        delete surface.data();
    }
    if (!surface) {
        surface = new GameOverlaySurface(
            parent_window, [this](QPainter& painter, const QSize& sz) { Paint(painter, sz); });
        surface->setFlag(Qt::WindowDoesNotAcceptFocus);
    }
    surface->setPosition(QPoint{Margin, Margin});
    surface->resize(size());
    surface->show();
    surface->update();
}

void GalaxyMouseOverlay::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    PrepareGameOverlayPaint(painter, size(), false);
    Paint(painter, size());
}

void GalaxyMouseOverlay::Paint(QPainter& painter, const QSize& panel_size) const {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor{10, 12, 16, 212});
    painter.drawRoundedRect(QRect(QPoint(), panel_size), 6, 6);
    painter.setFont(font());
    int y = PaddingY;
    const QFontMetrics fm(font());
    if (!toast_text.isEmpty()) {
        painter.setPen(QColor{125, 211, 252});
        painter.drawText(QRect(PaddingX, y, panel_size.width() - 2 * PaddingX, fm.height()),
                         Qt::AlignLeft | Qt::AlignVCenter, toast_text);
        y += fm.height();
    }
    if (!telemetry_text.isEmpty()) {
        painter.setPen(QColor{236, 238, 242});
        painter.drawText(
            QRect(PaddingX, y, panel_size.width() - 2 * PaddingX, panel_size.height() - y),
            Qt::AlignLeft | Qt::AlignTop, telemetry_text);
    }
}
