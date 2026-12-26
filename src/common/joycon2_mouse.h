// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <mutex>

#include "common/common_types.h"

namespace Common::Input {

enum class MouseHandOverride : int {
    Auto = 0,
    ForceRight = 1,
    ForceLeft = 2,
    SwapLR = 3,
    RightHybrid = 4,
    Off = 5,
};

enum class MouseSource : int {
    AutoPhysicalThenPc = 0,
    PhysicalOnly = 1,
    PcMouseOnly = 2,
    Off = 3,
};

enum class PcMouseCursorMode : int {
    WindowedSync = 0,
    RawLocked = 1,
};

class JoyCon2MouseHub {
public:
    static constexpr std::size_t MaxPorts = 8;
    static constexpr std::size_t Sides = 2;

    struct SensorSnapshot {
        bool connected{false};
        bool on_surface{false};
        s32 delta_x{0};
        s32 delta_y{0};
        u16 quality_mq{0};
        u16 surface_ms{0};
        u32 buttons{0};
        u64 sample_seq{0};
        bool has_abs_pos{false};
        f32 abs_norm_x{0.5f};
        f32 abs_norm_y{0.5f};
    };

    static JoyCon2MouseHub& Instance() noexcept {
        static JoyCon2MouseHub hub;
        return hub;
    }

    void SetConnected(std::size_t port, int side, bool connected) {
        if (port >= MaxPorts || (side != 0 && side != 1)) {
            return;
        }
        std::scoped_lock lk{mutex};
        auto& st = state[port][static_cast<std::size_t>(side)];
        st.connected = connected;
        if (!connected) {
            st.on_surface = false;
            st.pending_dx = 0;
            st.pending_dy = 0;
            st.quality_mq = 0;
            st.surface_ms = 0;
            st.buttons = 0;
        }
    }

    void ReportSample(std::size_t port, int side, s32 dx, s32 dy, u16 quality_mq, u16 surface_ms,
                      bool on_surface, u32 buttons) {
        if (port >= MaxPorts || (side != 0 && side != 1)) {
            return;
        }
        std::scoped_lock lk{mutex};
        auto& st = state[port][static_cast<std::size_t>(side)];
        st.connected = true;
        st.on_surface = on_surface;
        st.quality_mq = quality_mq;
        st.surface_ms = surface_ms;
        if (on_surface) {
            st.pending_dx += dx;
            st.pending_dy += dy;
            last_active_side[port] = side;
        }
        st.buttons = buttons;
        ++st.sample_seq;
    }

    SensorSnapshot Consume(std::size_t port, int side) {
        if (port >= MaxPorts || (side != 0 && side != 1)) {
            return {};
        }
        std::scoped_lock lk{mutex};
        auto& st = state[port][static_cast<std::size_t>(side)];
        SensorSnapshot snap{
            .connected = st.connected,
            .on_surface = st.on_surface,
            .delta_x = st.pending_dx,
            .delta_y = st.pending_dy,
            .quality_mq = st.quality_mq,
            .surface_ms = st.surface_ms,
            .buttons = st.buttons,
            .sample_seq = st.sample_seq,
        };
        st.pending_dx = 0;
        st.pending_dy = 0;
        return snap;
    }

    int GetLastActiveSide(std::size_t port) const {
        if (port >= MaxPorts) {
            return 1;
        }
        std::scoped_lock lk{mutex};
        return last_active_side[port];
    }

    bool HasAnyConnectedSensor(std::size_t port) const {
        if (port >= MaxPorts) {
            return false;
        }
        std::scoped_lock lk{mutex};
        return state[port][0].connected || state[port][1].connected;
    }

    void SetGameWantsMouse(bool wants) noexcept {
        game_wants_mouse.store(wants, std::memory_order_release);
    }

    bool GameWantsMouse() const noexcept {
        return game_wants_mouse.load(std::memory_order_acquire);
    }

    void SetSensorEnabled(bool enabled) noexcept {
        sensor_enabled.store(enabled, std::memory_order_release);
    }

    bool IsSensorEnabled() const noexcept {
        return sensor_enabled.load(std::memory_order_acquire);
    }

    void SetSensitivityPercent(int percent) noexcept {
        sensitivity_percent.store(std::clamp(percent, 1, 1000), std::memory_order_release);
    }

    int GetSensitivityPercent() const noexcept {
        return sensitivity_percent.load(std::memory_order_acquire);
    }

