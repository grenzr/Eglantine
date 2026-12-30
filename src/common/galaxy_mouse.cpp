// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/galaxy_mouse.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "common/joycon2_mouse.h"

namespace Common::Input {
namespace {

constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
constexpr double kTwoPi = 6.28318530717958647692;
constexpr u64 kWheelPulseUs = 70'000ULL;
constexpr u64 kPeakHoldUs = 40'000ULL;
constexpr f32 kMaxSoftAmp = 1.0f;
constexpr f32 kLiftAccelClampG = 1.8f;

std::string EscapeField(const std::string& in) {
    return JoyCon2MouseHub::EscapeConfigField(in);
}

std::string UnescapeField(const std::string& in) {
    return JoyCon2MouseHub::UnescapeConfigField(in);
}

bool SameMatrixFinite(const std::array<Common::Vec<f32, 3>, 3>& m) noexcept {
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            if (!std::isfinite(m[r][c])) {
                return false;
            }
        }
    }
    return true;
}

std::string FormatFloat(f32 v) {
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(v));
    return std::string(buf);
}

f32 SoftLimitUnit(f32 x) noexcept {
    if (!std::isfinite(x) || x <= 0.0f) {
        return 0.0f;
    }
    if (x <= 0.85f) {
        return x;
    }
    const f32 excess = x - 0.85f;
    return std::min(kMaxSoftAmp, 0.85f + 0.15f * std::tanh(excess / 0.15f));
}

}

GalaxyQuat GalaxyQuat::Normalized() const noexcept {
    const double n = std::sqrt(static_cast<double>(w) * w + static_cast<double>(x) * x +
                               static_cast<double>(y) * y + static_cast<double>(z) * z);
    if (!std::isfinite(n) || n < 1e-8) {
        return {1.0f, 0.0f, 0.0f, 0.0f};
    }
    const double inv = 1.0 / n;
    return {static_cast<f32>(w * inv), static_cast<f32>(x * inv), static_cast<f32>(y * inv),
            static_cast<f32>(z * inv)};
}

GalaxyQuat GalaxyQuat::FromYawPitchRoll(f32 yaw_rad, f32 pitch_rad, f32 roll_rad) noexcept {
    const double hy = static_cast<double>(yaw_rad) * 0.5;
    const double hp = static_cast<double>(pitch_rad) * 0.5;
    const double hr = static_cast<double>(roll_rad) * 0.5;
    const double cy = std::cos(hy);
    const double sy = std::sin(hy);
    const double cp = std::cos(hp);
    const double sp = std::sin(hp);
    const double cr = std::cos(hr);
    const double sr = std::sin(hr);
    return GalaxyQuat{
        static_cast<f32>(cr * cp * cy + sr * sp * sy),
        static_cast<f32>(cr * sp * cy + sr * cp * sy),
        static_cast<f32>(sr * cp * cy - cr * sp * sy),
        static_cast<f32>(cr * cp * sy - sr * sp * cy),
    }
        .Normalized();
}

GalaxyQuat GalaxyQuat::FromOrientationMatrix(
    const std::array<Common::Vec<f32, 3>, 3>& m) noexcept {
    if (!SameMatrixFinite(m)) {
        return {1.0f, 0.0f, 0.0f, 0.0f};
    }
    const double trace = static_cast<double>(m[0][0]) + m[1][1] + m[2][2];
    GalaxyQuat q{};
    if (trace > 0.0) {
        const double s = std::sqrt(trace + 1.0) * 2.0;
        q.w = static_cast<f32>(0.25 * s);
        q.x = static_cast<f32>((m[2][1] - m[1][2]) / s);
        q.y = static_cast<f32>((m[0][2] - m[2][0]) / s);
        q.z = static_cast<f32>((m[1][0] - m[0][1]) / s);
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        const double s = std::sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2.0;
        q.w = static_cast<f32>((m[2][1] - m[1][2]) / s);
        q.x = static_cast<f32>(0.25 * s);
        q.y = static_cast<f32>((m[0][1] + m[1][0]) / s);
        q.z = static_cast<f32>((m[0][2] + m[2][0]) / s);
    } else if (m[1][1] > m[2][2]) {
        const double s = std::sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2.0;
        q.w = static_cast<f32>((m[0][2] - m[2][0]) / s);
        q.x = static_cast<f32>((m[0][1] + m[1][0]) / s);
        q.y = static_cast<f32>(0.25 * s);
        q.z = static_cast<f32>((m[1][2] + m[2][1]) / s);
    } else {
        const double s = std::sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2.0;
        q.w = static_cast<f32>((m[1][0] - m[0][1]) / s);
        q.x = static_cast<f32>((m[0][2] + m[2][0]) / s);
        q.y = static_cast<f32>((m[1][2] + m[2][1]) / s);
        q.z = static_cast<f32>(0.25 * s);
    }
    return q.Normalized();
}

std::array<Common::Vec<f32, 3>, 3> GalaxyQuat::ToOrientationMatrix() const noexcept {
    const GalaxyQuat q = Normalized();
    const double xx = static_cast<double>(q.x) * q.x;
    const double yy = static_cast<double>(q.y) * q.y;
    const double zz = static_cast<double>(q.z) * q.z;
    const double xy = static_cast<double>(q.x) * q.y;
    const double xz = static_cast<double>(q.x) * q.z;
    const double yz = static_cast<double>(q.y) * q.z;
    const double wx = static_cast<double>(q.w) * q.x;
    const double wy = static_cast<double>(q.w) * q.y;
    const double wz = static_cast<double>(q.w) * q.z;

    return {
        Common::Vec<f32, 3>{static_cast<f32>(1.0 - 2.0 * (yy + zz)),
                            static_cast<f32>(2.0 * (xy - wz)), static_cast<f32>(2.0 * (xz + wy))},
        Common::Vec<f32, 3>{static_cast<f32>(2.0 * (xy + wz)),
                            static_cast<f32>(1.0 - 2.0 * (xx + zz)),
                            static_cast<f32>(2.0 * (yz - wx))},
        Common::Vec<f32, 3>{static_cast<f32>(2.0 * (xz - wy)), static_cast<f32>(2.0 * (yz + wx)),
                            static_cast<f32>(1.0 - 2.0 * (xx + yy))},
    };
}

GalaxyQuat GalaxyQuat::Slerp(const GalaxyQuat& a_, const GalaxyQuat& b_, f32 t) noexcept {
    const GalaxyQuat a = a_.Normalized();
    GalaxyQuat b = b_.Normalized();
    const f32 alpha = std::clamp(t, 0.0f, 1.0f);
    double dot = static_cast<double>(a.w) * b.w + static_cast<double>(a.x) * b.x +
                 static_cast<double>(a.y) * b.y + static_cast<double>(a.z) * b.z;
    if (dot < 0.0) {
        dot = -dot;
        b.w = -b.w;
        b.x = -b.x;
        b.y = -b.y;
        b.z = -b.z;
    }
    if (dot > 0.9995) {
        return GalaxyQuat{
            a.w + alpha * (b.w - a.w),
            a.x + alpha * (b.x - a.x),
            a.y + alpha * (b.y - a.y),
            a.z + alpha * (b.z - a.z),
        }
            .Normalized();
    }
    const double theta0 = std::acos(std::clamp(dot, -1.0, 1.0));
    const double theta = theta0 * static_cast<double>(alpha);
    const double sin_theta = std::sin(theta);
    const double sin_theta0 = std::sin(theta0);
    const double s0 = std::cos(theta) - dot * sin_theta / sin_theta0;
    const double s1 = sin_theta / sin_theta0;
    return GalaxyQuat{
        static_cast<f32>(s0 * a.w + s1 * b.w),
        static_cast<f32>(s0 * a.x + s1 * b.x),
        static_cast<f32>(s0 * a.y + s1 * b.y),
        static_cast<f32>(s0 * a.z + s1 * b.z),
    }
        .Normalized();
}

Common::Vec<f32, 3> GalaxyQuat::AngularVelocityBetween(const GalaxyQuat& from_,
                                                       const GalaxyQuat& to_, f32 dt_s) noexcept {
    if (!std::isfinite(dt_s) || dt_s < 1e-5f) {
        return {0.0f, 0.0f, 0.0f};
    }
    const GalaxyQuat a = from_.Normalized();
    const GalaxyQuat b = to_.Normalized();
    GalaxyQuat dq{
        b.w * a.w + b.x * a.x + b.y * a.y + b.z * a.z,
        b.x * a.w - b.w * a.x - b.z * a.y + b.y * a.z,
        b.y * a.w + b.z * a.x - b.w * a.y - b.x * a.z,
        b.z * a.w - b.y * a.x + b.x * a.y - b.w * a.z,
    };
    dq = dq.Normalized();
    if (dq.w < 0.0f) {
        dq.w = -dq.w;
        dq.x = -dq.x;
        dq.y = -dq.y;
        dq.z = -dq.z;
    }
    const double vnorm = std::sqrt(static_cast<double>(dq.x) * dq.x +
                                   static_cast<double>(dq.y) * dq.y +
                                   static_cast<double>(dq.z) * dq.z);
    if (vnorm < 1e-7) {
        return {0.0f, 0.0f, 0.0f};
    }
    const double angle = 2.0 * std::atan2(vnorm, std::clamp(static_cast<double>(dq.w), 0.0, 1.0));
    const double rev_per_s = (angle / kTwoPi) / static_cast<double>(dt_s);
    const double scale = rev_per_s / vnorm;
    return {static_cast<f32>(dq.x * scale), static_cast<f32>(dq.y * scale),
            static_cast<f32>(dq.z * scale)};
}

