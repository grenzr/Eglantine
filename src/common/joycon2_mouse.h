// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

#include "common/common_types.h"
#include "common/vector_math.h"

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

enum class MouseSlotMode : int {
    Disabled = 0,
    NativeJoyCon2 = 1,
    PcMouseOnly = 2,
    HybridController = 3,
};

enum class MouseActivationMode : int {
    AlwaysActive = 0,
    AutoOnMotion = 1,
    Toggle = 2,
};

struct MouseSlotConfig {
    MouseSlotMode mode{MouseSlotMode::NativeJoyCon2};
    std::string device_id;
    std::string device_label;
    int sensitivity_x{100};
    int sensitivity_y{100};
    int rotation_deg{0};
    bool invert_x{false};
    bool invert_y{false};
    MouseActivationMode activation_mode{MouseActivationMode::AlwaysActive};
    int motion_timeout_ms{1000};
    bool spoof_rail_imu{true};
    bool map_pc_buttons{true};

    bool UsesRawPcMouse() const noexcept {
        return mode == MouseSlotMode::PcMouseOnly || mode == MouseSlotMode::HybridController;
    }
};

struct MouseSlotLiveTelemetry {
    bool connected{false};
    bool on_surface{false};
    s32 recent_dx{0};
    s32 recent_dy{0};
    s32 wheel_y{0};
    u32 buttons{0};
    u64 sample_seq{0};
};

class JoyCon2MouseHub {
public:
    static constexpr std::size_t MaxPorts = 8;
    static constexpr std::size_t ConfigurablePlayers = 4;
    static constexpr std::size_t Sides = 2;

    struct SensorSnapshot {
        bool connected{false};
        bool on_surface{false};
        s32 delta_x{0};
        s32 delta_y{0};
        s32 wheel_x{0};
        s32 wheel_y{0};
        u16 quality_mq{0};
        u16 surface_ms{0};
        u32 buttons{0};
        u64 sample_seq{0};
        bool has_abs_pos{false};
        f32 abs_norm_x{0.5f};
        f32 abs_norm_y{0.5f};
        bool from_raw_pc{false};
        bool map_pc_buttons{false};
        bool spoof_rail_imu{false};
    };

    static JoyCon2MouseHub& Instance() noexcept {
        static JoyCon2MouseHub hub;
        return hub;
    }

    static void TransformDelta(s32 raw_dx, s32 raw_dy, const MouseSlotConfig& cfg, f32& accum_x,
                               f32& accum_y, s32& out_dx, s32& out_dy) noexcept {
        f32 x = static_cast<f32>(raw_dx);
        f32 y = static_cast<f32>(raw_dy);
        if (cfg.invert_x) {
            x = -x;
        }
        if (cfg.invert_y) {
            y = -y;
        }
        const int rot = std::clamp(cfg.rotation_deg, -180, 180);
        if (rot == 90) {
            const f32 rx = -y;
            const f32 ry = x;
            x = rx;
            y = ry;
        } else if (rot == -90) {
            const f32 rx = y;
            const f32 ry = -x;
            x = rx;
            y = ry;
        } else if (rot == 180 || rot == -180) {
            x = -x;
            y = -y;
        } else if (rot != 0) {
            constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
            const double rad = static_cast<double>(rot) * kDegToRad;
            const double c = std::cos(rad);
            const double s = std::sin(rad);
            const f32 rx = static_cast<f32>(static_cast<double>(x) * c - static_cast<double>(y) * s);
            const f32 ry = static_cast<f32>(static_cast<double>(x) * s + static_cast<double>(y) * c);
            x = rx;
            y = ry;
        }
        const f32 sx = static_cast<f32>(std::clamp(cfg.sensitivity_x, 1, 1000)) / 100.0f;
        const f32 sy = static_cast<f32>(std::clamp(cfg.sensitivity_y, 1, 1000)) / 100.0f;
        accum_x += x * sx;
        accum_y += y * sy;
        const s32 ix = static_cast<s32>(std::trunc(accum_x));
        const s32 iy = static_cast<s32>(std::trunc(accum_y));
        accum_x -= static_cast<f32>(ix);
        accum_y -= static_cast<f32>(iy);
        out_dx = ix;
        out_dy = iy;
    }