    void SetHandOverride(MouseHandOverride mode) noexcept {
        const int clamped = std::clamp(static_cast<int>(mode), 0, 5);
        hand_override.store(clamped, std::memory_order_release);
    }

    MouseHandOverride GetHandOverride() const noexcept {
        return static_cast<MouseHandOverride>(
            std::clamp(hand_override.load(std::memory_order_acquire), 0, 5));
    }

    void SetMouseSource(MouseSource src) noexcept {
        const int clamped = std::clamp(static_cast<int>(src), 0, 3);
        mouse_source.store(clamped, std::memory_order_release);
        if (src == MouseSource::PhysicalOnly || src == MouseSource::Off) {
            ResetPcState();
        }
    }

    MouseSource GetMouseSource() const noexcept {
        return static_cast<MouseSource>(
            std::clamp(mouse_source.load(std::memory_order_acquire), 0, 3));
    }

    void SetPcCursorMode(PcMouseCursorMode mode) noexcept {
        const int clamped = std::clamp(static_cast<int>(mode), 0, 1);
        pc_cursor_mode.store(clamped, std::memory_order_release);
    }

    PcMouseCursorMode GetPcCursorMode() const noexcept {
        return static_cast<PcMouseCursorMode>(
            std::clamp(pc_cursor_mode.load(std::memory_order_acquire), 0, 1));
    }

    void SetPcClickMappingEnabled(bool enabled) noexcept {
        pc_click_mapping.store(enabled, std::memory_order_release);
        if (!enabled) {
            std::scoped_lock lk{mutex};
            pc_buttons = 0;
        }
    }

    bool IsPcClickMappingEnabled() const noexcept {
        return pc_click_mapping.load(std::memory_order_acquire);
    }

    void SetPcCaptureEnabled(bool enabled) noexcept {
        pc_capture_enabled.store(enabled, std::memory_order_release);
        if (!enabled) {
            ResetPcState();
        }
    }

    bool IsPcCaptureEnabled() const noexcept {
        return pc_capture_enabled.load(std::memory_order_acquire);
    }

    void SetPcWindowActive(bool active) noexcept {
        pc_window_active.store(active, std::memory_order_release);
        if (!active) {
            std::scoped_lock lk{mutex};
            pc_buttons = 0;
            pc_pending_dx = 0;
            pc_pending_dy = 0;
            pc_wasd_mask.store(0u, std::memory_order_release);
        }
    }

    bool IsPcWindowActive() const noexcept {
        return pc_window_active.load(std::memory_order_acquire);
    }

    void ResetPcState() noexcept {
        std::scoped_lock lk{mutex};
        pc_pending_dx = 0;
        pc_pending_dy = 0;
        pc_buttons = 0;
        pc_has_activity = false;
        pc_has_abs_pos = false;
        pc_wasd_mask.store(0u, std::memory_order_release);
    }

    void SetPcWasdEnabled(bool enabled) noexcept {
        pc_wasd_enabled.store(enabled, std::memory_order_release);
        if (!enabled) {
            pc_wasd_mask.store(0u, std::memory_order_release);
        }
    }

    bool IsPcWasdEnabled() const noexcept {
        return pc_wasd_enabled.load(std::memory_order_acquire);
    }

    void SetPcWasdKey(u8 bit, bool pressed) noexcept {
        if (pressed) {
            pc_wasd_mask.fetch_or(bit, std::memory_order_acq_rel);
        } else {
            pc_wasd_mask.fetch_and(static_cast<u8>(~bit), std::memory_order_acq_rel);
        }
    }

    void ClearPcWasdKeys() noexcept {
        pc_wasd_mask.store(0u, std::memory_order_release);
    }

    bool GetPcWasdStick(f32& out_x, f32& out_y) const noexcept {
        out_x = 0.0f;
        out_y = 0.0f;
        if (!IsPcWasdEnabled() || !IsPcWindowActive() || !ShouldUsePcMouse(0)) {
            return false;
        }
        const u8 mask = pc_wasd_mask.load(std::memory_order_acquire);
        if (mask == 0u) {
            return false;
        }
        f32 x = 0.0f;
        f32 y = 0.0f;
        if ((mask & 1u) != 0u) {
            y += 1.0f;
        }
        if ((mask & 2u) != 0u) {
            y -= 1.0f;
        }
        if ((mask & 4u) != 0u) {
            x -= 1.0f;
        }
        if ((mask & 8u) != 0u) {
            x += 1.0f;
        }
        const f32 len = std::sqrt(x * x + y * y);
        if (len <= 0.0f) {
            return false;
        }
        if (len > 1.0f) {
            const f32 inv = 1.0f / len;
            x *= inv;
            y *= inv;
        }
        out_x = x;
        out_y = y;
        return true;
    }