std::string GalaxyMouseConfig::Serialize() const {
    auto add = [](std::string& out, const std::string& k, const std::string& v) {
        if (!out.empty()) {
            out.push_back(';');
        }
        out += k + "=" + EscapeField(v);
    };
    std::string out;
    add(out, "routing", std::to_string(static_cast<int>(routing_mode)));
    add(out, "p1_dev", p1_mouse_device_id);
    add(out, "p1_lbl", p1_mouse_device_label);
    add(out, "p2_dev", p2_mouse_device_id);
    add(out, "p2_lbl", p2_mouse_device_label);
    add(out, "p2_sens", std::to_string(p2_sens));
    add(out, "either_rec", either_recenter_on_return ? "1" : "0");
    add(out, "swap_key", std::to_string(swap_hotkey_qt));
    add(out, "mode_key", std::to_string(mode_toggle_hotkey_qt));
    add(out, "jc2_sens", std::to_string(p1_jc2_sens));
    add(out, "pc_sens", std::to_string(p1_pc_sens));
    add(out, "sx", std::to_string(p1_sens_x));
    add(out, "sy", std::to_string(p1_sens_y));
    add(out, "inv_x", p1_invert_x ? "1" : "0");
    add(out, "inv_y", p1_invert_y ? "1" : "0");
    add(out, "aspect", p1_aspect_ratio_lock ? "1" : "0");
    add(out, "dz", FormatFloat(p1_deadzone));
    add(out, "yaw", FormatFloat(max_yaw_deg));
    add(out, "pitch", FormatFloat(max_pitch_deg));
    add(out, "mx", FormatFloat(edge_margin_x_deg));
    add(out, "my", FormatFloat(edge_margin_y_deg));
    add(out, "rec_ms", std::to_string(recenter_hold_ms));
    add(out, "auto_rec", p1_auto_recenter_on_mouse_enter ? "1" : "0");
    add(out, "touch", p1_handheld_touch_mode ? "1" : "0");
    add(out, "preset", std::to_string(static_cast<int>(p1_button_preset)));
    add(out, "swap_js", p1_swap_jump_shoot ? "1" : "0");
    add(out, "3btn", p1_three_button_mouse_mode ? "1" : "0");
    add(out, "m5", std::to_string(static_cast<int>(p1_mouse5_action)));
    add(out, "gl", std::to_string(static_cast<int>(gl_action)));
    add(out, "gr", std::to_string(static_cast<int>(gr_action)));
    add(out, "slerp", std::to_string(handoff_slerp_ms));
    add(out, "lift", std::to_string(liftoff_suppress_ms));
    add(out, "deb", std::to_string(auto_mouse_debounce_ms));
    add(out, "ljc_imu", p1_left_jc_imu_fallback ? "1" : "0");
    add(out, "ljc_ir", p1_left_jc_tilt_invert_roll ? "1" : "0");
    add(out, "ljc_ip", p1_left_jc_tilt_invert_pitch ? "1" : "0");
    add(out, "desk", rumble_mouse_desk_mode ? "1" : "0");
    add(out, "desk_lo", FormatFloat(rumble_mouse_low_band_scale));
    add(out, "desk_hi", FormatFloat(rumble_mouse_high_band_scale));
    add(out, "fold", rumble_fold_right_to_left ? "1" : "0");
    add(out, "follow", rumble_follow_either_target ? "1" : "0");
    add(out, "g1", std::to_string(rumble_p1_gain));
    add(out, "g2", std::to_string(rumble_p2_gain));
    add(out, "glo", std::to_string(rumble_low_punch_trim));
    add(out, "ghi", std::to_string(rumble_high_crisp_trim));
    add(out, "bat_th", rumble_low_battery_throttle ? "1" : "0");
    add(out, "led_fl", led_flash_on_swap ? "1" : "0");
    add(out, "ch_bind", chime_on_slot_bind ? "1" : "0");
    add(out, "ch_swap", chime_on_swap ? "1" : "0");
    add(out, "ovl", show_calibration_overlay ? "1" : "0");
    add(out, "toast", show_hud_toasts ? "1" : "0");
    return out;
}

GalaxyMouseConfig GalaxyMouseConfig::Deserialize(const std::string& text) {
    GalaxyMouseConfig c{};
    if (text.empty()) {
        return c;
    }
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t semi = text.find(';', pos);
        const std::string pair =
            (semi == std::string::npos) ? text.substr(pos) : text.substr(pos, semi - pos);
        pos = (semi == std::string::npos) ? text.size() : semi + 1;
        const std::size_t eq = pair.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string k = pair.substr(0, eq);
        const std::string v = UnescapeField(pair.substr(eq + 1));
        const auto as_int = [&](int lo, int hi) { return std::clamp(std::atoi(v.c_str()), lo, hi); };
        const auto as_f32 = [&](f32 lo, f32 hi) {
            return std::clamp(static_cast<f32>(std::atof(v.c_str())), lo, hi);
        };
        const auto as_bool = [&]() { return std::atoi(v.c_str()) != 0; };

        if (k == "routing") {
            c.routing_mode = static_cast<GalaxyRoutingMode>(as_int(0, 4));
        } else if (k == "p1_dev") {
            c.p1_mouse_device_id = v;
        } else if (k == "p1_lbl") {
            c.p1_mouse_device_label = v;
        } else if (k == "p2_dev") {
            c.p2_mouse_device_id = v;
        } else if (k == "p2_lbl") {
            c.p2_mouse_device_label = v;
        } else if (k == "p2_sens") {
            c.p2_sens = as_int(1, 1000);
        } else if (k == "either_rec") {
            c.either_recenter_on_return = as_bool();
        } else if (k == "swap_key") {
            c.swap_hotkey_qt = std::atoi(v.c_str());
        } else if (k == "mode_key") {
            c.mode_toggle_hotkey_qt = std::atoi(v.c_str());
        } else if (k == "jc2_sens") {
            c.p1_jc2_sens = as_int(1, 1000);
        } else if (k == "pc_sens") {
            c.p1_pc_sens = as_int(1, 1000);
        } else if (k == "sx") {
            c.p1_sens_x = as_int(1, 1000);
        } else if (k == "sy") {
            c.p1_sens_y = as_int(1, 1000);
        } else if (k == "inv_x") {
            c.p1_invert_x = as_bool();
        } else if (k == "inv_y") {
            c.p1_invert_y = as_bool();
        } else if (k == "aspect") {
            c.p1_aspect_ratio_lock = as_bool();
        } else if (k == "dz") {
            c.p1_deadzone = as_f32(0.0f, 5.0f);
        } else if (k == "yaw") {
            c.max_yaw_deg = as_f32(5.0f, 60.0f);
        } else if (k == "pitch") {
            c.max_pitch_deg = as_f32(5.0f, 45.0f);
        } else if (k == "mx") {
            c.edge_margin_x_deg = as_f32(-10.0f, 15.0f);
        } else if (k == "my") {
            c.edge_margin_y_deg = as_f32(-10.0f, 15.0f);
        } else if (k == "rec_ms") {
            c.recenter_hold_ms = as_int(16, 200);
        } else if (k == "auto_rec") {
            c.p1_auto_recenter_on_mouse_enter = as_bool();
        } else if (k == "touch") {
            c.p1_handheld_touch_mode = as_bool();
        } else if (k == "preset") {
            c.p1_button_preset = static_cast<GalaxyButtonPreset>(as_int(0, 2));
        } else if (k == "swap_js") {
            c.p1_swap_jump_shoot = as_bool();
        } else if (k == "3btn") {
            c.p1_three_button_mouse_mode = as_bool();
        } else if (k == "m5") {
            c.p1_mouse5_action = static_cast<GalaxyMouse5Action>(as_int(0, 1));
        } else if (k == "gl") {
            c.gl_action = static_cast<GalaxyGripAction>(as_int(0, 5));
        } else if (k == "gr") {
            c.gr_action = static_cast<GalaxyGripAction>(as_int(0, 5));
        } else if (k == "slerp") {
            c.handoff_slerp_ms = as_int(0, 500);
        } else if (k == "lift") {
            c.liftoff_suppress_ms = as_int(0, 500);
        } else if (k == "deb") {
            c.auto_mouse_debounce_ms = as_int(50, 1000);
        } else if (k == "ljc_imu") {
            c.p1_left_jc_imu_fallback = as_bool();
        } else if (k == "ljc_ir") {
            c.p1_left_jc_tilt_invert_roll = as_bool();
        } else if (k == "ljc_ip") {
            c.p1_left_jc_tilt_invert_pitch = as_bool();
        } else if (k == "desk") {
            c.rumble_mouse_desk_mode = as_bool();
        } else if (k == "desk_lo") {
            c.rumble_mouse_low_band_scale = as_f32(0.0f, 1.0f);
        } else if (k == "desk_hi") {
            c.rumble_mouse_high_band_scale = as_f32(0.0f, 1.5f);
        } else if (k == "fold") {
            c.rumble_fold_right_to_left = as_bool();
        } else if (k == "follow") {
            c.rumble_follow_either_target = as_bool();
        } else if (k == "g1") {
            c.rumble_p1_gain = as_int(0, 150);
        } else if (k == "g2") {
            c.rumble_p2_gain = as_int(0, 150);
        } else if (k == "glo") {
            c.rumble_low_punch_trim = as_int(0, 150);
        } else if (k == "ghi") {
            c.rumble_high_crisp_trim = as_int(0, 150);
        } else if (k == "bat_th") {
            c.rumble_low_battery_throttle = as_bool();
        } else if (k == "led_fl") {
            c.led_flash_on_swap = as_bool();
        } else if (k == "ch_bind") {
            c.chime_on_slot_bind = as_bool();
        } else if (k == "ch_swap") {
            c.chime_on_swap = as_bool();
        } else if (k == "ovl") {
            c.show_calibration_overlay = as_bool();
        } else if (k == "toast") {
            c.show_hud_toasts = as_bool();
        }
    }
    return c;
}

void GalaxyButtonLatch::Engage(u64 current_npad_mask, u32 current_pc_mask) noexcept {
    suppressed_mask |= current_npad_mask;
    suppressed_pc_mask |= current_pc_mask;
}

u64 GalaxyButtonLatch::FilterNpad(u64 current_npad_mask) noexcept {
    suppressed_mask &= current_npad_mask;
    return current_npad_mask & ~suppressed_mask;
}

u32 GalaxyButtonLatch::FilterPc(u32 current_pc_mask) noexcept {
    suppressed_pc_mask &= current_pc_mask;
    return current_pc_mask & ~suppressed_pc_mask;
}

void GalaxyButtonLatch::Reset() noexcept {
    suppressed_mask = 0;
    suppressed_pc_mask = 0;
}

GalaxyMouseModule& GalaxyMouseModule::Instance() noexcept {
    static GalaxyMouseModule module;
    return module;
}

u64 GalaxyMouseModule::SteadyNowUs() noexcept {
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count());
}

f32 GalaxyMouseModule::OrientationDeterminant(
    const std::array<Common::Vec<f32, 3>, 3>& m) noexcept {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
           m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}

void GalaxyMouseModule::ClampAndLiftSuppressAccel(const Common::Vec<f32, 3>& raw_accel,
                                                  bool in_suppress_window, f32 blend_alpha,
                                                  Common::Vec<f32, 3>& out_accel) noexcept {
    Common::Vec<f32, 3> target = raw_accel;
    if (in_suppress_window) {
        const f32 mag = std::sqrt(target[0] * target[0] + target[1] * target[1] +
                                  target[2] * target[2]);
        if (mag > kLiftAccelClampG && std::isfinite(mag)) {
            const f32 scale = kLiftAccelClampG / mag;
            target[0] *= scale;
            target[1] *= scale;
            target[2] *= scale;
        }
    }
    const Common::Vec<f32, 3> virtual_grav{0.0f, 0.0f, -1.0f};
    const f32 a = std::clamp(blend_alpha, 0.0f, 1.0f);
    out_accel[0] = virtual_grav[0] + a * (target[0] - virtual_grav[0]);
    out_accel[1] = virtual_grav[1] + a * (target[1] - virtual_grav[1]);
    out_accel[2] = virtual_grav[2] + a * (target[2] - virtual_grav[2]);
}

