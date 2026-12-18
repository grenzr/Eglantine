// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QFont>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QWidget>

#include "common/common_types.h"
#include "yuzu/render/perf_overlay_layout.h"
#include "yuzu/render/perf_sampler.h"

namespace Core {
struct PerfStatsResults;
class System;
}

class QImage;
class QPainter;
class QWindow;
class PerformanceOverlaySurface;

/// The corner the panel starts in; dragging it overrides this until the setting changes.
enum class PerfOverlayPosition : u8 {
    TopLeft = 0,
    TopRight = 1,
    BottomLeft = 2,
    BottomRight = 3,
};

/// What the panel shows besides frame pacing and host load.
struct PerfOverlayOptions {
    /// Item order and visibility, as serialized by SerializePerfOverlayLayout.
    std::string layout = std::string{PerfOverlayDefaultLayout};
    /// The corner the panel starts in.
    PerfOverlayPosition position = PerfOverlayPosition::TopLeft;
};

/// Frame pacing, host GPU load and host thread load over the running game. Frame times come
/// from PerfStats; threads and GPU load from a PerfSampler while the overlay is shown.
class PerformanceOverlay : public QWidget {
    Q_OBJECT

public:
    using OptionsProvider = std::function<PerfOverlayOptions()>;

    /// On Wayland, where a top-level window cannot place itself, the overlay is drawn in a child
    /// window of the top-level holding `render_window` (a subsurface over the game) instead of
    /// a tool window that follows the main window.
    explicit PerformanceOverlay(Core::System& system, QWidget* parent = nullptr,
                                QWidget* render_window = nullptr);
    ~PerformanceOverlay() override;

    void setVisible(bool visible) override;
    void resetPosition();
    QRect VisibleGeometry() const;
    void updateStats(const Core::PerfStatsResults& results);
    /// Render the built-in panel without creating a visible Qt window.
    QImage RenderImage(const Core::PerfStatsResults& results);

    void SetOptions(PerfOverlayOptions options);
    /// Reads the options again on every tick, so UI settings apply while the panel is shown.
    void SetOptionsProvider(OptionsProvider provider);

    /// Draws the panel; shared by the widget and the Wayland child window.
    void Paint(QPainter& p, const QSize& size);
    void DragStart(const QPoint& local);
    void DragMove(const QPoint& local, const QPoint& global);

protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    struct FrameStats {
        bool valid = false;
        double fps = 0.0;
        double avg_ms = 0.0;
        double max_ms = 0.0;
        double median_ms = 0.0;
        double low1_fps = 0.0;
        double low01_fps = 0.0;
        int hitches = 0;
    };

    void Tick();
    void SetActive(bool active);
    /// Wayland: keeps the child window on the render window's top-level at m_offset.
    void PlaceSurface();
    /// Whether the game's render surface is on screen (so a new subsurface goes above it).
    bool RenderSurfaceShown() const;
    QString Limiter() const;
    /// The limiter verdict wrapped to `width`.
    QStringList LimiterLines(int width) const;
    /// Thread rows to draw, and how many busy ones did not fit.
    std::vector<PerfThreadGroup> ShownThreads(int& hidden) const;
    int ThreadColumns(size_t rows) const;
    /// Whether there is data for each optional line.
    bool HasCpuSpec() const;
    bool HasGpuSpec() const;
    bool HasTemps() const;
    /// The space reserved for an item, whether or not it is enabled.
    int SectionHeight(PerfOverlayItem item, bool reserve_missing = false) const;
    int ContentHeight(bool reserve_missing = false) const;
    /// Keeps the panel and its Wayland surface the size of the enabled content.
    void SyncPanelSize();
    /// The offset of the selected corner from the reference window.
    QPoint CornerOffset() const;
    /// Moves the panel to the selected corner, unless the user dragged it there.
    void UpdatePosition();

    Core::System& m_system;
    bool m_embedded = false;
    QPointer<QWidget> m_renderWindow;
    QPointer<PerformanceOverlaySurface> m_surface;
    bool m_surface_wanted = false;
    QPoint m_offset{25, 75};
    QPoint m_drag_start_pos;

    QTimer m_timer;
    std::unique_ptr<PerfSampler> m_sampler;

    QString m_title;
    QFont m_font;
    QFont m_bold;
    QFont m_big;

    PerfOverlayOptions m_options;
    OptionsProvider m_options_provider;
    std::vector<PerfOverlayEntry> m_layout;
    QString m_gpu_name;
    int m_panel_height = 0;
    PerfOverlayPosition m_position = PerfOverlayPosition::TopLeft;
    bool m_dragged = false;

    // Refreshed every tick
    std::vector<double> m_graph_ms; ///< the last 300 frame intervals
    FrameStats m_frames;
    PerfHostSnapshot m_host;
    std::optional<u64> m_vram_used;
    u64 m_vram_total = 0;
    std::optional<double> m_speed;
    QString m_limiter;

signals:
    void closed();
};