    bool HasAnyOnSurfaceSensor(std::size_t port) const {
        if (port >= MaxPorts) {
            return false;
        }
        std::scoped_lock lk{mutex};
        return (state[port][0].connected && state[port][0].on_surface) ||
               (state[port][1].connected && state[port][1].on_surface);
    }

    bool ShouldUsePcMouse(std::size_t port) const noexcept {
        const auto src = GetMouseSource();
        if (src == MouseSource::Off || src == MouseSource::PhysicalOnly) {
            return false;
        }
        if (GetHandOverride() == MouseHandOverride::Off) {
            return false;
        }
        if (!IsPcCaptureEnabled()) {
            return false;
        }
        if (src == MouseSource::PcMouseOnly) {
            return true;
        }
        return !HasAnyConnectedSensor(port);
    }

    bool ShouldAcceptPcInput() const noexcept {
        if (!GameWantsMouse()) {
            return false;
        }
        return ShouldUsePcMouse(0);
    }

    void ReportPcDelta(s32 dx, s32 dy, u32 buttons, bool window_active = true) {
        if (!ShouldUsePcMouse(0)) {
            return;
        }
        pc_window_active.store(window_active, std::memory_order_release);
        const u32 effective_buttons = IsPcClickMappingEnabled() ? buttons : 0u;
        std::scoped_lock lk{mutex};
        pc_pending_dx += dx;
        pc_pending_dy += dy;
        pc_buttons = effective_buttons;
        if (dx != 0 || dy != 0 || effective_buttons != 0u) {
            pc_has_activity = true;
        }
        ++pc_sample_seq;
    }

    void ReportPcPosition(f32 norm_x, f32 norm_y, s32 dx, s32 dy, u32 buttons,
                          bool window_active = true) {
        if (!ShouldUsePcMouse(0)) {
            return;
        }
        pc_window_active.store(window_active, std::memory_order_release);
        const u32 effective_buttons = IsPcClickMappingEnabled() ? buttons : 0u;
        std::scoped_lock lk{mutex};
        pc_abs_norm_x = std::clamp(norm_x, 0.0f, 1.0f);
        pc_abs_norm_y = std::clamp(norm_y, 0.0f, 1.0f);
        pc_has_abs_pos = true;
        pc_pending_dx += dx;
        pc_pending_dy += dy;
        pc_buttons = effective_buttons;
        if (dx != 0 || dy != 0 || effective_buttons != 0u || window_active) {
            pc_has_activity = true;
        }
        ++pc_sample_seq;
    }

    SensorSnapshot ConsumePcSnapshot() {
        std::scoped_lock lk{mutex};
        const bool win_active = pc_window_active.load(std::memory_order_acquire);
        const bool pc_only = GetMouseSource() == MouseSource::PcMouseOnly;
        const bool active = win_active && (pc_only || pc_has_activity);
        const u32 effective_buttons =
            (active && IsPcClickMappingEnabled()) ? pc_buttons : 0u;
        SensorSnapshot snap{
            .connected = true,
            .on_surface = active,
            .delta_x = active ? pc_pending_dx : 0,
            .delta_y = active ? pc_pending_dy : 0,
            .quality_mq = active ? static_cast<u16>(128u) : static_cast<u16>(0u),
            .surface_ms = active ? static_cast<u16>(120u) : static_cast<u16>(0u),
            .buttons = effective_buttons,
            .sample_seq = pc_sample_seq,
            .has_abs_pos = active && pc_has_abs_pos,
            .abs_norm_x = pc_abs_norm_x,
            .abs_norm_y = pc_abs_norm_y,
        };
        pc_pending_dx = 0;
        pc_pending_dy = 0;
        return snap;
    }

    u32 GetPcButtons() const {
        if (!ShouldUsePcMouse(0) || !IsPcClickMappingEnabled() || !IsPcWindowActive()) {
            return 0u;
        }
        std::scoped_lock lk{mutex};
        return pc_buttons;
    }