GalaxyRumbleSample GalaxyMouseModule::FoldRightIntoLeft(const GalaxyRumbleSample& left,
                                                        const GalaxyRumbleSample& right) noexcept {
    GalaxyRumbleSample out{};
    const f32 l_lo = std::max(0.0f, left.low_amp);
    const f32 r_lo = std::max(0.0f, right.low_amp);
    const f32 l_hi = std::max(0.0f, left.high_amp);
    const f32 r_hi = std::max(0.0f, right.high_amp);

    out.low_amp = SoftLimitUnit(std::sqrt(l_lo * l_lo + r_lo * r_lo));
    out.high_amp = SoftLimitUnit(std::sqrt(l_hi * l_hi + r_hi * r_hi));
    out.low_freq = (r_lo > l_lo) ? right.low_freq : left.low_freq;
    out.high_freq = (r_hi > l_hi) ? right.high_freq : left.high_freq;
    return out;
}

u8 GalaxyMouseModule::LedPatternForSlot(std::size_t player_index) noexcept {
    static constexpr std::array<u8, 8> kPatterns{0x01, 0x03, 0x07, 0x0F, 0x09, 0x05, 0x0D, 0x06};
    return kPatterns[player_index & 7u];
}

void GalaxyMouseModule::SetConfig(const GalaxyMouseConfig& cfg) {
    std::scoped_lock lk{mutex};
    const bool routing_changed = (config.routing_mode != cfg.routing_mode);
    config = cfg;
    if (!routing_changed) {
        return;
    }
    if (config.routing_mode == GalaxyRoutingMode::P1Only ||
        config.routing_mode == GalaxyRoutingMode::DualCoop ||
        config.routing_mode == GalaxyRoutingMode::EitherSwap) {
        p1_mode = GalaxyControllerMode::MouseMode;
        p2_mode = GalaxyControllerMode::MouseMode;
        swap_target = GalaxySwapTarget::Player1;
    } else if (config.routing_mode == GalaxyRoutingMode::P2Only) {
        p1_mode = GalaxyControllerMode::ButtonMode;
        p2_mode = GalaxyControllerMode::MouseMode;
    } else if (config.routing_mode == GalaxyRoutingMode::Off) {
        p1_mode = GalaxyControllerMode::ButtonMode;
        p2_mode = GalaxyControllerMode::ButtonMode;
        gyro_locked = false;
        recenter_stage = GalaxyRecenterStage::Idle;
    }
}

GalaxyMouseConfig GalaxyMouseModule::GetConfig() const {
    std::scoped_lock lk{mutex};
    return config;
}

void GalaxyMouseModule::SetActiveTitleId(u64 title_id) noexcept {
    active_title_id.store(title_id, std::memory_order_release);
}

u64 GalaxyMouseModule::GetActiveTitleId() const noexcept {
    return active_title_id.load(std::memory_order_acquire);
}

bool GalaxyMouseModule::IsActiveForCurrentTitle() const noexcept {
    if (!IsGalaxyTitleId(active_title_id.load(std::memory_order_acquire))) {
        return false;
    }
    std::scoped_lock lk{mutex};
    return config.routing_mode != GalaxyRoutingMode::Off;
}

bool GalaxyMouseModule::IsDualCoopStrictRawActive() const noexcept {
    if (!IsGalaxyTitleId(active_title_id.load(std::memory_order_acquire))) {
        return false;
    }
    std::scoped_lock lk{mutex};
    return config.routing_mode == GalaxyRoutingMode::DualCoop ||
           (config.routing_mode != GalaxyRoutingMode::Off &&
            (!config.p1_mouse_device_id.empty() || !config.p2_mouse_device_id.empty()));
}

bool GalaxyMouseModule::ShouldLockPcCursor() const noexcept {
    if (!IsGalaxyTitleId(active_title_id.load(std::memory_order_acquire))) {
        return false;
    }
    std::scoped_lock lk{mutex};
    if (!pc_capture_enabled || config.routing_mode == GalaxyRoutingMode::Off) {
        return false;
    }
    if (config.routing_mode == GalaxyRoutingMode::P2Only ||
        config.routing_mode == GalaxyRoutingMode::DualCoop) {
        return true;
    }
    if (config.routing_mode == GalaxyRoutingMode::EitherSwap &&
        swap_target == GalaxySwapTarget::Player2) {
        return true;
    }
    if (p1_mode != GalaxyControllerMode::MouseMode) {
        return false;
    }
    if (config.p1_button_preset == GalaxyButtonPreset::JoyCon2Pair) {
        return false;
    }
    if (config.p1_button_preset == GalaxyButtonPreset::Auto && p1_using_jc2_optical &&
        config.p1_mouse_device_id.empty()) {
        return false;
    }
    return true;
}

void GalaxyMouseModule::SetPcCaptureEnabled(bool enabled, u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    pc_capture_enabled = enabled;
    if (!enabled) {
        p1_accum_raw_x = 0.0;
        p1_accum_raw_y = 0.0;
        p2_accum_dx = 0.0;
        p2_accum_dy = 0.0;
        p1_pc_buttons = 0;
        p2_buttons = 0;
        p1_pointer_primary_held = false;
        p1_wheel_up_until_us = 0;
        p1_wheel_down_until_us = 0;
        p2_spin_pulse_until_us = 0;
        prev_x2_swap = false;
        prev_mmb_recenter = false;
        p1_latch.Engage(0, last_p1_phys_pc);
        p2_latch.Engage(0, last_p2_phys_pc);
    } else {
        p1_last_step_us = now_us;
    }
}

bool GalaxyMouseModule::IsPcCaptureEnabled() const noexcept {
    std::scoped_lock lk{mutex};
    return pc_capture_enabled;
}

bool GalaxyMouseModule::TryBindDevice(GalaxySwapTarget target, const std::string& device_id,
                                      const std::string& display_label, std::string& out_error) {
    out_error.clear();
    ChimeCallback cb;
    {
        std::scoped_lock lk{mutex};
        if (config.routing_mode == GalaxyRoutingMode::DualCoop && !device_id.empty()) {
            const std::string& other =
                (target == GalaxySwapTarget::Player1) ? config.p2_mouse_device_id
                                                      : config.p1_mouse_device_id;
            if (!other.empty() && other == device_id) {
                out_error =
                    "Duplicate device rejected: Dual Co-op requires separate physical mice for "
                    "Player 1 and Player 2.";
                return false;
            }
        }
        if (target == GalaxySwapTarget::Player1) {
            config.p1_mouse_device_id = device_id;
            config.p1_mouse_device_label = display_label;
        } else {
            config.p2_mouse_device_id = device_id;
            config.p2_mouse_device_label = display_label;
        }
        if (config.chime_on_slot_bind && !device_id.empty()) {
            cb = chime_cb;
        }
    }
    if (cb) {
        cb(target == GalaxySwapTarget::Player1 ? GalaxySlotKind::P1Right
                                               : GalaxySlotKind::P2CoStar);
    }
    return true;
}

GalaxyButtonPreset GalaxyMouseModule::ResolveP1PresetLocked(
    bool using_jc2_optical) const noexcept {
    if (config.p1_button_preset == GalaxyButtonPreset::Auto) {
        return using_jc2_optical ? GalaxyButtonPreset::JoyCon2Pair
                                 : GalaxyButtonPreset::JoyConPlusPcMouse;
    }
    return config.p1_button_preset;
}

f32 GalaxyMouseModule::EffectiveMaxYawDegLocked() const noexcept {
    return std::max(2.0f, config.max_yaw_deg + config.edge_margin_x_deg);
}

f32 GalaxyMouseModule::EffectiveMaxPitchDegLocked() const noexcept {
    return std::max(2.0f, config.max_pitch_deg + config.edge_margin_y_deg);
}

void GalaxyMouseModule::StartRecenterLocked(u64 now_us) noexcept {
    recenter_stage = GalaxyRecenterStage::FreezeAndCenter;
    recenter_stage_until_us = now_us + static_cast<u64>(std::clamp(config.recenter_hold_ms, 16, 200)) * 1000ULL;
    p1_yaw_deg = 0.0f;
    p1_pitch_deg = 0.0f;
    p1_prev_yaw_deg = 0.0f;
    p1_prev_pitch_deg = 0.0f;
    p1_accum_raw_x = 0.0;
    p1_accum_raw_y = 0.0;
    p1_jitter_acc_x = 0.0;
    p1_jitter_acc_y = 0.0;
    p1_at_edge_x = false;
    p1_at_edge_y = false;
}

void GalaxyMouseModule::ResetVirtualPointerLocked(bool zero_pose) noexcept {
    p1_accum_raw_x = 0.0;
    p1_accum_raw_y = 0.0;
    p1_jitter_acc_x = 0.0;
    p1_jitter_acc_y = 0.0;
    if (zero_pose) {
        p1_yaw_deg = 0.0f;
        p1_pitch_deg = 0.0f;
        p1_prev_yaw_deg = 0.0f;
        p1_prev_pitch_deg = 0.0f;
        p1_at_edge_x = false;
        p1_at_edge_y = false;
    }
}

void GalaxyMouseModule::PushToastLocked(const std::string& message, u64 duration_ms, u64 now_us) {
    if (!config.show_hud_toasts || message.empty()) {
        return;
    }
    toasts.push_back({message, now_us + duration_ms * 1000ULL});
    while (toasts.size() > 6) {
        toasts.pop_front();
    }
}

void GalaxyMouseModule::PushToast(const std::string& message, u64 duration_ms, u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    PushToastLocked(message, duration_ms, now_us);
}

std::string GalaxyMouseModule::GetActiveToastText(u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    while (!toasts.empty() && now_us >= toasts.front().expires_us) {
        toasts.pop_front();
    }
    return toasts.empty() ? std::string{} : toasts.back().message;
}