    static bool EvaluateSurfaceActive(const MouseSlotConfig& cfg, bool window_active,
                                      bool capture_enabled, bool toggle_active,
                                      u64 last_motion_us, u64 now_us) noexcept {
        if (!window_active || !capture_enabled) {
            return false;
        }
        switch (cfg.activation_mode) {
        case MouseActivationMode::AlwaysActive:
            return true;
        case MouseActivationMode::AutoOnMotion: {
            if (last_motion_us == 0 || now_us < last_motion_us) {
                return false;
            }
            const u64 timeout_us =
                static_cast<u64>(std::clamp(cfg.motion_timeout_ms, 50, 30000)) * 1000ULL;
            return (now_us - last_motion_us) <= timeout_us;
        }
        case MouseActivationMode::Toggle:
            return toggle_active;
        default:
            return true;
        }
    }

    static void SynthesizeRailDownImu(int side, Common::Vec<f32, 3>& out_accel,
                                      std::array<Common::Vec<f32, 3>, 3>& out_orientation) noexcept {
        if (side == 0) {
            out_accel = {-1.0f, 0.0f, 0.0f};
            out_orientation = {
                Common::Vec<f32, 3>{0.0f, 0.0f, 1.0f},
                Common::Vec<f32, 3>{0.0f, 1.0f, 0.0f},
                Common::Vec<f32, 3>{-1.0f, 0.0f, 0.0f},
            };
        } else {
            out_accel = {1.0f, 0.0f, 0.0f};
            out_orientation = {
                Common::Vec<f32, 3>{0.0f, 0.0f, -1.0f},
                Common::Vec<f32, 3>{0.0f, 1.0f, 0.0f},
                Common::Vec<f32, 3>{1.0f, 0.0f, 0.0f},
            };
        }
    }