    static bool ResolvePcRoutedSnaps(const SensorSnapshot& pc_snap, MouseHandOverride mode,
                                     std::array<SensorSnapshot, 2>& out_slots,
                                     std::size_t& out_merged_side) noexcept {
        out_slots = {};
        out_merged_side = 1;
        switch (mode) {
        case MouseHandOverride::Off:
            return false;
        case MouseHandOverride::ForceLeft:
            out_slots[0] = pc_snap;
            out_slots[1] = pc_snap;
            out_merged_side = 0;
            return true;
        case MouseHandOverride::SwapLR:
            out_slots[0] = pc_snap;
            out_slots[1] = {};
            out_merged_side = 0;
            return true;
        case MouseHandOverride::ForceRight:
        case MouseHandOverride::RightHybrid:
        case MouseHandOverride::Auto:
        default:
            out_slots[0] = pc_snap;
            out_slots[1] = pc_snap;
            out_merged_side = 1;
            return true;
        }
    }

    static bool ResolveRoutedSnaps(const std::array<SensorSnapshot, 2>& raw,
                                   MouseHandOverride mode, int last_active_side,
                                   std::array<SensorSnapshot, 2>& out_slots,
                                   std::size_t& out_merged_side) noexcept {
        out_slots = {};
        out_merged_side = 1;
        switch (mode) {
        case MouseHandOverride::Off:
            return false;
        case MouseHandOverride::ForceRight:
            if (!raw[1].connected) {
                return false;
            }
            out_slots[0] = raw[1];
            out_slots[1] = raw[1];
            out_merged_side = 1;
            return true;
        case MouseHandOverride::ForceLeft:
            if (!raw[0].connected) {
                return false;
            }
            out_slots[0] = raw[0];
            out_slots[1] = raw[0];
            out_merged_side = 0;
            return true;
        case MouseHandOverride::SwapLR:
            out_slots[0] = raw[1];
            out_slots[1] = raw[0];
            if (!out_slots[0].connected && !out_slots[1].connected) {
                return false;
            }
            out_merged_side = (last_active_side == 1 && out_slots[0].connected)
                                  ? 0
                                  : (out_slots[1].connected ? 1 : 0);
            return true;
        case MouseHandOverride::RightHybrid:
            if (!raw[1].connected) {
                return false;
            }
            out_slots[0] = {};
            out_slots[1] = raw[1];
            out_merged_side = 1;
            return true;
        case MouseHandOverride::Auto:
        default:
            out_slots = raw;
            if (!out_slots[0].connected && !out_slots[1].connected) {
                return false;
            }
            out_merged_side = (last_active_side == 0 && out_slots[0].connected)
                                  ? 0
                                  : (out_slots[1].connected ? 1 : 0);
            return true;
        }
    }

private:
    struct InternalState {
        bool connected{false};
        bool on_surface{false};
        s32 pending_dx{0};
        s32 pending_dy{0};
        u16 quality_mq{0};
        u16 surface_ms{0};
        u32 buttons{0};
        u64 sample_seq{0};
    };

    mutable std::mutex mutex;
    std::array<std::array<InternalState, Sides>, MaxPorts> state{};
    std::array<int, MaxPorts> last_active_side{1, 1, 1, 1, 1, 1, 1, 1};
    s32 pc_pending_dx{0};
    s32 pc_pending_dy{0};
    u32 pc_buttons{0};
    u64 pc_sample_seq{0};
    bool pc_has_activity{false};
    bool pc_has_abs_pos{false};
    f32 pc_abs_norm_x{0.5f};
    f32 pc_abs_norm_y{0.5f};
    std::atomic<bool> game_wants_mouse{false};
    std::atomic<bool> sensor_enabled{true};
    std::atomic<int> sensitivity_percent{100};
    std::atomic<int> hand_override{static_cast<int>(MouseHandOverride::Auto)};
    std::atomic<int> mouse_source{static_cast<int>(MouseSource::AutoPhysicalThenPc)};
    std::atomic<int> pc_cursor_mode{static_cast<int>(PcMouseCursorMode::WindowedSync)};
    std::atomic<bool> pc_click_mapping{true};
    std::atomic<bool> pc_capture_enabled{true};
    std::atomic<bool> pc_window_active{false};
    std::atomic<bool> pc_wasd_enabled{false};
    std::atomic<u8> pc_wasd_mask{0u};
};

}