void GalaxyMouseModule::ApplyP1ModeTransitionLocked(GalaxyControllerMode next_mode, u64 now_us) {
    if (p1_mode == next_mode) {
        return;
    }
    p1_latch.Engage(last_p1_phys_npad, last_p1_phys_pc);
    rumble_state[0][0].pending_stop = true;
    rumble_state[0][1].pending_stop = true;
    p1_pointer_primary_held = false;
    p1_mode = next_mode;
    if (next_mode == GalaxyControllerMode::ButtonMode) {
        handoff_blend_active = true;
        handoff_start_us = now_us;
        liftoff_suppress_active = true;
        liftoff_start_us = now_us;
        auto_mouse_candidate_since_us = 0;
        recenter_stage = GalaxyRecenterStage::Idle;
        PushToastLocked("Galaxy P1: Button / Gyro Mode", 2000, now_us);
    } else {
        handoff_blend_active = false;
        liftoff_suppress_active = false;
        if (config.p1_auto_recenter_on_mouse_enter) {
            StartRecenterLocked(now_us);
        }
        PushToastLocked(p1_using_jc2_optical ? "Galaxy P1: Mouse Mode (Joy-Con 2)"
                                             : "Galaxy P1: Mouse Mode (PC Mouse)",
                        2000, now_us);
    }
}