    static std::string EscapeConfigField(const std::string& in) {
        std::string out;
        out.reserve(in.size());
        for (unsigned char c : in) {
            if (c == '%' || c == ';' || c == '|' || c == ',' || c == '=' || c == '\n' ||
                c == '\r') {
                char buf[4]{};
                std::snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
        return out;
    }

    static std::string UnescapeConfigField(const std::string& in) {
        std::string out;
        out.reserve(in.size());
        for (std::size_t i = 0; i < in.size(); ++i) {
            if (in[i] == '%' && i + 2 < in.size()) {
                char hex[3]{in[i + 1], in[i + 2], '\0'};
                char* end = nullptr;
                const unsigned long v = std::strtoul(hex, &end, 16);
                if (end == hex + 2) {
                    out.push_back(static_cast<char>(v & 0xffu));
                    i += 2;
                    continue;
                }
            }
            out.push_back(in[i]);
        }
        return out;
    }

    static std::string SerializeSlotConfigs(
        const std::array<std::array<MouseSlotConfig, Sides>, ConfigurablePlayers>& configs) {
        std::string out;
        for (std::size_t p = 0; p < ConfigurablePlayers; ++p) {
            for (std::size_t s = 0; s < Sides; ++s) {
                const auto& c = configs[p][s];
                if (!out.empty()) {
                    out.push_back(';');
                }
                out += std::to_string(p) + "," + std::to_string(s) + "," +
                       std::to_string(static_cast<int>(c.mode)) + "," +
                       EscapeConfigField(c.device_id) + "," + EscapeConfigField(c.device_label) +
                       "," + std::to_string(c.sensitivity_x) + "," +
                       std::to_string(c.sensitivity_y) + "," + std::to_string(c.rotation_deg) +
                       "," + (c.invert_x ? "1" : "0") + "," + (c.invert_y ? "1" : "0") + "," +
                       std::to_string(static_cast<int>(c.activation_mode)) + "," +
                       std::to_string(c.motion_timeout_ms) + "," + (c.spoof_rail_imu ? "1" : "0") +
                       "," + (c.map_pc_buttons ? "1" : "0");
            }
        }
        return out;
    }

    static std::array<std::array<MouseSlotConfig, Sides>, ConfigurablePlayers>
    DeserializeSlotConfigs(const std::string& serialized) {
        std::array<std::array<MouseSlotConfig, Sides>, ConfigurablePlayers> configs{};
        if (serialized.empty()) {
            return configs;
        }
        std::size_t start = 0;
        while (start < serialized.size()) {
            const std::size_t end = serialized.find(';', start);
            const std::string entry = (end == std::string::npos)
                                          ? serialized.substr(start)
                                          : serialized.substr(start, end - start);
            start = (end == std::string::npos) ? serialized.size() : end + 1;
            if (entry.empty()) {
                continue;
            }
            std::vector<std::string> fields;
            std::size_t fstart = 0;
            while (fstart <= entry.size()) {
                const std::size_t fend = entry.find(',', fstart);
                if (fend == std::string::npos) {
                    fields.push_back(entry.substr(fstart));
                    break;
                }
                fields.push_back(entry.substr(fstart, fend - fstart));
                fstart = fend + 1;
            }
            if (fields.size() < 14) {
                continue;
            }
            const int p = std::atoi(fields[0].c_str());
            const int s = std::atoi(fields[1].c_str());
            if (p < 0 || p >= static_cast<int>(ConfigurablePlayers) || s < 0 ||
                s >= static_cast<int>(Sides)) {
                continue;
            }
            auto& c = configs[static_cast<std::size_t>(p)][static_cast<std::size_t>(s)];
            c.mode = static_cast<MouseSlotMode>(std::clamp(std::atoi(fields[2].c_str()), 0, 3));
            c.device_id = UnescapeConfigField(fields[3]);
            c.device_label = UnescapeConfigField(fields[4]);
            c.sensitivity_x = std::clamp(std::atoi(fields[5].c_str()), 1, 1000);
            c.sensitivity_y = std::clamp(std::atoi(fields[6].c_str()), 1, 1000);
            c.rotation_deg = std::clamp(std::atoi(fields[7].c_str()), -180, 180);
            c.invert_x = std::atoi(fields[8].c_str()) != 0;
            c.invert_y = std::atoi(fields[9].c_str()) != 0;
            c.activation_mode =
                static_cast<MouseActivationMode>(std::clamp(std::atoi(fields[10].c_str()), 0, 2));
            c.motion_timeout_ms = std::clamp(std::atoi(fields[11].c_str()), 50, 30000);
            c.spoof_rail_imu = std::atoi(fields[12].c_str()) != 0;
            c.map_pc_buttons = std::atoi(fields[13].c_str()) != 0;
        }
        return configs;
    }

    void SetSlotConfig(std::size_t port, int side, const MouseSlotConfig& cfg) {
        if (port >= ConfigurablePlayers || (side != 0 && side != 1)) {
            return;
        }
        std::scoped_lock lk{mutex};
        slot_configs[port][static_cast<std::size_t>(side)] = cfg;
        auto& rt = raw_slot_state[port][static_cast<std::size_t>(side)];
        rt.frac_x = 0.0f;
        rt.frac_y = 0.0f;
        if (!cfg.UsesRawPcMouse()) {
            rt.pending_dx = 0;
            rt.pending_dy = 0;
            rt.pending_wheel_x = 0;
            rt.pending_wheel_y = 0;
            rt.buttons = 0;
            rt.last_motion_us = 0;
        }
        RecomputeHasCustomRawSlotsLocked();
    }

    MouseSlotConfig GetSlotConfig(std::size_t port, int side) const {
        if (port >= ConfigurablePlayers || (side != 0 && side != 1)) {
            return {};
        }
        std::scoped_lock lk{mutex};
        return slot_configs[port][static_cast<std::size_t>(side)];
    }

    void SetAllSlotConfigs(
        const std::array<std::array<MouseSlotConfig, Sides>, ConfigurablePlayers>& configs) {
        std::scoped_lock lk{mutex};
        slot_configs = configs;
        for (std::size_t p = 0; p < ConfigurablePlayers; ++p) {
            for (std::size_t s = 0; s < Sides; ++s) {
                auto& rt = raw_slot_state[p][s];
                rt.frac_x = 0.0f;
                rt.frac_y = 0.0f;
                if (!configs[p][s].UsesRawPcMouse()) {
                    rt.pending_dx = 0;
                    rt.pending_dy = 0;
                    rt.pending_wheel_x = 0;
                    rt.pending_wheel_y = 0;
                    rt.last_wheel_y = 0;
                    rt.last_wheel_us = 0;
                    rt.buttons = 0;
                    rt.last_motion_us = 0;
                }
            }
        }
        RecomputeHasCustomRawSlotsLocked();
    }

    void NotifyRawDeviceDisconnected(const std::string& device_id) {
        if (device_id.empty()) {
            return;
        }
        std::scoped_lock lk{mutex};
        for (std::size_t p = 0; p < ConfigurablePlayers; ++p) {
            for (std::size_t s = 0; s < Sides; ++s) {
                const auto& cfg = slot_configs[p][s];
                if (!cfg.UsesRawPcMouse()) {
                    continue;
                }
                if (cfg.device_id.empty() || cfg.device_id == device_id) {
                    auto& rt = raw_slot_state[p][s];
                    rt.connected = false;
                    rt.pending_dx = 0;
                    rt.pending_dy = 0;
                    rt.pending_wheel_x = 0;
                    rt.pending_wheel_y = 0;
                    rt.last_wheel_y = 0;
                    rt.last_wheel_us = 0;
                    rt.buttons = 0;
                }
            }
        }
    }

    std::array<std::array<MouseSlotConfig, Sides>, ConfigurablePlayers> GetAllSlotConfigs() const {
        std::scoped_lock lk{mutex};
        return slot_configs;
    }

    bool HasAnyRawPcMouseSlotConfigured() const noexcept {
        return has_any_raw_pc_slot.load(std::memory_order_acquire);
    }

    bool ShouldLockOsCursor() const noexcept {
        if (!GameWantsMouse() || !IsPcCaptureEnabled() || !IsPcWindowActive()) {
            return false;
        }
        if (HasAnyRawPcMouseSlotConfigured()) {
            return true;
        }
        return ShouldUsePcMouse(0) && GetPcCursorMode() == PcMouseCursorMode::RawLocked;
    }

    void ToggleSlotSurfaceActive(std::size_t port, int side) {
        if (port >= ConfigurablePlayers || (side != 0 && side != 1)) {
            return;
        }
        std::scoped_lock lk{mutex};
        auto& rt = raw_slot_state[port][static_cast<std::size_t>(side)];
        rt.toggle_active = !rt.toggle_active;
    }

    void SetAllRawSlotsSurfaceActive(bool active) {
        std::scoped_lock lk{mutex};
        for (std::size_t p = 0; p < ConfigurablePlayers; ++p) {
            for (std::size_t s = 0; s < Sides; ++s) {
                if (slot_configs[p][s].UsesRawPcMouse()) {
                    raw_slot_state[p][s].toggle_active = active;
                }
            }
        }
    }

    void ToggleAllRawSlotsSurfaceActive() {
        std::scoped_lock lk{mutex};
        bool any_off = false;
        for (std::size_t p = 0; p < ConfigurablePlayers; ++p) {
            for (std::size_t s = 0; s < Sides; ++s) {
                if (slot_configs[p][s].UsesRawPcMouse() && !raw_slot_state[p][s].toggle_active) {
                    any_off = true;
                }
            }
        }
        for (std::size_t p = 0; p < ConfigurablePlayers; ++p) {
            for (std::size_t s = 0; s < Sides; ++s) {
                if (slot_configs[p][s].UsesRawPcMouse()) {
                    raw_slot_state[p][s].toggle_active = any_off;
                }
            }
        }
    }

    void ReportRawMouseInput(const std::string& device_id, s32 raw_dx, s32 raw_dy, s32 wheel_x,
                             s32 wheel_y, u32 buttons, u64 now_us = 0) {
        if (device_id.empty()) {
            return;
        }
        if (now_us == 0) {
            now_us = static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
        }
        const bool moved = (std::abs(raw_dx) + std::abs(raw_dy)) >= 2;
        std::scoped_lock lk{mutex};
        for (std::size_t p = 0; p < ConfigurablePlayers; ++p) {
            for (std::size_t s = 0; s < Sides; ++s) {
                const auto& cfg = slot_configs[p][s];
                if (!cfg.UsesRawPcMouse()) {
                    continue;
                }
                if (!cfg.device_id.empty() && cfg.device_id != device_id) {
                    continue;
                }
                auto& rt = raw_slot_state[p][s];
                s32 tdx = 0;
                s32 tdy = 0;
                TransformDelta(raw_dx, raw_dy, cfg, rt.frac_x, rt.frac_y, tdx, tdy);
                rt.connected = true;
                rt.pending_dx += tdx;
                rt.pending_dy += tdy;
                rt.pending_wheel_x += wheel_x;
                rt.pending_wheel_y += wheel_y;
                if (wheel_y != 0) {
                    rt.last_wheel_y = wheel_y;
                    rt.last_wheel_us = now_us;
                }
                rt.ui_dx += tdx;
                rt.ui_dy += tdy;
                rt.buttons = buttons;
                if (moved || buttons != 0u || wheel_y != 0) {
                    rt.last_motion_us = now_us;
                    last_active_side[p] = static_cast<int>(s);
                }
                ++rt.sample_seq;
            }
        }
    }

    SensorSnapshot ConsumeSlot(std::size_t port, int side, u64 now_us = 0) {
        if (port >= MaxPorts || (side != 0 && side != 1)) {
            return {};
        }
        if (port >= ConfigurablePlayers) {
            return Consume(port, side);
        }
        if (now_us == 0) {
            now_us = static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
        }
        const std::size_t s = static_cast<std::size_t>(side);
        const bool win_active = IsPcWindowActive();
        const bool cap_enabled = IsPcCaptureEnabled();
        std::scoped_lock lk{mutex};
        const auto& cfg = slot_configs[port][s];
        if (cfg.mode == MouseSlotMode::Disabled) {
            state[port][s].pending_dx = 0;
            state[port][s].pending_dy = 0;
            raw_slot_state[port][s].pending_dx = 0;
            raw_slot_state[port][s].pending_dy = 0;
            raw_slot_state[port][s].pending_wheel_x = 0;
            raw_slot_state[port][s].pending_wheel_y = 0;
            return {};
        }
        if (cfg.UsesRawPcMouse()) {
            auto& rt = raw_slot_state[port][s];
            const bool active = EvaluateSurfaceActive(cfg, win_active, cap_enabled,
                                                      rt.toggle_active, rt.last_motion_us, now_us);
            const bool bound_or_any = !cfg.device_id.empty() || rt.connected;
            SensorSnapshot snap{
                .connected = bound_or_any,
                .on_surface = bound_or_any && active,
                .delta_x = active ? rt.pending_dx : 0,
                .delta_y = active ? rt.pending_dy : 0,
                .wheel_x = active ? rt.pending_wheel_x : 0,
                .wheel_y = active ? rt.pending_wheel_y : 0,
                .quality_mq = (bound_or_any && active) ? static_cast<u16>(128u) : static_cast<u16>(0u),
                .surface_ms = (bound_or_any && active) ? static_cast<u16>(120u) : static_cast<u16>(0u),
                .buttons = (active && cfg.map_pc_buttons) ? rt.buttons : 0u,
                .sample_seq = rt.sample_seq,
                .from_raw_pc = true,
                .map_pc_buttons = cfg.map_pc_buttons,
                .spoof_rail_imu = cfg.spoof_rail_imu,
            };
            rt.last_evaluated_active = snap.on_surface;
            rt.pending_dx = 0;
            rt.pending_dy = 0;
            rt.pending_wheel_x = 0;
            rt.pending_wheel_y = 0;
            return snap;
        }
        auto& st = state[port][s];
        SensorSnapshot snap{
            .connected = st.connected,
            .on_surface = st.on_surface,
            .delta_x = st.pending_dx,
            .delta_y = st.pending_dy,
            .quality_mq = st.quality_mq,
            .surface_ms = st.surface_ms,
            .buttons = st.buttons,
            .sample_seq = st.sample_seq,
            .from_raw_pc = false,
            .map_pc_buttons = false,
            .spoof_rail_imu = false,
        };
        st.pending_dx = 0;
        st.pending_dy = 0;
        return snap;
    }

    MouseSlotLiveTelemetry PollSlotTelemetryForUi(std::size_t port, int side, u64 now_us = 0) {
        if (port >= ConfigurablePlayers || (side != 0 && side != 1)) {
            return {};
        }
        if (now_us == 0) {
            now_us = static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
        }
        const std::size_t s = static_cast<std::size_t>(side);
        std::scoped_lock lk{mutex};
        const auto& cfg = slot_configs[port][s];
        if (cfg.UsesRawPcMouse()) {
            auto& rt = raw_slot_state[port][s];
            const bool active =
                EvaluateSurfaceActive(cfg, true, true, rt.toggle_active, rt.last_motion_us, now_us);
            MouseSlotLiveTelemetry t{
                .connected = rt.connected || !cfg.device_id.empty(),
                .on_surface = active,
                .recent_dx = rt.ui_dx,
                .recent_dy = rt.ui_dy,
                .wheel_y = rt.pending_wheel_y,
                .buttons = rt.buttons,
                .sample_seq = rt.sample_seq,
            };
            rt.ui_dx = 0;
            rt.ui_dy = 0;
            return t;
        }
        const auto& st = state[port][s];
        return MouseSlotLiveTelemetry{
            .connected = st.connected,
            .on_surface = st.on_surface,
            .recent_dx = st.pending_dx,
            .recent_dy = st.pending_dy,
            .buttons = st.buttons,
            .sample_seq = st.sample_seq,
        };
    }

    bool ShouldSpoofRailImu(std::size_t port, int side, u64 now_us = 0) const {
        if (port >= ConfigurablePlayers || (side != 0 && side != 1)) {
            return false;
        }
        if (!GameWantsMouse() || !IsPcCaptureEnabled() || !IsPcWindowActive()) {
            return false;
        }
        if (now_us == 0) {
            now_us = static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
        }
        const std::size_t s = static_cast<std::size_t>(side);
        std::scoped_lock lk{mutex};
        const auto& cfg = slot_configs[port][s];
        if (!cfg.UsesRawPcMouse() || !cfg.spoof_rail_imu) {
            return false;
        }
        const auto& rt = raw_slot_state[port][s];
        return EvaluateSurfaceActive(cfg, true, true, rt.toggle_active, rt.last_motion_us, now_us);
    }

    u32 GetRawSlotButtons(std::size_t port, int side, s32* out_wheel_y = nullptr,
                          u64 now_us = 0) const {
        if (out_wheel_y != nullptr) {
            *out_wheel_y = 0;
        }
        if (port >= ConfigurablePlayers || (side != 0 && side != 1)) {
            return 0u;
        }
        if (!IsPcCaptureEnabled() || !IsPcWindowActive()) {
            return 0u;
        }
        if (now_us == 0) {
            now_us = static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
        }
        const std::size_t s = static_cast<std::size_t>(side);
        std::scoped_lock lk{mutex};
        const auto& cfg = slot_configs[port][s];
        if (!cfg.UsesRawPcMouse() || !cfg.map_pc_buttons) {
            return 0u;
        }
        const auto& rt = raw_slot_state[port][s];
        if (!EvaluateSurfaceActive(cfg, true, true, rt.toggle_active, rt.last_motion_us, now_us)) {
            return 0u;
        }
        if (out_wheel_y != nullptr) {
            if (rt.pending_wheel_y != 0) {
                *out_wheel_y = rt.pending_wheel_y;
            } else if (rt.last_wheel_us != 0 && now_us >= rt.last_wheel_us &&
                       (now_us - rt.last_wheel_us) <= 120000ULL) {
                *out_wheel_y = rt.last_wheel_y;
            }
        }
        return rt.buttons;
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
            for (std::size_t p = 0; p < ConfigurablePlayers; ++p) {
                for (std::size_t s = 0; s < Sides; ++s) {
                    raw_slot_state[p][s].pending_dx = 0;
                    raw_slot_state[p][s].pending_dy = 0;
                    raw_slot_state[p][s].pending_wheel_x = 0;
                    raw_slot_state[p][s].pending_wheel_y = 0;
                    raw_slot_state[p][s].last_wheel_y = 0;
                    raw_slot_state[p][s].last_wheel_us = 0;
                    raw_slot_state[p][s].buttons = 0;
                }
            }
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
        for (std::size_t p = 0; p < ConfigurablePlayers; ++p) {
            for (std::size_t s = 0; s < Sides; ++s) {
                raw_slot_state[p][s].pending_dx = 0;
                raw_slot_state[p][s].pending_dy = 0;
                raw_slot_state[p][s].pending_wheel_x = 0;
                raw_slot_state[p][s].pending_wheel_y = 0;
                raw_slot_state[p][s].buttons = 0;
            }
        }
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
        if (!IsPcWasdEnabled() || !IsPcWindowActive() ||
            (!ShouldUsePcMouse(0) && !HasAnyRawPcMouseSlotConfigured())) {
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
        return ShouldUsePcMouse(0) || (IsPcCaptureEnabled() && HasAnyRawPcMouseSlotConfigured());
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
        const u32 effective_buttons = (active && IsPcClickMappingEnabled()) ? pc_buttons : 0u;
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

    static bool ResolveRoutedSnaps(const std::array<SensorSnapshot, 2>& raw, MouseHandOverride mode,
                                   int last_active_side, std::array<SensorSnapshot, 2>& out_slots,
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

    struct RawSlotRuntime {
        bool connected{false};
        bool toggle_active{true};
        bool last_evaluated_active{false};
        s32 pending_dx{0};
        s32 pending_dy{0};
        s32 pending_wheel_x{0};
        s32 pending_wheel_y{0};
        s32 last_wheel_y{0};
        u64 last_wheel_us{0};
        s32 ui_dx{0};
        s32 ui_dy{0};
        f32 frac_x{0.0f};
        f32 frac_y{0.0f};
        u32 buttons{0};
        u64 last_motion_us{0};
        u64 sample_seq{0};
    };

    void RecomputeHasCustomRawSlotsLocked() noexcept {
        bool any = false;
        for (std::size_t p = 0; p < ConfigurablePlayers; ++p) {
            for (std::size_t s = 0; s < Sides; ++s) {
                if (slot_configs[p][s].UsesRawPcMouse()) {
                    any = true;
                    break;
                }
            }
        }
        has_any_raw_pc_slot.store(any, std::memory_order_release);
    }

    mutable std::mutex mutex;
    std::array<std::array<InternalState, Sides>, MaxPorts> state{};
    std::array<std::array<MouseSlotConfig, Sides>, ConfigurablePlayers> slot_configs{};
    std::array<std::array<RawSlotRuntime, Sides>, ConfigurablePlayers> raw_slot_state{};
    std::array<int, MaxPorts> last_active_side{1, 1, 1, 1, 1, 1, 1, 1};
    s32 pc_pending_dx{0};
    s32 pc_pending_dy{0};
    u32 pc_buttons{0};
    u64 pc_sample_seq{0};
    bool pc_has_activity{false};
    bool pc_has_abs_pos{false};
    f32 pc_abs_norm_x{0.5f};
    f32 pc_abs_norm_y{0.5f};
    std::atomic<bool> has_any_raw_pc_slot{false};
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