void GalaxyMouseModule::TriggerSwapLocked(u64 now_us) {
    if (config.routing_mode != GalaxyRoutingMode::EitherSwap) {
        return;
    }
    if (swap_target == GalaxySwapTarget::Player1) {
        p1_latch.Engage(last_p1_phys_npad, last_p1_phys_pc);
        p1_accum_raw_x = 0.0;
        p1_accum_raw_y = 0.0;
        p1_last_raw_dx = 0.0;
        p1_last_raw_dy = 0.0;
        p1_prev_yaw_deg = p1_yaw_deg;
        p1_prev_pitch_deg = p1_pitch_deg;
        p1_pointer_primary_held = false;
        rumble_state[0][0].pending_stop = true;
        rumble_state[0][1].pending_stop = true;
        swap_target = GalaxySwapTarget::Player2;
        led_flash_player = 1;
        led_flash_until_us = config.led_flash_on_swap ? (now_us + 260'000ULL) : 0;
        PushToastLocked("Galaxy Mouse: Either -> Player 2 (Co-Star)", 2000, now_us);
    } else {
        p2_latch.Engage(0, last_p2_phys_pc);
        p2_accum_dx = 0.0;
        p2_accum_dy = 0.0;
        p2_buttons = 0;
        p2_spin_pulse_until_us = 0;
        rumble_state[1][0].pending_stop = true;
        rumble_state[1][1].pending_stop = true;
        swap_target = GalaxySwapTarget::Player1;
        if (config.either_recenter_on_return) {
            StartRecenterLocked(now_us);
        }
        led_flash_player = 0;
        led_flash_until_us = config.led_flash_on_swap ? (now_us + 260'000ULL) : 0;
        PushToastLocked("Galaxy Mouse: Either -> Player 1", 2000, now_us);
    }
}

void GalaxyMouseModule::FeedRawPcDelta(const std::string& device_id, f64 raw_dx, f64 raw_dy,
                                       s32 wheel_y, u32 buttons, u64 now_us) {
    if (!IsActiveForCurrentTitle() || device_id.empty()) {
        return;
    }
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    ChimeCallback swap_chime_cb;
    GalaxySlotKind swap_chime_slot = GalaxySlotKind::P1Right;
    {
        std::scoped_lock lk{mutex};
        if (!window_focused || !pc_capture_enabled) {
            return;
        }
        if (config.routing_mode == GalaxyRoutingMode::DualCoop && config.HasDuplicateCoopDevice()) {
            return;
        }

        const bool matches_p1 =
            !config.p1_mouse_device_id.empty() && config.p1_mouse_device_id == device_id;
        const bool matches_p2 =
            !config.p2_mouse_device_id.empty() && config.p2_mouse_device_id == device_id;

        bool route_p1 = false;
        bool route_p2 = false;
        switch (config.routing_mode) {
        case GalaxyRoutingMode::P1Only:
            route_p1 = matches_p1 || config.p1_mouse_device_id.empty();
            break;
        case GalaxyRoutingMode::P2Only:
            route_p2 = matches_p2 || config.p2_mouse_device_id.empty();
            break;
        case GalaxyRoutingMode::DualCoop:
            route_p1 = matches_p1;
            route_p2 = matches_p2;
            break;
        case GalaxyRoutingMode::EitherSwap:
            if (matches_p1 || matches_p2 ||
                (config.p1_mouse_device_id.empty() && config.p2_mouse_device_id.empty())) {
                const bool x2_now = (buttons & GalaxyRawBtn::X2) != 0u;
                const bool x2_edge = x2_now && !prev_x2_swap;
                prev_x2_swap = x2_now;
                if (x2_edge && config.p1_mouse5_action == GalaxyMouse5Action::SwapP1P2) {
                    TriggerSwapLocked(now_us);
                    if (config.chime_on_swap) {
                        swap_chime_cb = chime_cb;
                        swap_chime_slot = (swap_target == GalaxySwapTarget::Player1)
                                              ? GalaxySlotKind::P1Right
                                              : GalaxySlotKind::P2CoStar;
                    }
                }
                route_p1 = (swap_target == GalaxySwapTarget::Player1);
                route_p2 = (swap_target == GalaxySwapTarget::Player2);
            }
            break;
        case GalaxyRoutingMode::Off:
        default:
            return;
        }

        if (route_p1) {
            last_p1_phys_pc = buttons;
            p1_pc_buttons = p1_latch.FilterPc(buttons);
            p1_using_jc2_optical = false;
            if (p1_mode == GalaxyControllerMode::MouseMode) {
                p1_last_raw_dx = raw_dx;
                p1_last_raw_dy = raw_dy;
                if (recenter_stage == GalaxyRecenterStage::Idle) {
                    p1_accum_raw_x += raw_dx;
                    p1_accum_raw_y += raw_dy;
                }
                if (wheel_y > 0) {
                    p1_wheel_up_until_us = now_us + kWheelPulseUs;
                } else if (wheel_y < 0) {
                    p1_wheel_down_until_us = now_us + kWheelPulseUs;
                }
            }
        }

        if (route_p2) {
            last_p2_phys_pc = buttons;
            const u32 filtered = p2_latch.FilterPc(buttons);
            p2_connected = true;
            p2_on_surface = (p2_mode == GalaxyControllerMode::MouseMode);
            if (p2_mode == GalaxyControllerMode::MouseMode) {
                const f64 p2_scale = static_cast<f64>(std::clamp(config.p2_sens, 1, 1000)) / 100.0;
                p2_accum_dx += raw_dx * p2_scale;
                p2_accum_dy += raw_dy * p2_scale;
                u32 mapped = 0;
                if ((filtered & GalaxyRawBtn::Left) != 0u) {
                    mapped |= GalaxyRawBtn::Left;
                }
                if ((filtered & GalaxyRawBtn::Right) != 0u) {
                    mapped |= GalaxyRawBtn::Right;
                }
                if ((filtered & (GalaxyRawBtn::Middle | GalaxyRawBtn::X1)) != 0u) {
                    p2_spin_pulse_until_us = now_us + kWheelPulseUs;
                }
                p2_buttons = mapped;
            }
        }
    }
    if (swap_chime_cb) {
        swap_chime_cb(swap_chime_slot);
    }
}

void GalaxyMouseModule::FeedJoyCon2Optical(std::size_t player_index, int side, f64 raw_dx,
                                           f64 raw_dy, bool on_surface, bool rail_gravity_match,
                                           f32 gyro_mag_dps, f32 accel_mag_g, u32 buttons,
                                           u64 now_us) {
    if (!IsActiveForCurrentTitle()) {
        return;
    }
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    if (!window_focused) {
        return;
    }

    const bool is_p1_slot =
        (player_index == 0 && (side == 1 || config.routing_mode == GalaxyRoutingMode::EitherSwap));
    const bool is_p2_slot = (player_index == 1);

    if (is_p1_slot &&
        (config.routing_mode == GalaxyRoutingMode::P1Only ||
         config.routing_mode == GalaxyRoutingMode::DualCoop ||
         (config.routing_mode == GalaxyRoutingMode::EitherSwap &&
          swap_target == GalaxySwapTarget::Player1))) {
        p1_using_jc2_optical = on_surface || p1_using_jc2_optical;
        if (p1_mode == GalaxyControllerMode::ButtonMode) {
            if (!gyro_locked && on_surface && rail_gravity_match && gyro_mag_dps < 25.0f &&
                accel_mag_g >= 0.8f && accel_mag_g <= 1.25f) {
                if (auto_mouse_candidate_since_us == 0) {
                    auto_mouse_candidate_since_us = now_us;
                } else if (now_us - auto_mouse_candidate_since_us >=
                           static_cast<u64>(std::clamp(config.auto_mouse_debounce_ms, 50, 1000)) *
                               1000ULL) {
                    ApplyP1ModeTransitionLocked(GalaxyControllerMode::MouseMode, now_us);
                }
            } else {
                auto_mouse_candidate_since_us = 0;
            }
        } else if (on_surface) {
            p1_last_raw_dx = raw_dx;
            p1_last_raw_dy = raw_dy;
            if (recenter_stage == GalaxyRecenterStage::Idle) {
                p1_accum_raw_x += raw_dx;
                p1_accum_raw_y += raw_dy;
            }
        }
    }

    if ((is_p2_slot && (config.routing_mode == GalaxyRoutingMode::P2Only ||
                        config.routing_mode == GalaxyRoutingMode::DualCoop)) ||
        (player_index == 0 && config.routing_mode == GalaxyRoutingMode::EitherSwap &&
         swap_target == GalaxySwapTarget::Player2)) {
        p2_connected = true;
        p2_on_surface = on_surface && (p2_mode == GalaxyControllerMode::MouseMode);
        if (p2_on_surface) {
            const f64 p2_scale = static_cast<f64>(std::clamp(config.p2_sens, 1, 1000)) / 100.0;
            p2_accum_dx += raw_dx * p2_scale;
            p2_accum_dy += raw_dy * p2_scale;
            p2_buttons = buttons;
        }
    }
}

void GalaxyMouseModule::NotifyWindowFocus(bool focused, u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    window_focused = focused;
    if (!focused) {
        p1_accum_raw_x = 0.0;
        p1_accum_raw_y = 0.0;
        p2_accum_dx = 0.0;
        p2_accum_dy = 0.0;
        p1_pc_buttons = 0;
        p2_buttons = 0;
        p1_pointer_primary_held = false;
        p1_wheel_up_until_us = 0;
        p1_wheel_down_until_us = 0;
        p2_spin_pulse_until_us = 0;
        prev_x2_swap = false;
        prev_l3_recenter = false;
        prev_mmb_recenter = false;
        p1_latch.Engage(last_p1_phys_npad, last_p1_phys_pc);
        p2_latch.Engage(0, last_p2_phys_pc);
        for (auto& p : rumble_state) {
            for (auto& s : p) {
                s.pending_stop = true;
            }
        }
    } else {
        p1_last_step_us = now_us;
    }
}

void GalaxyMouseModule::NotifyDeviceDisconnected(const std::string& device_id, u64) {
    std::scoped_lock lk{mutex};
    const bool clear_p1 =
        !device_id.empty() &&
        (device_id == config.p1_mouse_device_id ||
         (config.p1_mouse_device_id.empty() &&
          (config.routing_mode == GalaxyRoutingMode::P1Only ||
           config.routing_mode == GalaxyRoutingMode::EitherSwap)));
    const bool clear_p2 =
        !device_id.empty() &&
        (device_id == config.p2_mouse_device_id ||
         (config.p2_mouse_device_id.empty() &&
          (config.routing_mode == GalaxyRoutingMode::P2Only ||
           config.routing_mode == GalaxyRoutingMode::EitherSwap)));
    if (clear_p1) {
        p1_accum_raw_x = 0.0;
        p1_accum_raw_y = 0.0;
        p1_pc_buttons = 0;
        p1_pointer_primary_held = false;
        prev_x2_swap = false;
        prev_mmb_recenter = false;
        p1_latch.Engage(last_p1_phys_npad, last_p1_phys_pc);
        rumble_state[0][0].pending_stop = true;
        rumble_state[0][1].pending_stop = true;
    }
    if (clear_p2) {
        p2_accum_dx = 0.0;
        p2_accum_dy = 0.0;
        p2_buttons = 0;
        p2_connected = false;
        p2_on_surface = false;
        p2_spin_pulse_until_us = 0;
        p2_latch.Engage(0, last_p2_phys_pc);
        rumble_state[1][0].pending_stop = true;
        rumble_state[1][1].pending_stop = true;
    }
}

void GalaxyMouseModule::NotifyDeviceReconnected(const std::string& device_id, u64) {
    std::scoped_lock lk{mutex};
    if (!device_id.empty() && device_id == config.p2_mouse_device_id) {
        p2_connected = true;
    }
}

void GalaxyMouseModule::ToggleP1Mode(u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    const auto next = (p1_mode == GalaxyControllerMode::MouseMode)
                          ? GalaxyControllerMode::ButtonMode
                          : GalaxyControllerMode::MouseMode;
    ApplyP1ModeTransitionLocked(next, now_us);
}

void GalaxyMouseModule::SetP1Mode(GalaxyControllerMode mode, u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    ApplyP1ModeTransitionLocked(mode, now_us);
}

GalaxyControllerMode GalaxyMouseModule::GetP1Mode() const noexcept {
    std::scoped_lock lk{mutex};
    return p1_mode;
}

void GalaxyMouseModule::ToggleGyroLockLocked(u64 now_us) {
    gyro_locked = !gyro_locked;
    auto_mouse_candidate_since_us = 0;
    if (gyro_locked) {
        ApplyP1ModeTransitionLocked(GalaxyControllerMode::ButtonMode, now_us);
        led_flash_player = 0;
        led_flash_until_us = config.led_flash_on_swap ? (now_us + 220'000ULL) : 0;
        PushToastLocked("Galaxy P1: Gyro Locked (Tilt Mode)", 2000, now_us);
    } else {
        PushToastLocked("Galaxy P1: Auto Mouse Ready", 2000, now_us);
    }
}

void GalaxyMouseModule::ToggleGyroLock(u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    ToggleGyroLockLocked(now_us);
}

void GalaxyMouseModule::SetGyroLock(bool locked, u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    gyro_locked = locked;
    auto_mouse_candidate_since_us = 0;
    if (locked && p1_mode == GalaxyControllerMode::MouseMode) {
        ApplyP1ModeTransitionLocked(GalaxyControllerMode::ButtonMode, now_us);
    }
}

bool GalaxyMouseModule::IsGyroLocked() const noexcept {
    std::scoped_lock lk{mutex};
    return gyro_locked;
}

void GalaxyMouseModule::TriggerEitherSwap(u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    ChimeCallback cb;
    GalaxySlotKind chime_slot = GalaxySlotKind::P1Right;
    {
        std::scoped_lock lk{mutex};
        TriggerSwapLocked(now_us);
        if (config.chime_on_swap) {
            cb = chime_cb;
            chime_slot = (swap_target == GalaxySwapTarget::Player1) ? GalaxySlotKind::P1Right
                                                                    : GalaxySlotKind::P2CoStar;
        }
    }
    if (cb) {
        cb(chime_slot);
    }
}

GalaxySwapTarget GalaxyMouseModule::GetSwapTarget() const noexcept {
    std::scoped_lock lk{mutex};
    return swap_target;
}

void GalaxyMouseModule::TriggerP1Recenter(u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    StartRecenterLocked(now_us);
}

GalaxyRecenterStage GalaxyMouseModule::GetRecenterStage() const noexcept {
    std::scoped_lock lk{mutex};
    return recenter_stage;
}

bool GalaxyMouseModule::ShouldSuppressGlobalRailSpoof(std::size_t player_index,
                                                      int side) const noexcept {
    if (!IsActiveForCurrentTitle()) {
        return false;
    }
    std::scoped_lock lk{mutex};
    if (player_index == 0 && side == 1 &&
        (p1_mode == GalaxyControllerMode::ButtonMode || gyro_locked)) {
        return true;
    }
    return false;
}

bool GalaxyMouseModule::ShouldUseLeftJcImuFallback(bool right_imu_connected) const noexcept {
    if (!IsActiveForCurrentTitle() || right_imu_connected) {
        return false;
    }
    std::scoped_lock lk{mutex};
    return config.p1_left_jc_imu_fallback && p1_mode == GalaxyControllerMode::ButtonMode;
}

GalaxyP1SixAxisSample GalaxyMouseModule::StepP1SixAxis(
    u64 now_us, const Common::Vec<f32, 3>& phys_accel, const Common::Vec<f32, 3>& phys_gyro,
    const std::array<Common::Vec<f32, 3>, 3>& phys_orientation, bool phys_imu_present,
    bool left_jc_imu_used) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    GalaxyP1SixAxisSample out{};
    std::scoped_lock lk{mutex};
    if (!IsGalaxyTitleId(active_title_id.load(std::memory_order_acquire)) ||
        config.routing_mode == GalaxyRoutingMode::Off ||
        config.routing_mode == GalaxyRoutingMode::P2Only) {
        return out;
    }

    const f32 dt_s = (p1_last_step_us != 0 && now_us > p1_last_step_us)
                         ? std::clamp(static_cast<f32>(now_us - p1_last_step_us) / 1e6f, 0.001f,
                                      0.05f)
                         : (1.0f / 60.0f);
    p1_last_step_us = now_us;

    if (p1_mode == GalaxyControllerMode::ButtonMode ||
        (config.routing_mode == GalaxyRoutingMode::EitherSwap &&
         swap_target == GalaxySwapTarget::Player2)) {
        Common::Vec<f32, 3> use_accel = phys_accel;
        Common::Vec<f32, 3> use_gyro = phys_gyro;
        if (left_jc_imu_used) {
            if (config.p1_left_jc_tilt_invert_roll) {
                use_accel[0] = -use_accel[0];
                use_gyro[1] = -use_gyro[1];
            }
            if (config.p1_left_jc_tilt_invert_pitch) {
                use_accel[1] = -use_accel[1];
                use_gyro[0] = -use_gyro[0];
            }
        }

        if (config.routing_mode == GalaxyRoutingMode::EitherSwap &&
            swap_target == GalaxySwapTarget::Player2) {
            out.active = true;
            out.accel = {0.0f, 0.0f, -1.0f};
            out.gyro = {0.0f, 0.0f, 0.0f};
            out.rotation = {static_cast<f32>(p1_pitch_deg / 360.0),
                            static_cast<f32>(p1_yaw_deg / 360.0), 0.0f};
            out.orientation = last_virtual_quat.ToOrientationMatrix();
            return out;
        }

        if (!handoff_blend_active && !liftoff_suppress_active && !left_jc_imu_used) {
            return out;
        }

        out.active = true;
        f32 blend_t = 1.0f;
        if (handoff_blend_active) {
            const f32 blend_dur_us =
                std::max(1.0f, static_cast<f32>(std::clamp(config.handoff_slerp_ms, 0, 500)) *
                                   1000.0f);
            blend_t = std::clamp(static_cast<f32>(now_us - handoff_start_us) / blend_dur_us, 0.0f,
                                 1.0f);
            if (blend_t >= 1.0f) {
                handoff_blend_active = false;
            }
        }

        bool in_lift_suppress = false;
        if (liftoff_suppress_active) {
            const u64 lift_dur_us =
                static_cast<u64>(std::clamp(config.liftoff_suppress_ms, 0, 500)) * 1000ULL;
            if (now_us >= liftoff_start_us && (now_us - liftoff_start_us) < lift_dur_us) {
                in_lift_suppress = true;
            } else {
                liftoff_suppress_active = false;
            }
        }

        const GalaxyQuat live_q = phys_imu_present
                                      ? GalaxyQuat::FromOrientationMatrix(phys_orientation)
                                      : GalaxyQuat{1.0f, 0.0f, 0.0f, 0.0f};
        const GalaxyQuat out_q =
            handoff_blend_active ? GalaxyQuat::Slerp(last_virtual_quat, live_q, blend_t) : live_q;
        out.orientation = out_q.ToOrientationMatrix();
        ClampAndLiftSuppressAccel(use_accel, in_lift_suppress, blend_t, out.accel);
        if (handoff_blend_active) {
            const Common::Vec<f32, 3> blended_w =
                GalaxyQuat::AngularVelocityBetween(prev_output_quat, out_q, dt_s);
            out.gyro[0] = std::clamp(blended_w[0], -2.0f, 2.0f);
            out.gyro[1] = std::clamp(blended_w[1], -2.0f, 2.0f);
            out.gyro[2] = std::clamp(blended_w[2], -2.0f, 2.0f);
        } else {
            out.gyro = use_gyro;
        }
        prev_output_quat = out_q;
        return out;
    }

    out.active = true;
    const f32 max_yaw = EffectiveMaxYawDegLocked();
    const f32 max_pitch = EffectiveMaxPitchDegLocked();

    if (recenter_stage == GalaxyRecenterStage::FreezeAndCenter) {
        p1_yaw_deg = 0.0f;
        p1_pitch_deg = 0.0f;
        p1_prev_yaw_deg = 0.0f;
        p1_prev_pitch_deg = 0.0f;
        p1_accum_raw_x = 0.0;
        p1_accum_raw_y = 0.0;
        recenter_stage = GalaxyRecenterStage::SyncHold;
        out.assert_r_recenter = true;
    } else if (recenter_stage == GalaxyRecenterStage::SyncHold) {
        p1_accum_raw_x = 0.0;
        p1_accum_raw_y = 0.0;
        p1_yaw_deg = 0.0f;
        p1_pitch_deg = 0.0f;
        out.assert_r_recenter = true;
        if (now_us >= recenter_stage_until_us) {
            recenter_stage = GalaxyRecenterStage::Release;
        }
    } else if (recenter_stage == GalaxyRecenterStage::Release) {
        recenter_stage = GalaxyRecenterStage::Idle;
    }

    if (recenter_stage == GalaxyRecenterStage::Idle) {
        f64 raw_dx = p1_accum_raw_x;
        f64 raw_dy = p1_accum_raw_y;
        p1_accum_raw_x = 0.0;
        p1_accum_raw_y = 0.0;

        if (config.p1_deadzone > 0.0f &&
            (std::abs(raw_dx) + std::abs(raw_dy)) < static_cast<f64>(config.p1_deadzone)) {
            p1_jitter_acc_x += raw_dx;
            p1_jitter_acc_y += raw_dy;
            if (std::abs(p1_jitter_acc_x) < static_cast<f64>(config.p1_deadzone) &&
                std::abs(p1_jitter_acc_y) < static_cast<f64>(config.p1_deadzone)) {
                raw_dx = 0.0;
                raw_dy = 0.0;
            } else {
                raw_dx = p1_jitter_acc_x;
                raw_dy = p1_jitter_acc_y;
                p1_jitter_acc_x = 0.0;
                p1_jitter_acc_y = 0.0;
            }
        } else {
            p1_jitter_acc_x = 0.0;
            p1_jitter_acc_y = 0.0;
        }

        const f64 base_sens =
            static_cast<f64>(std::clamp(p1_using_jc2_optical ? config.p1_jc2_sens
                                                             : config.p1_pc_sens,
                                        1, 1000)) /
            100.0;
        const f64 sx = static_cast<f64>(std::clamp(config.p1_sens_x, 1, 1000)) / 100.0;
        const f64 sy = static_cast<f64>(std::clamp(config.p1_sens_y, 1, 1000)) / 100.0;
        const f64 aspect_y = config.p1_aspect_ratio_lock ? (9.0 / 16.0) : 1.0;
        constexpr f64 kDegPerCount = 0.045;

        f64 dyaw = raw_dx * kDegPerCount * base_sens * sx * (config.p1_invert_x ? -1.0 : 1.0);
        f64 dpitch =
            raw_dy * kDegPerCount * base_sens * sy * aspect_y * (config.p1_invert_y ? -1.0 : 1.0);

        p1_prev_yaw_deg = p1_yaw_deg;
        p1_prev_pitch_deg = p1_pitch_deg;

        const f32 unclamped_yaw = static_cast<f32>(static_cast<f64>(p1_yaw_deg) + dyaw);
        const f32 unclamped_pitch = static_cast<f32>(static_cast<f64>(p1_pitch_deg) + dpitch);

        p1_yaw_deg = std::clamp(unclamped_yaw, -max_yaw, max_yaw);
        p1_pitch_deg = std::clamp(unclamped_pitch, -max_pitch, max_pitch);

        p1_at_edge_x = std::abs(p1_yaw_deg) >= max_yaw - 1e-5f;
        p1_at_edge_y = std::abs(p1_pitch_deg) >= max_pitch - 1e-5f;
    }

    const f32 clamped_dyaw_deg = p1_yaw_deg - p1_prev_yaw_deg;
    const f32 clamped_dpitch_deg = p1_pitch_deg - p1_prev_pitch_deg;

    out.accel = {0.0f, 0.0f, -1.0f};
    out.gyro = {
        (clamped_dpitch_deg / 360.0f) / dt_s,
        (clamped_dyaw_deg / 360.0f) / dt_s,
        0.0f,
    };
    out.rotation = {
        p1_pitch_deg / 360.0f,
        p1_yaw_deg / 360.0f,
        0.0f,
    };
    const GalaxyQuat q = GalaxyQuat::FromYawPitchRoll(static_cast<f32>(p1_yaw_deg * kDegToRad),
                                                      static_cast<f32>(p1_pitch_deg * kDegToRad),
                                                      0.0f);
    out.orientation = q.ToOrientationMatrix();
    out.at_edge_x = p1_at_edge_x;
    out.at_edge_y = p1_at_edge_y;
    last_virtual_quat = q;
    prev_output_quat = q;
    return out;
}

GalaxyP1RemapResult GalaxyMouseModule::RemapP1Buttons(u64 physical_npad_mask, u32 physical_pc_mask,
                                                      bool using_jc2_optical, bool capture_pressed,
                                                      bool gl_pressed, bool gr_pressed,
                                                      u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    GalaxyP1RemapResult res{};
    res.npad_buttons = physical_npad_mask;
    if (!IsActiveForCurrentTitle()) {
        return res;
    }

    bool do_swap_chime = false;
    GalaxySlotKind swap_chime_slot = GalaxySlotKind::P1Right;
    {
        std::scoped_lock lk{mutex};
        if (config.routing_mode == GalaxyRoutingMode::Off ||
            config.routing_mode == GalaxyRoutingMode::P2Only) {
            return res;
        }
        last_p1_phys_npad = physical_npad_mask;
        last_p1_phys_pc = physical_pc_mask;

        const bool cap_edge = capture_pressed && !prev_capture;
        const bool gl_edge = gl_pressed && !prev_gl;
        const bool gr_edge = gr_pressed && !prev_gr;
        prev_capture = capture_pressed;
        prev_gl = gl_pressed;
        prev_gr = gr_pressed;

        u64 grip_extra_buttons = 0ULL;
        auto run_grip = [&](GalaxyGripAction act, bool is_edge) {
            switch (act) {
            case GalaxyGripAction::SpinY:
                grip_extra_buttons |= GalaxyNpadBits::Y;
                break;
            case GalaxyGripAction::RecenterR:
                if (is_edge) {
                    StartRecenterLocked(now_us);
                    res.trigger_recenter = true;
                }
                break;
            case GalaxyGripAction::ToggleMouseButton:
                if (is_edge) {
                    ApplyP1ModeTransitionLocked(p1_mode == GalaxyControllerMode::MouseMode
                                                    ? GalaxyControllerMode::ButtonMode
                                                    : GalaxyControllerMode::MouseMode,
                                                now_us);
                    res.toggle_mode = true;
                }
                break;
            case GalaxyGripAction::ToggleGyroLock:
                if (is_edge) {
                    ToggleGyroLockLocked(now_us);
                    res.toggle_gyro_lock = true;
                }
                break;
            case GalaxyGripAction::SwapP1P2:
                if (is_edge) {
                    TriggerSwapLocked(now_us);
                    res.trigger_swap = true;
                    if (config.chime_on_swap) {
                        do_swap_chime = true;
                        swap_chime_slot = (swap_target == GalaxySwapTarget::Player1)
                                              ? GalaxySlotKind::P1Right
                                              : GalaxySlotKind::P2CoStar;
                    }
                }
                break;
            case GalaxyGripAction::Passthrough:
            default:
                break;
            }
        };

        if (gl_pressed) {
            run_grip(config.gl_action, gl_edge);
        }
        if (gr_pressed) {
            run_grip(config.gr_action, gr_edge);
        }

        const GalaxyButtonPreset preset = ResolveP1PresetLocked(using_jc2_optical);
        const bool minus_pressed = (physical_npad_mask & GalaxyNpadBits::Minus) != 0ULL;
        const bool minus_edge = minus_pressed && !prev_minus_hotkey;
        prev_minus_hotkey = minus_pressed;

        if (preset == GalaxyButtonPreset::JoyConPlusPcMouse && cap_edge) {
            ApplyP1ModeTransitionLocked(p1_mode == GalaxyControllerMode::MouseMode
                                            ? GalaxyControllerMode::ButtonMode
                                            : GalaxyControllerMode::MouseMode,
                                        now_us);
            res.toggle_mode = true;
        }

        if (preset == GalaxyButtonPreset::JoyCon2Pair && minus_edge) {
            if (config.routing_mode == GalaxyRoutingMode::EitherSwap) {
                TriggerSwapLocked(now_us);
                res.trigger_swap = true;
                if (config.chime_on_swap) {
                    do_swap_chime = true;
                    swap_chime_slot = (swap_target == GalaxySwapTarget::Player1)
                                          ? GalaxySlotKind::P1Right
                                          : GalaxySlotKind::P2CoStar;
                }
            } else {
                ApplyP1ModeTransitionLocked(p1_mode == GalaxyControllerMode::MouseMode
                                                ? GalaxyControllerMode::ButtonMode
                                                : GalaxyControllerMode::MouseMode,
                                            now_us);
                res.toggle_mode = true;
            }
        }

        const u64 npad_filtered = p1_latch.FilterNpad(physical_npad_mask);
        const u32 pc_filtered = p1_latch.FilterPc(physical_pc_mask);

        if (p1_mode == GalaxyControllerMode::ButtonMode ||
            (config.routing_mode == GalaxyRoutingMode::EitherSwap &&
             swap_target == GalaxySwapTarget::Player2)) {
            prev_l3_recenter = false;
            prev_mmb_recenter = false;
            res.npad_buttons = npad_filtered | grip_extra_buttons;
            if (recenter_stage == GalaxyRecenterStage::SyncHold ||
                recenter_stage == GalaxyRecenterStage::FreezeAndCenter) {
                res.npad_buttons |= GalaxyNpadBits::R;
            }
            if (preset == GalaxyButtonPreset::JoyCon2Pair) {
                res.npad_buttons &= ~GalaxyNpadBits::Minus;
            }
            p1_pointer_primary_held = false;
            return res;
        }

        const u64 primary_act = config.p1_swap_jump_shoot ? GalaxyNpadBits::A : GalaxyNpadBits::ZR;
        const u64 secondary_act =
            config.p1_swap_jump_shoot ? GalaxyNpadBits::ZR : GalaxyNpadBits::A;

        u64 out_btns = npad_filtered | grip_extra_buttons;
        const bool l3_now = (npad_filtered & GalaxyNpadBits::StickL) != 0ULL;
        const bool l3_edge = l3_now && !prev_l3_recenter;
        prev_l3_recenter = l3_now;
        if (preset == GalaxyButtonPreset::JoyCon2Pair) {
            prev_mmb_recenter = false;
            out_btns &= ~(GalaxyNpadBits::RightSL | GalaxyNpadBits::RightSR | GalaxyNpadBits::R |
                          GalaxyNpadBits::ZR | GalaxyNpadBits::Y | GalaxyNpadBits::X |
                          GalaxyNpadBits::StickR | GalaxyNpadBits::Minus);
            out_btns |= grip_extra_buttons;
            if ((npad_filtered & GalaxyNpadBits::R) != 0ULL) {
                out_btns |= primary_act;
            }
            if ((npad_filtered & GalaxyNpadBits::ZR) != 0ULL) {
                out_btns |= secondary_act;
            }
            if ((npad_filtered & (GalaxyNpadBits::Y | GalaxyNpadBits::X | GalaxyNpadBits::StickR)) !=
                0ULL) {
                out_btns |= GalaxyNpadBits::Y;
            }
            if (l3_now) {
                out_btns &= ~GalaxyNpadBits::StickL;
                if (l3_edge) {
                    StartRecenterLocked(now_us);
                    res.trigger_recenter = true;
                }
            }
            p1_pointer_primary_held = (npad_filtered & GalaxyNpadBits::R) != 0ULL;
        } else {
            out_btns &= ~GalaxyNpadBits::Minus;
            if ((npad_filtered & GalaxyNpadBits::Minus) != 0ULL) {
                out_btns |= GalaxyNpadBits::Plus;
            }
            if (l3_now) {
                out_btns &= ~GalaxyNpadBits::StickL;
                if (l3_edge) {
                    StartRecenterLocked(now_us);
                    res.trigger_recenter = true;
                }
            }
            if ((pc_filtered & GalaxyRawBtn::Left) != 0u) {
                out_btns |= primary_act;
            }
            if ((pc_filtered & GalaxyRawBtn::Right) != 0u) {
                out_btns |= secondary_act;
            }
            if ((pc_filtered & GalaxyRawBtn::X1) != 0u) {
                out_btns |= GalaxyNpadBits::Y;
            }
            if ((pc_filtered & GalaxyRawBtn::X2) != 0u) {
                if (config.p1_mouse5_action == GalaxyMouse5Action::SwapP1P2) {
                    if (config.routing_mode == GalaxyRoutingMode::EitherSwap && !prev_x2_swap) {
                        prev_x2_swap = true;
                        TriggerSwapLocked(now_us);
                        res.trigger_swap = true;
                        if (config.chime_on_swap) {
                            do_swap_chime = true;
                            swap_chime_slot = (swap_target == GalaxySwapTarget::Player1)
                                                  ? GalaxySlotKind::P1Right
                                                  : GalaxySlotKind::P2CoStar;
                        }
                    }
                } else {
                    out_btns |= GalaxyNpadBits::B;
                }
            }
            const bool mmb_now = (pc_filtered & GalaxyRawBtn::Middle) != 0u;
            const bool mmb_edge = mmb_now && !prev_mmb_recenter;
            prev_mmb_recenter = mmb_now;
            if (mmb_now) {
                if (config.p1_three_button_mouse_mode) {
                    out_btns |= GalaxyNpadBits::Y;
                } else if (mmb_edge) {
                    StartRecenterLocked(now_us);
                    res.trigger_recenter = true;
                }
            }
            if (p1_wheel_up_until_us != 0 && now_us < p1_wheel_up_until_us) {
                out_btns |= GalaxyNpadBits::Up;
            }
            if (p1_wheel_down_until_us != 0 && now_us < p1_wheel_down_until_us) {
                out_btns |= GalaxyNpadBits::Down;
            }
            p1_pointer_primary_held = (pc_filtered & GalaxyRawBtn::Left) != 0u;
        }

        if (recenter_stage == GalaxyRecenterStage::FreezeAndCenter ||
            recenter_stage == GalaxyRecenterStage::SyncHold) {
            out_btns |= GalaxyNpadBits::R;
        }
        res.npad_buttons = out_btns;
    }

    if (do_swap_chime) {
        ChimeCallback cb;
        {
            std::scoped_lock lk{mutex};
            cb = chime_cb;
        }
        if (cb) {
            cb(swap_chime_slot);
        }
    }
    return res;
}

GalaxyP2MouseSnapshot GalaxyMouseModule::ConsumeP2Mouse(u64 now_us) {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    if (!IsGalaxyTitleId(active_title_id.load(std::memory_order_acquire)) ||
        (config.routing_mode != GalaxyRoutingMode::P2Only &&
         config.routing_mode != GalaxyRoutingMode::DualCoop &&
         config.routing_mode != GalaxyRoutingMode::EitherSwap)) {
        return {};
    }
    const bool active_target =
        (config.routing_mode != GalaxyRoutingMode::EitherSwap) ||
        (swap_target == GalaxySwapTarget::Player2);
    const s32 dx = active_target ? static_cast<s32>(std::trunc(p2_accum_dx)) : 0;
    const s32 dy = active_target ? static_cast<s32>(std::trunc(p2_accum_dy)) : 0;
    p2_accum_dx -= static_cast<f64>(dx);
    p2_accum_dy -= static_cast<f64>(dy);
    const bool spin_active = active_target && (p2_spin_pulse_until_us != 0) &&
                             (now_us < p2_spin_pulse_until_us);
    return GalaxyP2MouseSnapshot{
        .connected = p2_connected && active_target,
        .on_surface = p2_on_surface && active_target && window_focused,
        .delta_x = dx,
        .delta_y = dy,
        .buttons = active_target ? p2_buttons : 0u,
        .spin_pulse_active = spin_active,
    };
}

GalaxyP2MouseSnapshot GalaxyMouseModule::PeekP2MouseButtons(u64 now_us) const noexcept {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    if (!IsGalaxyTitleId(active_title_id.load(std::memory_order_acquire)) ||
        (config.routing_mode != GalaxyRoutingMode::P2Only &&
         config.routing_mode != GalaxyRoutingMode::DualCoop &&
         config.routing_mode != GalaxyRoutingMode::EitherSwap)) {
        return {};
    }
    const bool active_target =
        (config.routing_mode != GalaxyRoutingMode::EitherSwap) ||
        (swap_target == GalaxySwapTarget::Player2);
    const bool spin_active = active_target && (p2_spin_pulse_until_us != 0) &&
                             (now_us < p2_spin_pulse_until_us);
    return GalaxyP2MouseSnapshot{
        .connected = p2_connected && active_target,
        .on_surface = p2_on_surface && active_target && window_focused,
        .delta_x = 0,
        .delta_y = 0,
        .buttons = active_target ? p2_buttons : 0u,
        .spin_pulse_active = spin_active,
    };
}

u32 GalaxyMouseModule::GetP1RawPcButtons() const noexcept {
    std::scoped_lock lk{mutex};
    return (window_focused && pc_capture_enabled) ? last_p1_phys_pc : 0u;
}

void GalaxyMouseModule::SetP1GripButtons(bool gl, bool gr) noexcept {
    std::scoped_lock lk{mutex};
    p1_grip_gl = gl;
    p1_grip_gr = gr;
}

void GalaxyMouseModule::GetP1GripButtons(bool& out_gl, bool& out_gr) const noexcept {
    std::scoped_lock lk{mutex};
    out_gl = p1_grip_gl;
    out_gr = p1_grip_gr;
}

bool GalaxyMouseModule::GetHandheldTouchPointer(f32& out_norm_x, f32& out_norm_y,
                                                bool& out_pressed) const noexcept {
    out_norm_x = 0.5f;
    out_norm_y = 0.5f;
    out_pressed = false;
    std::scoped_lock lk{mutex};
    if (!IsGalaxyTitleId(active_title_id.load(std::memory_order_acquire)) ||
        !config.p1_handheld_touch_mode || config.routing_mode == GalaxyRoutingMode::Off ||
        p1_mode != GalaxyControllerMode::MouseMode) {
        return false;
    }
    const f32 myaw = EffectiveMaxYawDegLocked();
    const f32 mpitch = EffectiveMaxPitchDegLocked();
    out_norm_x = std::clamp(0.5f + (p1_yaw_deg / (2.0f * myaw)), 0.0f, 1.0f);
    out_norm_y = std::clamp(0.5f + (p1_pitch_deg / (2.0f * mpitch)), 0.0f, 1.0f);
    out_pressed = p1_pointer_primary_held;
    return true;
}

GalaxyRumbleSample GalaxyMouseModule::ProcessRumbleSample(std::size_t player_index, int side,
                                                          const GalaxyRumbleSample& in,
                                                          bool* out_should_fold_to_left,
                                                          u64 now_us) {
    if (out_should_fold_to_left != nullptr) {
        *out_should_fold_to_left = false;
    }
    if (!IsActiveForCurrentTitle() || player_index >= 2 || (side != 0 && side != 1)) {
        return in;
    }
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    auto& st = rumble_state[player_index][static_cast<std::size_t>(side)];
    if (!window_focused || st.pending_stop) {
        st.pending_stop = false;
        st.last_out = {};
        st.peak_high_amp = 0.0f;
        return {};
    }
    if (config.routing_mode == GalaxyRoutingMode::EitherSwap && config.rumble_follow_either_target) {
        const bool is_inactive_target =
            (swap_target == GalaxySwapTarget::Player1 && player_index == 1) ||
            (swap_target == GalaxySwapTarget::Player2 && player_index == 0);
        if (is_inactive_target) {
            st.last_out = {};
            st.peak_high_amp = 0.0f;
            return {};
        }
    }

    const f32 dt_ms = (st.last_update_us != 0 && now_us > st.last_update_us)
                          ? std::clamp(static_cast<f32>(now_us - st.last_update_us) / 1000.0f,
                                       0.5f, 100.0f)
                          : 15.0f;
    st.last_update_us = now_us;

    f32 target_desk = 0.0f;
    if (player_index == 0 && config.rumble_mouse_desk_mode &&
        p1_mode == GalaxyControllerMode::MouseMode) {
        target_desk = 1.0f;
    }
    const f32 step = dt_ms / 60.0f;
    if (st.desk_blend < target_desk) {
        st.desk_blend = std::min(target_desk, st.desk_blend + step);
    } else if (st.desk_blend > target_desk) {
        st.desk_blend = std::max(target_desk, st.desk_blend - step);
    }

    f32 high_amp = std::max(0.0f, in.high_amp);
    f32 high_freq = in.high_freq;
    if (high_amp > 0.05f && high_amp >= st.peak_high_amp) {
        st.peak_high_amp = high_amp;
        st.peak_high_freq = high_freq;
        st.peak_hold_until_us = now_us + kPeakHoldUs;
    } else if (now_us < st.peak_hold_until_us && high_amp < st.peak_high_amp) {
        high_amp = st.peak_high_amp;
        high_freq = st.peak_high_freq;
    } else {
        st.peak_high_amp = high_amp;
    }

    const f32 master_gain =
        static_cast<f32>(std::clamp(player_index == 0 ? config.rumble_p1_gain : config.rumble_p2_gain,
                                    0, 150)) /
        100.0f;
    const f32 lo_trim = static_cast<f32>(std::clamp(config.rumble_low_punch_trim, 0, 150)) / 100.0f;
    const f32 hi_trim = static_cast<f32>(std::clamp(config.rumble_high_crisp_trim, 0, 150)) / 100.0f;
    const f32 desk_lo = 1.0f + st.desk_blend * (config.rumble_mouse_low_band_scale - 1.0f);
    const f32 desk_hi = 1.0f + st.desk_blend * (config.rumble_mouse_high_band_scale - 1.0f);

    f32 bat_scale = 1.0f;
    if (config.rumble_low_battery_throttle) {
        const std::size_t bidx = (player_index == 1) ? 2 : static_cast<std::size_t>(side);
        if (slot_battery[bidx].connected && !slot_battery[bidx].charging &&
            slot_battery[bidx].percent <= 10) {
            bat_scale = 0.60f;
        }
    }

    GalaxyRumbleSample out{};
    out.low_amp = SoftLimitUnit(std::max(0.0f, in.low_amp) * master_gain * lo_trim * desk_lo * bat_scale);
    out.high_amp = SoftLimitUnit(high_amp * master_gain * hi_trim * desk_hi * bat_scale);
    out.low_freq = in.low_freq;
    out.high_freq = high_freq;

    const f32 ramp_alpha = std::clamp(dt_ms / 3.0f, 0.25f, 1.0f);
    if (out.low_amp > 0.0f && st.last_out.low_amp > 0.0f &&
        std::abs(out.low_amp - st.last_out.low_amp) > 0.35f) {
        out.low_amp = st.last_out.low_amp + (out.low_amp - st.last_out.low_amp) * ramp_alpha;
    }
    st.last_out = out;

    if (out_should_fold_to_left != nullptr && player_index == 0 && side == 1 &&
        config.rumble_fold_right_to_left &&
        ResolveP1PresetLocked(p1_using_jc2_optical) == GalaxyButtonPreset::JoyConPlusPcMouse) {
        *out_should_fold_to_left = true;
    }
    return out;
}

GalaxyRumbleSample GalaxyMouseModule::GetLastProcessedRumble(std::size_t player_index,
                                                             int side) const noexcept {
    if (player_index >= 2 || (side != 0 && side != 1)) {
        return {};
    }
    std::scoped_lock lk{mutex};
    return rumble_state[player_index][static_cast<std::size_t>(side)].last_out;
}

bool GalaxyMouseModule::ConsumePendingRumbleStop(std::size_t player_index, int side) {
    if (player_index >= 2 || (side != 0 && side != 1)) {
        return false;
    }
    std::scoped_lock lk{mutex};
    auto& flag = rumble_state[player_index][static_cast<std::size_t>(side)].pending_stop;
    const bool was = flag;
    flag = false;
    return was;
}

void GalaxyMouseModule::RequestRumbleStopAll() {
    std::scoped_lock lk{mutex};
    for (auto& p : rumble_state) {
        for (auto& s : p) {
            s.pending_stop = true;
            s.last_out = {};
            s.peak_high_amp = 0.0f;
        }
    }
}

void GalaxyMouseModule::SetRumbleForwardCallback(RumbleForwardCallback cb) {
    std::scoped_lock lk{mutex};
    rumble_forward_cb = std::move(cb);
}

bool GalaxyMouseModule::ShouldForwardP2RumbleToP1() const noexcept {
    if (!IsGalaxyTitleId(active_title_id.load(std::memory_order_acquire))) {
        return false;
    }
    std::scoped_lock lk{mutex};
    return config.routing_mode == GalaxyRoutingMode::EitherSwap &&
           config.rumble_follow_either_target && swap_target == GalaxySwapTarget::Player2 &&
           window_focused;
}

void GalaxyMouseModule::ForwardP2RumbleToP1(const GalaxyRumbleSample& sample) {
    RumbleForwardCallback cb;
    {
        std::scoped_lock lk{mutex};
        cb = rumble_forward_cb;
    }
    if (cb) {
        cb(sample);
    }
}

void GalaxyMouseModule::UpdateSlotBattery(GalaxySlotKind slot, u8 percent, bool charging,
                                          bool connected) {
    const std::size_t idx = static_cast<std::size_t>(slot);
    if (idx >= slot_battery.size()) {
        return;
    }
    static constexpr std::array<const char*, 3> kNames{"P1 Left Joy-Con 2", "P1 Right Joy-Con 2",
                                                       "P2 Co-Star"};
    std::scoped_lock lk{mutex};
    auto& b = slot_battery[idx];
    b.percent = std::min<u8>(percent, 100);
    b.charging = charging;
    b.connected = connected;
    if (!connected || charging || percent > 20) {
        b.warned_15 = false;
        b.warned_5 = false;
        return;
    }
    const u64 now = SteadyNowUs();
    if (percent <= 5 && !b.warned_5) {
        b.warned_5 = true;
        b.warned_15 = true;
        PushToastLocked(std::string(kNames[idx]) + " Battery Critical (" +
                            std::to_string(percent) + "%)",
                        4500, now);
    } else if (percent <= 15 && !b.warned_15) {
        b.warned_15 = true;
        PushToastLocked(std::string(kNames[idx]) + " Battery Low (" + std::to_string(percent) +
                            "%)",
                        3500, now);
    }
}

GalaxySlotBatteryState GalaxyMouseModule::GetSlotBattery(GalaxySlotKind slot) const {
    const std::size_t idx = static_cast<std::size_t>(slot);
    if (idx >= slot_battery.size()) {
        return {};
    }
    std::scoped_lock lk{mutex};
    return slot_battery[idx];
}

u8 GalaxyMouseModule::GetEffectiveLedPattern(std::size_t player_index, u8 base_pattern,
                                             u64 now_us) const noexcept {
    if (now_us == 0) {
        now_us = SteadyNowUs();
    }
    std::scoped_lock lk{mutex};
    if (led_flash_until_us != 0 && now_us < led_flash_until_us &&
        player_index == led_flash_player) {
        return 0x0Fu;
    }
    return base_pattern;
}

void GalaxyMouseModule::SetChimeCallback(ChimeCallback cb) {
    std::scoped_lock lk{mutex};
    chime_cb = std::move(cb);
}

void GalaxyMouseModule::RequestFinderChime(GalaxySlotKind slot) {
    ChimeCallback cb;
    {
        std::scoped_lock lk{mutex};
        cb = chime_cb;
    }
    if (cb) {
        cb(slot);
    }
}

GalaxyTelemetrySnapshot GalaxyMouseModule::GetTelemetrySnapshot() const {
    std::scoped_lock lk{mutex};
    const f32 myaw = EffectiveMaxYawDegLocked();
    const f32 mpitch = EffectiveMaxPitchDegLocked();
    return GalaxyTelemetrySnapshot{
        .active = IsGalaxyTitleId(active_title_id.load(std::memory_order_acquire)) &&
                  config.routing_mode != GalaxyRoutingMode::Off,
        .routing_mode = config.routing_mode,
        .p1_mode = p1_mode,
        .p2_mode = p2_mode,
        .swap_target = swap_target,
        .recenter_stage = recenter_stage,
        .gyro_locked = gyro_locked,
        .at_edge_x = p1_at_edge_x,
        .at_edge_y = p1_at_edge_y,
        .raw_dx = p1_last_raw_dx,
        .raw_dy = p1_last_raw_dy,
        .yaw_deg = p1_yaw_deg,
        .pitch_deg = p1_pitch_deg,
        .pointer_norm_x = std::clamp(0.5f + (p1_yaw_deg / (2.0f * myaw)), 0.0f, 1.0f),
        .pointer_norm_y = std::clamp(0.5f + (p1_pitch_deg / (2.0f * mpitch)), 0.0f, 1.0f),
        .handheld_touch_pressed = p1_pointer_primary_held,
        .desk_dampened = config.rumble_mouse_desk_mode &&
                         p1_mode == GalaxyControllerMode::MouseMode,
        .dropped_pkts = dropped_pkts,
        .battery = slot_battery,
        .rumble = {rumble_state[0][0].last_out, rumble_state[0][1].last_out,
                   rumble_state[1][1].last_out},
    };
}

void GalaxyMouseModule::ResetRuntimeForTest() {
    std::scoped_lock lk{mutex};
    config = {};
    active_title_id.store(0, std::memory_order_release);
    p1_mode = GalaxyControllerMode::ButtonMode;
    p2_mode = GalaxyControllerMode::MouseMode;
    swap_target = GalaxySwapTarget::Player1;
    gyro_locked = false;
    window_focused = true;
    pc_capture_enabled = true;
    p1_using_jc2_optical = false;
    p1_accum_raw_x = 0.0;
    p1_accum_raw_y = 0.0;
    p1_last_raw_dx = 0.0;
    p1_last_raw_dy = 0.0;
    p1_jitter_acc_x = 0.0;
    p1_jitter_acc_y = 0.0;
    p1_yaw_deg = 0.0f;
    p1_pitch_deg = 0.0f;
    p1_prev_yaw_deg = 0.0f;
    p1_prev_pitch_deg = 0.0f;
    p1_at_edge_x = false;
    p1_at_edge_y = false;
    p1_last_step_us = 0;
    p1_pointer_primary_held = false;
    p2_accum_dx = 0.0;
    p2_accum_dy = 0.0;
    p2_buttons = 0;
    p2_connected = false;
    p2_on_surface = false;
    p2_spin_pulse_until_us = 0;
    p1_pc_buttons = 0;
    p1_wheel_up_until_us = 0;
    p1_wheel_down_until_us = 0;
    recenter_stage = GalaxyRecenterStage::Idle;
    recenter_stage_until_us = 0;
    p1_latch.Reset();
    p2_latch.Reset();
    last_p1_phys_npad = 0;
    last_p1_phys_pc = 0;
    last_p2_phys_pc = 0;
    prev_capture = false;
    prev_gl = false;
    prev_gr = false;
    p1_grip_gl = false;
    p1_grip_gr = false;
    prev_minus_hotkey = false;
    prev_x2_swap = false;
    prev_l3_recenter = false;
    prev_mmb_recenter = false;
    handoff_blend_active = false;
    handoff_start_us = 0;
    last_virtual_quat = {};
    prev_output_quat = {};
    liftoff_suppress_active = false;
    liftoff_start_us = 0;
    auto_mouse_candidate_since_us = 0;
    rumble_state = {};
    dropped_pkts = 0;
    slot_battery = {};
    led_flash_until_us = 0;
    led_flash_player = 0;
    toasts.clear();
}

}
