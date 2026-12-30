// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "input_common/drivers/switch2_dsp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "sw2_input_bridge.h"

namespace InputCommon {
namespace {

constexpr f32 kPi = 3.14159265358979323846f;
constexpr f32 kDegToRad = kPi / 180.0f;
constexpr f32 kRadToDeg = 180.0f / kPi;
constexpr f32 kRevPerSecToDps = 360.0f;
constexpr f32 kDpsToRevPerSec = 1.0f / 360.0f;

constexpr f32 kAhrsAccelKp = 0.25f;
constexpr f32 kStationaryGyroLimitDps = 3.0f;
constexpr f32 kStationaryAccelTolG = 0.05f;
constexpr f32 kRuntimeBiasDwellS = 5.0f;
constexpr f32 kRuntimeBiasLimitDps = 5.0f;
constexpr f32 kMagRatioMin = 0.7f;
constexpr f32 kMagRatioMax = 1.3f;
constexpr f32 kMagRecoverySeconds = 1.0f;
constexpr f32 kHeadingCorrectionKp = 0.20f;
constexpr f32 kHeadingCorrectionMaxDps = 0.50f;
constexpr f32 kHeadingDeadbandDeg = 0.30f;

f32 WrapAnglePi(f32 a) noexcept {
    while (a > kPi) {
        a -= 2.0f * kPi;
    }
    while (a < -kPi) {
        a += 2.0f * kPi;
    }
    return a;
}

void NormalizeQuaternion(std::array<f32, 4>& q) noexcept {
    const f32 n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (n > 1e-6f && std::isfinite(n)) {
        const f32 inv = 1.0f / n;
        q[0] *= inv;
        q[1] *= inv;
        q[2] *= inv;
        q[3] *= inv;
    } else {
        q = {1.0f, 0.0f, 0.0f, 0.0f};
    }
}

}

Sw2OpticalMouseFilter::Profile Sw2OpticalMouseFilter::GetProfile(
    Sw2MouseStabilizer preset) noexcept {
    switch (preset) {
    case Sw2MouseStabilizer::Raw:
        return {0, 220, 1.00f, 0.0f};
    case Sw2MouseStabilizer::VStable:
        return {4, 48, 0.22f, 0.90f};
    case Sw2MouseStabilizer::Stable:
    default:
        return {2, 96, 0.45f, 0.35f};
    }
}

void Sw2OpticalMouseFilter::Reset() noexcept {
    seen = false;
    last_on_surface = false;
    last_active = false;
    prev_x = 0;
    prev_y = 0;
    filtered_dx = 0.0f;
    filtered_dy = 0.0f;
    backlog_x = 0.0f;
    backlog_y = 0.0f;
    frac_x = 0.0f;
    frac_y = 0.0f;
    last_report_us = 0;
    last_step_us = 0;
    lift_since_us = 0;
    upright_since_us = 0;
    last_optical_motion_us = 0;
    handoff_cooldown_until_us = 0;
    est_report_dt_us = 15'000.0f;
}

Sw2OpticalOutput Sw2OpticalMouseFilter::ProcessRaw(s16 raw_x, s16 raw_y, u16 quality_mq,
                                                   u16 surface_ms, bool is_right_side,
                                                   bool hybrid_overlay_active, u64 now_us,
                                                   const Sw2OpticalConfig& cfg) noexcept {
    Sw2OpticalInput in{};
    in.raw_x = raw_x;
    in.raw_y = raw_y;
    in.quality_mq = quality_mq;
    in.surface_ms = surface_ms;
    in.is_right_side = is_right_side;
    in.hybrid_overlay_active = hybrid_overlay_active;
    in.now_us = now_us;
    return ProcessRaw(in, cfg);
}

Sw2OpticalOutput Sw2OpticalMouseFilter::ProcessRaw(const Sw2OpticalInput& in,
                                                   const Sw2OpticalConfig& cfg) noexcept {
    constexpr u64 kExitDebounceUs = 150'000ULL;
    constexpr u64 kHandoffOpticalIdleUs = 250'000ULL;
    constexpr u64 kHandoffReenterCooldownUs = 300'000ULL;
    constexpr f32 kStickHandoffThreshold = 0.35f;

    if (!cfg.enabled || cfg.mode == Sw2MouseMode::Off) {
        Reset();
        return {};
    }
    if (cfg.mode == Sw2MouseMode::RightHybridOverlay &&
        (!in.is_right_side || !in.hybrid_overlay_active)) {
        Reset();
        return {};
    }

    const u16 enter_threshold = std::clamp<u16>(cfg.liftoff_threshold, 100u, 2500u);
    const u16 exit_threshold = static_cast<u16>(
        std::min<u32>(3000u, static_cast<u32>(enter_threshold) +
                                 std::max<u32>(80u, enter_threshold / 5u)));

    const bool quality_ok = (in.quality_mq < 4000u);
    bool rail_down_enter = true;
    bool upright_exit = false;
    if (in.has_accel) {
        const f32 norm = std::sqrt(in.accel_x * in.accel_x + in.accel_y * in.accel_y +
                                   in.accel_z * in.accel_z);
        if (norm > 0.5f && std::isfinite(norm)) {
            const f32 flat_ratio = std::abs(in.accel_z) / norm;
            rail_down_enter = flat_ratio < 0.85f;
            upright_exit = flat_ratio > 0.92f;
        }
    }

    const bool gamepad_handoff = (in.stick_magnitude >= kStickHandoffThreshold) || in.dpad_active;
    const s32 raw_dx_peek =
        seen ? static_cast<s32>(
                   static_cast<s16>(static_cast<u16>(in.raw_x) - static_cast<u16>(prev_x)))
             : 0;
    const s32 raw_dy_peek =
        seen ? static_cast<s32>(
                   static_cast<s16>(static_cast<u16>(in.raw_y) - static_cast<u16>(prev_y)))
             : 0;

    auto exit_mouse = [&]() -> Sw2OpticalOutput {
        seen = false;
        last_on_surface = false;
        last_active = false;
        prev_x = in.raw_x;
        prev_y = in.raw_y;
        filtered_dx = 0.0f;
        filtered_dy = 0.0f;
        backlog_x = 0.0f;
        backlog_y = 0.0f;
        frac_x = 0.0f;
        frac_y = 0.0f;
        lift_since_us = 0;
        upright_since_us = 0;
        return {false, false, 0, 0};
    };

    if (!last_active) {
        const bool cooldown_active =
            handoff_cooldown_until_us > 0 && in.now_us < handoff_cooldown_until_us;
        const bool surface_enter =
            (cfg.mode == Sw2MouseMode::AlwaysOn)
                ? true
                : (in.surface_ms < enter_threshold && quality_ok && rail_down_enter);
        if (!surface_enter || gamepad_handoff || cooldown_active) {
            return exit_mouse();
        }
        seen = true;
        last_on_surface = true;
        last_active = true;
        prev_x = in.raw_x;
        prev_y = in.raw_y;
        last_report_us = in.now_us;
        last_step_us = in.now_us;
        last_optical_motion_us = in.now_us;
        lift_since_us = 0;
        upright_since_us = 0;
        return {true, true, 0, 0};
    }

    if (std::abs(raw_dx_peek) > 2 || std::abs(raw_dy_peek) > 2) {
        last_optical_motion_us = in.now_us;
    }

    if (cfg.mode != Sw2MouseMode::AlwaysOn) {
        if (in.surface_ms >= exit_threshold) {
            const bool clearly_lifted =
                (!in.has_accel && in.surface_ms >= exit_threshold + 200u) ||
                (in.surface_ms >= exit_threshold + 400u);
            if (clearly_lifted) {
                return exit_mouse();
            }
            if (lift_since_us == 0) {
                lift_since_us = in.now_us;
            }
            if (in.now_us >= lift_since_us + kExitDebounceUs) {
                return exit_mouse();
            }
        } else {
            lift_since_us = 0;
        }

        if (upright_exit) {
            if (upright_since_us == 0) {
                upright_since_us = in.now_us;
            }
            if (in.now_us >= upright_since_us + kExitDebounceUs) {
                return exit_mouse();
            }
        } else {
            upright_since_us = 0;
        }

        const bool optical_idle =
            (in.surface_ms >= enter_threshold) ||
            (in.now_us >= last_optical_motion_us + kHandoffOpticalIdleUs);
        if (gamepad_handoff && optical_idle) {
            handoff_cooldown_until_us = in.now_us + kHandoffReenterCooldownUs;
            return exit_mouse();
        }
    }

    if (!seen) {
        seen = true;
        last_on_surface = true;
        last_active = true;
        prev_x = in.raw_x;
        prev_y = in.raw_y;
        last_report_us = in.now_us;
        last_step_us = in.now_us;
        return {true, true, 0, 0};
    }

    if (last_report_us > 0 && in.now_us > last_report_us) {
        const f32 dt =
            std::clamp(static_cast<f32>(in.now_us - last_report_us), 2'000.0f, 45'000.0f);
        est_report_dt_us = est_report_dt_us * 0.75f + dt * 0.25f;
    }
    last_report_us = in.now_us;

    s32 dx = raw_dx_peek;
    s32 dy = raw_dy_peek;
    prev_x = in.raw_x;
    prev_y = in.raw_y;

    const Profile profile = GetProfile(cfg.stabilizer);
    if (std::abs(dx) <= profile.deadzone) {
        dx = 0;
    }
    if (std::abs(dy) <= profile.deadzone) {
        dy = 0;
    }
    dx = std::clamp(dx, -profile.clamp, profile.clamp);
    dy = std::clamp(dy, -profile.clamp, profile.clamp);

    const s32 mag = std::abs(dx) + std::abs(dy);
    f32 alpha = profile.smoothing_alpha;
    if (mag >= 18) {
        alpha = std::min(1.0f, alpha + 0.20f);
    }
    if (mag >= 36) {
        alpha = std::min(1.0f, alpha + 0.20f);
    }

    filtered_dx += (static_cast<f32>(dx) - filtered_dx) * alpha;
    filtered_dy += (static_cast<f32>(dy) - filtered_dy) * alpha;

    const f32 sens = std::clamp(cfg.sensitivity_scale, 0.01f, 10.00f);
    const f32 scaled_x = filtered_dx * sens;
    const f32 scaled_y = filtered_dy * sens;

    last_on_surface = true;
    last_active = true;

    if (cfg.smoothing_1000hz) {
        backlog_x = std::clamp(backlog_x + scaled_x, -250.0f, 250.0f);
        backlog_y = std::clamp(backlog_y + scaled_y, -250.0f, 250.0f);
        return StepInterpolator(in.now_us, cfg);
    }

    frac_x += scaled_x;
    frac_y += scaled_y;
    s32 out_x = static_cast<s32>(std::trunc(frac_x));
    s32 out_y = static_cast<s32>(std::trunc(frac_y));
    if (std::abs(frac_x) < profile.min_step) {
        out_x = 0;
    }
    if (std::abs(frac_y) < profile.min_step) {
        out_y = 0;
    }
    frac_x -= static_cast<f32>(out_x);
    frac_y -= static_cast<f32>(out_y);
    return {true, true, out_x, out_y};
}

Sw2OpticalOutput Sw2OpticalMouseFilter::StepInterpolator(u64 now_us,
                                                         const Sw2OpticalConfig& cfg) noexcept {
    if (!last_active || !last_on_surface || !cfg.smoothing_1000hz) {
        return {last_active, last_on_surface, 0, 0};
    }

    const f32 dt_us = (last_step_us > 0 && now_us > last_step_us)
                          ? std::clamp(static_cast<f32>(now_us - last_step_us), 500.0f, 20'000.0f)
                          : 1'000.0f;
    last_step_us = now_us;

    if (last_report_us > 0 && now_us > last_report_us && (now_us - last_report_us) > 60'000ULL) {
        backlog_x *= 0.35f;
        backlog_y *= 0.35f;
        if (std::abs(backlog_x) < 1.0f) {
            backlog_x = 0.0f;
        }
        if (std::abs(backlog_y) < 1.0f) {
            backlog_y = 0.0f;
        }
    }

    const f32 fraction = std::clamp(dt_us / std::max(est_report_dt_us, 4'000.0f), 0.05f, 1.0f);
    const f32 step_x = backlog_x * fraction;
    const f32 step_y = backlog_y * fraction;
    backlog_x -= step_x;
    backlog_y -= step_y;

    frac_x += step_x;
    frac_y += step_y;
    const Profile profile = GetProfile(cfg.stabilizer);
    s32 out_x = static_cast<s32>(std::trunc(frac_x));
    s32 out_y = static_cast<s32>(std::trunc(frac_y));
    if (std::abs(frac_x) < profile.min_step) {
        out_x = 0;
    }
    if (std::abs(frac_y) < profile.min_step) {
        out_y = 0;
    }
    frac_x -= static_cast<f32>(out_x);
    frac_y -= static_cast<f32>(out_y);
    return {true, true, out_x, out_y};
}

void Sw2GyroProcessor::Reset() noexcept {
    q_wxyz = {1.0f, 0.0f, 0.0f, 0.0f};
    orientation_valid = false;
    mag_baseline_norm = 0.0f;
    mag_baseline_count = 0;
    mag_ref_yaw = 0.0f;
    mag_ref_valid = false;
    mag_confidence = 0.0f;
    mag_recovery_s = 0.0f;
    runtime_bias_dps = {0.0f, 0.0f, 0.0f};
    stationary_dwell_s = 0.0f;
}

void Sw2GyroProcessor::SetGyroCalibration(const Sw2GyroCalibration& cal) noexcept {
    gyro_cal = cal;
}

void Sw2GyroProcessor::SetMagCalibration(const Sw2MagCalibration& cal) noexcept {
    mag_cal = cal;
    mag_baseline_norm = 0.0f;
    mag_baseline_count = 0;
    mag_ref_valid = false;
}

std::array<f32, 3> Sw2GyroProcessor::RotateVectorWxyz(const std::array<f32, 4>& q,
                                                      const std::array<f32, 3>& v) noexcept {
    const f32 w = q[0];
    const f32 x = q[1];
    const f32 y = q[2];
    const f32 z = q[3];
    const f32 tx = 2.0f * (y * v[2] - z * v[1]);
    const f32 ty = 2.0f * (z * v[0] - x * v[2]);
    const f32 tz = 2.0f * (x * v[1] - y * v[0]);
    return {
        v[0] + w * tx + (y * tz - z * ty),
        v[1] + w * ty + (z * tx - x * tz),
        v[2] + w * tz + (x * ty - y * tx),
    };
}

f32 Sw2GyroProcessor::ApplySoftDeadzone(f32 value, f32 deadzone) noexcept {
    if (deadzone <= 0.0f) {
        return value;
    }
    if (value > deadzone) {
        return value - deadzone;
    }
    if (value < -deadzone) {
        return value + deadzone;
    }
    return 0.0f;
}

Sw2MotionSample Sw2GyroProcessor::Process(const Sw2MotionSample& raw, s16 mag_x, s16 mag_y,
                                          s16 mag_z, bool mag_valid,
                                          const Sw2GyroConfig& cfg) noexcept {
    const f32 dt = std::clamp(static_cast<f32>(raw.delta_us) * 1e-6f, 0.001f, 0.050f);

    std::array<f32, 3> gyro_dps{
        raw.gyro_x * kRevPerSecToDps - gyro_cal.bias_dps[0] - runtime_bias_dps[0],
        raw.gyro_y * kRevPerSecToDps - gyro_cal.bias_dps[1] - runtime_bias_dps[1],
        raw.gyro_z * kRevPerSecToDps - gyro_cal.bias_dps[2] - runtime_bias_dps[2],
    };

    const f32 accel_norm =
        std::sqrt(raw.accel_x * raw.accel_x + raw.accel_y * raw.accel_y + raw.accel_z * raw.accel_z);
    const f32 gyro_norm_dps =
        std::sqrt(gyro_dps[0] * gyro_dps[0] + gyro_dps[1] * gyro_dps[1] + gyro_dps[2] * gyro_dps[2]);

    const bool is_stationary =
        gyro_norm_dps < kStationaryGyroLimitDps && std::abs(accel_norm - 1.0f) < kStationaryAccelTolG;
    if (is_stationary) {
        stationary_dwell_s += dt;
        if (stationary_dwell_s >= kRuntimeBiasDwellS) {
            const f32 beta = std::clamp(dt * 0.125f, 0.0f, 0.05f);
            for (std::size_t i = 0; i < 3; ++i) {
                runtime_bias_dps[i] = std::clamp(
                    runtime_bias_dps[i] + gyro_dps[i] * beta, -kRuntimeBiasLimitDps,
                    kRuntimeBiasLimitDps);
            }
            gyro_dps = {
                raw.gyro_x * kRevPerSecToDps - gyro_cal.bias_dps[0] - runtime_bias_dps[0],
                raw.gyro_y * kRevPerSecToDps - gyro_cal.bias_dps[1] - runtime_bias_dps[1],
                raw.gyro_z * kRevPerSecToDps - gyro_cal.bias_dps[2] - runtime_bias_dps[2],
            };
        }
    } else {
        stationary_dwell_s = 0.0f;
    }

    if (!orientation_valid && accel_norm > 0.25f) {
        const f32 ax = -raw.accel_x / accel_norm;
        const f32 ay = -raw.accel_y / accel_norm;
        const f32 az = -raw.accel_z / accel_norm;
        const f32 roll = std::atan2(ay, az);
        const f32 pitch = std::atan2(-ax, std::sqrt(ay * ay + az * az));
        const f32 cr = std::cos(roll * 0.5f);
        const f32 sr = std::sin(roll * 0.5f);
        const f32 cp = std::cos(pitch * 0.5f);
        const f32 sp = std::sin(pitch * 0.5f);
        q_wxyz = {cr * cp, sr * cp, cr * sp, -sr * sp};
        NormalizeQuaternion(q_wxyz);
        orientation_valid = true;
    }

    std::array<f32, 3> omega_rad{
        gyro_dps[0] * kDegToRad,
        gyro_dps[1] * kDegToRad,
        gyro_dps[2] * kDegToRad,
    };

    if (orientation_valid && accel_norm > 0.6f && accel_norm < 1.4f) {
        const f32 ax = -raw.accel_x / accel_norm;
        const f32 ay = -raw.accel_y / accel_norm;
        const f32 az = -raw.accel_z / accel_norm;
        const f32 vx = 2.0f * (q_wxyz[1] * q_wxyz[3] - q_wxyz[0] * q_wxyz[2]);
        const f32 vy = 2.0f * (q_wxyz[0] * q_wxyz[1] + q_wxyz[2] * q_wxyz[3]);
        const f32 vz = q_wxyz[0] * q_wxyz[0] - q_wxyz[1] * q_wxyz[1] - q_wxyz[2] * q_wxyz[2] +
                       q_wxyz[3] * q_wxyz[3];
        const f32 ex = ay * vz - az * vy;
        const f32 ey = az * vx - ax * vz;
        const f32 ez = ax * vy - ay * vx;
        omega_rad[0] += kAhrsAccelKp * ex;
        omega_rad[1] += kAhrsAccelKp * ey;
        omega_rad[2] += kAhrsAccelKp * ez;
    }

    f32 yaw_corr_dps = 0.0f;
    if (cfg.mode == Sw2GyroMode::NineAxisAssist && mag_valid && mag_cal.valid &&
        orientation_valid) {
        const std::array<f32, 3> m_local{
            (static_cast<f32>(mag_x) - mag_cal.offset[0]) * mag_cal.scale[0],
            (static_cast<f32>(mag_y) - mag_cal.offset[1]) * mag_cal.scale[1],
            (static_cast<f32>(mag_z) - mag_cal.offset[2]) * mag_cal.scale[2],
        };
        const f32 m_norm =
            std::sqrt(m_local[0] * m_local[0] + m_local[1] * m_local[1] + m_local[2] * m_local[2]);
        if (m_norm > 1.0f) {
            if (mag_baseline_count < 30u) {
                mag_baseline_norm =
                    (mag_baseline_norm * static_cast<f32>(mag_baseline_count) + m_norm) /
                    static_cast<f32>(mag_baseline_count + 1u);
                ++mag_baseline_count;
            }
            const f32 ratio = (mag_baseline_norm > 1.0f) ? (m_norm / mag_baseline_norm) : 1.0f;
            const bool field_healthy = ratio >= kMagRatioMin && ratio <= kMagRatioMax;
            if (field_healthy) {
                mag_recovery_s = std::min(kMagRecoverySeconds, mag_recovery_s + dt);
                const f32 motion_gate =
                    (gyro_norm_dps <= 30.0f) ? 1.0f : std::max(0.25f, 30.0f / gyro_norm_dps);
                mag_confidence = (mag_recovery_s / kMagRecoverySeconds) * motion_gate;
                const auto m_world = RotateVectorWxyz(q_wxyz, m_local);
                const f32 horiz = std::hypot(m_world[0], m_world[1]);
                if (horiz > 1e-3f) {
                    const f32 measured_yaw = std::atan2(m_world[1], m_world[0]);
                    if (!mag_ref_valid) {
                        mag_ref_yaw = measured_yaw;
                        mag_ref_valid = true;
                    } else {
                        const f32 err_deg = WrapAnglePi(mag_ref_yaw - measured_yaw) * kRadToDeg;
                        if (std::abs(err_deg) > kHeadingDeadbandDeg) {
                            const f32 raw_corr =
                                std::clamp(err_deg * kHeadingCorrectionKp,
                                           -kHeadingCorrectionMaxDps, kHeadingCorrectionMaxDps);
                            yaw_corr_dps = raw_corr * mag_confidence;
                            omega_rad[2] += yaw_corr_dps * kDegToRad;
                        }
                    }
                }
            } else {
                mag_recovery_s = 0.0f;
                mag_confidence = 0.0f;
            }
        } else {
            mag_recovery_s = 0.0f;
            mag_confidence = 0.0f;
        }
    } else {
        mag_confidence = 0.0f;
    }

    const f32 qw = q_wxyz[0];
    const f32 qx = q_wxyz[1];
    const f32 qy = q_wxyz[2];
    const f32 qz = q_wxyz[3];
    const f32 half_dt = 0.5f * dt;
    q_wxyz[0] = qw + (-qx * omega_rad[0] - qy * omega_rad[1] - qz * omega_rad[2]) * half_dt;
    q_wxyz[1] = qx + (qw * omega_rad[0] + qy * omega_rad[2] - qz * omega_rad[1]) * half_dt;
    q_wxyz[2] = qy + (qw * omega_rad[1] - qx * omega_rad[2] + qz * omega_rad[0]) * half_dt;
    q_wxyz[3] = qz + (qw * omega_rad[2] + qx * omega_rad[1] - qy * omega_rad[0]) * half_dt;
    NormalizeQuaternion(q_wxyz);

    gyro_dps[2] += yaw_corr_dps;

    std::array<f32, 3> out_dps = gyro_dps;
    if (cfg.horizon_lock && orientation_valid) {
        const std::array<f32, 3> local{gyro_dps[0], 0.0f, gyro_dps[2]};
        const auto world = RotateVectorWxyz(q_wxyz, local);
        const auto forward_world = RotateVectorWxyz(q_wxyz, {0.0f, 1.0f, 0.0f});
        const f32 horiz_mag = std::hypot(forward_world[0], forward_world[1]);
        const std::array<f32, 3> right_horiz =
            (horiz_mag < 0.01f)
                ? std::array<f32, 3>{1.0f, 0.0f, 0.0f}
                : std::array<f32, 3>{forward_world[1] / horiz_mag, -forward_world[0] / horiz_mag,
                                     0.0f};
        const f32 pitch = world[0] * right_horiz[0] + world[1] * right_horiz[1];
        const f32 yaw = world[2];
        out_dps = {pitch, 0.0f, yaw};
    }

    const f32 dz_dps = std::max(0.0f, cfg.soft_deadzone_dps);
    if (dz_dps > 0.0f) {
        out_dps[0] = ApplySoftDeadzone(out_dps[0], dz_dps);
        out_dps[1] = ApplySoftDeadzone(out_dps[1], dz_dps);
        out_dps[2] = ApplySoftDeadzone(out_dps[2], dz_dps);
    }

    Sw2MotionSample out = raw;
    out.gyro_x = out_dps[0] * kDpsToRevPerSec;
    out.gyro_y = out_dps[1] * kDpsToRevPerSec;
    out.gyro_z = out_dps[2] * kDpsToRevPerSec;
    return out;
}

void Sw2DjgFusion::Reset() noexcept {
    left_active = true;
    right_active = true;
}

f32 Sw2DjgFusion::FuseAxis(f32 dominant, f32 sub, f32 sub_scale) noexcept {
    if ((dominant > 0.0f && sub > 0.0f) || (dominant < 0.0f && sub < 0.0f)) {
        f32 sub_scaled = sub * std::max(0.0f, sub_scale);
        if (std::abs(sub_scaled) > std::abs(dominant)) {
            sub_scaled = dominant;
        }
        return dominant + sub_scaled;
    }
    return dominant;
}

Sw2MotionSample Sw2DjgFusion::Fuse(const Sw2MotionSample& left, bool left_present,
                                   const Sw2MotionSample& right, bool right_present,
                                   const Sw2DjgConfig& cfg) const noexcept {
    const bool l_on = left_present && left_active;
    const bool r_on = right_present && right_active;
    if (!cfg.enabled) {
        if (cfg.dominant_side == Sw2DjgDominantSide::Left && left_present) {
            return left;
        }
        return right_present ? right : left;
    }
    if (l_on && !r_on) {
        return left;
    }
    if (r_on && !l_on) {
        return right;
    }
    if (!l_on && !r_on) {
        Sw2MotionSample zero{};
        zero.delta_us = right_present ? right.delta_us : left.delta_us;
        return zero;
    }

    if (cfg.dominant_side == Sw2DjgDominantSide::None) {
        Sw2MotionSample merged = right;
        merged.gyro_x = left.gyro_x + right.gyro_x;
        merged.gyro_y = left.gyro_y + right.gyro_y;
        merged.gyro_z = left.gyro_z + right.gyro_z;
        merged.accel_x = (left.accel_x + right.accel_x) * 0.5f;
        merged.accel_y = (left.accel_y + right.accel_y) * 0.5f;
        merged.accel_z = (left.accel_z + right.accel_z) * 0.5f;
        return merged;
    }

    const bool left_dom = cfg.dominant_side == Sw2DjgDominantSide::Left;
    const Sw2MotionSample& dom = left_dom ? left : right;
    const Sw2MotionSample& sub = left_dom ? right : left;
    Sw2MotionSample out = dom;
    out.gyro_x = FuseAxis(dom.gyro_x, sub.gyro_x, cfg.sub_scale);
    out.gyro_y = FuseAxis(dom.gyro_y, sub.gyro_y, cfg.sub_scale);
    out.gyro_z = FuseAxis(dom.gyro_z, sub.gyro_z, cfg.sub_scale);
    return out;
}

void Sw2DjgFusion::HandleTrigger(bool from_left, bool pressed, Sw2DjgConfig& cfg) noexcept {
    if (!pressed) {
        return;
    }
    switch (cfg.trigger_action) {
    case Sw2DjgTriggerAction::SingleSideToggle:
        if (from_left) {
            left_active = !left_active;
        } else {
            right_active = !right_active;
        }
        break;
    case Sw2DjgTriggerAction::SwitchDominantSide:
        cfg.dominant_side = (cfg.dominant_side == Sw2DjgDominantSide::Left)
                                ? Sw2DjgDominantSide::Right
                                : Sw2DjgDominantSide::Left;
        left_active = true;
        right_active = true;
        break;
    case Sw2DjgTriggerAction::SwitchGyroSide:
        if (cfg.dominant_side == Sw2DjgDominantSide::Left) {
            cfg.dominant_side = Sw2DjgDominantSide::Right;
            left_active = false;
            right_active = true;
        } else {
            cfg.dominant_side = Sw2DjgDominantSide::Left;
            left_active = true;
            right_active = false;
        }
        break;
    }
}

void Sw2ExtraButtonMapper::Reset() noexcept {
    prev_gl = false;
    prev_gr = false;
    prev_c = false;
}

Sw2ExtraButtonConfig Sw2ExtraButtonMapper::ConfigForPreset(Sw2ButtonPreset preset) noexcept {
    Sw2ExtraButtonConfig cfg{};
    switch (preset) {
    case Sw2ButtonPreset::Shooter:
        cfg.gl_action = Sw2ExtraButtonAction::BtnB;
        cfg.gr_action = Sw2ExtraButtonAction::BtnRStick;
        cfg.c_action = Sw2ExtraButtonAction::MouseSensCycle;
        break;
    case Sw2ButtonPreset::Action:
        cfg.gl_action = Sw2ExtraButtonAction::BtnL;
        cfg.gr_action = Sw2ExtraButtonAction::BtnR;
        cfg.c_action = Sw2ExtraButtonAction::DjgTrigger;
        break;
    case Sw2ButtonPreset::MouseHybrid:
        cfg.gl_action = Sw2ExtraButtonAction::BtnL;
        cfg.gr_action = Sw2ExtraButtonAction::BtnR;
        cfg.c_action = Sw2ExtraButtonAction::MouseRightOverlayToggle;
        break;
    case Sw2ButtonPreset::DefaultNative:
    default:
        break;
    }
    return cfg;
}

u32 Sw2ExtraButtonMapper::ActionToButtonMask(Sw2ExtraButtonAction action,
                                             u32 custom_chord) noexcept {
    switch (action) {
    case Sw2ExtraButtonAction::BtnA:
        return SW2_BTN_A;
    case Sw2ExtraButtonAction::BtnB:
        return SW2_BTN_B;
    case Sw2ExtraButtonAction::BtnX:
        return SW2_BTN_X;
    case Sw2ExtraButtonAction::BtnY:
        return SW2_BTN_Y;
    case Sw2ExtraButtonAction::BtnL:
        return SW2_BTN_L;
    case Sw2ExtraButtonAction::BtnR:
        return SW2_BTN_R;
    case Sw2ExtraButtonAction::BtnZL:
        return SW2_BTN_ZL;
    case Sw2ExtraButtonAction::BtnZR:
        return SW2_BTN_ZR;
    case Sw2ExtraButtonAction::BtnPlus:
        return SW2_BTN_PLUS;
    case Sw2ExtraButtonAction::BtnMinus:
        return SW2_BTN_MINUS;
    case Sw2ExtraButtonAction::BtnLStick:
        return SW2_BTN_L_STICK;
    case Sw2ExtraButtonAction::BtnRStick:
        return SW2_BTN_R_STICK;
    case Sw2ExtraButtonAction::BtnDUp:
        return SW2_BTN_UP;
    case Sw2ExtraButtonAction::BtnDDown:
        return SW2_BTN_DOWN;
    case Sw2ExtraButtonAction::BtnDLeft:
        return SW2_BTN_LEFT;
    case Sw2ExtraButtonAction::BtnDRight:
        return SW2_BTN_RIGHT;
    case Sw2ExtraButtonAction::BtnSL:
        return SW2_BTN_SL_L | SW2_BTN_SL_R;
    case Sw2ExtraButtonAction::BtnSR:
        return SW2_BTN_SR_L | SW2_BTN_SR_R;
    case Sw2ExtraButtonAction::CustomChord:
        return custom_chord;
    default:
        return 0u;
    }
}

Sw2ExtraButtonResult Sw2ExtraButtonMapper::Apply(u32 raw_buttons, bool is_left_controller,
                                                 const Sw2ExtraButtonConfig& cfg) noexcept {
    Sw2ExtraButtonResult res{};
    u32 out = raw_buttons;

    const bool gl = (raw_buttons & SW2_BTN_GL) != 0;
    const bool gr = (raw_buttons & SW2_BTN_GR) != 0;
    const bool c = (raw_buttons & SW2_BTN_C) != 0;

    const auto handle_extra = [&](bool pressed, bool prev, u32 native_bit,
                                  Sw2ExtraButtonAction action, u32 chord, bool from_left) {
        if (action == Sw2ExtraButtonAction::Native) {
            return;
        }
        out &= ~native_bit;
        if (action == Sw2ExtraButtonAction::DjgTrigger) {
            if (pressed && !prev) {
                res.djg_trigger_edge = true;
                res.djg_trigger_from_left = from_left;
            }
            return;
        }
        if (action == Sw2ExtraButtonAction::MouseSensCycle) {
            if (pressed && !prev) {
                res.mouse_sens_cycle_edge = true;
            }
            return;
        }
        if (action == Sw2ExtraButtonAction::MouseRightOverlayToggle) {
            if (pressed && !prev) {
                res.mouse_right_overlay_edge = true;
            }
            return;
        }
        if (action == Sw2ExtraButtonAction::MouseHandOverrideToggle) {
            if (pressed && !prev) {
                res.mouse_hand_override_edge = true;
            }
            return;
        }
        if (pressed) {
            const u32 mapped = ActionToButtonMask(action, chord);
            out |= mapped;
            res.injected_buttons |= mapped;
        }
    };

    handle_extra(gl, prev_gl, SW2_BTN_GL, cfg.gl_action, cfg.gl_chord_mask, true);
    handle_extra(gr, prev_gr, SW2_BTN_GR, cfg.gr_action, cfg.gr_chord_mask, false);
    handle_extra(c, prev_c, SW2_BTN_C, cfg.c_action, cfg.c_chord_mask, is_left_controller);

    prev_gl = gl;
    prev_gr = gr;
    prev_c = c;
    res.output_buttons = out;
    return res;
}

void StartGyroCalibration(Sw2CalibratorState& state, u64 now_us, u64 duration_us) noexcept {
    state.gyro_active = true;
    state.start_us = now_us;
    state.duration_us = duration_us;
    state.samples = 0;
    state.gyro_sum = {0.0, 0.0, 0.0};
}

bool FeedGyroCalibration(Sw2CalibratorState& state, f32 gx_dps, f32 gy_dps, f32 gz_dps, u64 now_us,
                         Sw2GyroCalibration& out_cal) noexcept {
    if (!state.gyro_active) {
        return false;
    }
    state.gyro_sum[0] += static_cast<double>(gx_dps);
    state.gyro_sum[1] += static_cast<double>(gy_dps);
    state.gyro_sum[2] += static_cast<double>(gz_dps);
    ++state.samples;
    if (now_us >= state.start_us + state.duration_us && state.samples > 0) {
        const double inv = 1.0 / static_cast<double>(state.samples);
        out_cal.bias_dps = {
            static_cast<f32>(state.gyro_sum[0] * inv),
            static_cast<f32>(state.gyro_sum[1] * inv),
            static_cast<f32>(state.gyro_sum[2] * inv),
        };
        state.gyro_active = false;
        return true;
    }
    return false;
}

void StartMagCalibration(Sw2CalibratorState& state, u64 now_us, u64 duration_us) noexcept {
    state.mag_active = true;
    state.start_us = now_us;
    state.duration_us = duration_us;
    state.samples = 0;
    state.mag_min = {1e9f, 1e9f, 1e9f};
    state.mag_max = {-1e9f, -1e9f, -1e9f};
    state.mag_has_sample = false;
}

bool FeedMagCalibration(Sw2CalibratorState& state, s16 mx, s16 my, s16 mz, bool mag_valid,
                        u64 now_us, Sw2MagCalibration& out_cal) noexcept {
    if (!state.mag_active) {
        return false;
    }
    if (mag_valid) {
        const std::array<f32, 3> v{static_cast<f32>(mx), static_cast<f32>(my),
                                   static_cast<f32>(mz)};
        for (std::size_t i = 0; i < 3; ++i) {
            state.mag_min[i] = std::min(state.mag_min[i], v[i]);
            state.mag_max[i] = std::max(state.mag_max[i], v[i]);
        }
        state.mag_has_sample = true;
        ++state.samples;
    }
    if (now_us >= state.start_us + state.duration_us) {
        state.mag_active = false;
        if (!state.mag_has_sample || state.samples < 10u) {
            return false;
        }
        std::array<f32, 3> radii{};
        for (std::size_t i = 0; i < 3; ++i) {
            out_cal.offset[i] = 0.5f * (state.mag_max[i] + state.mag_min[i]);
            radii[i] = std::max(1.0f, 0.5f * (state.mag_max[i] - state.mag_min[i]));
        }
        const f32 avg_r = (radii[0] + radii[1] + radii[2]) / 3.0f;
        for (std::size_t i = 0; i < 3; ++i) {
            out_cal.scale[i] = std::clamp(avg_r / radii[i], 0.5f, 2.0f);
        }
        out_cal.valid = true;
        return true;
    }
    return false;
}

std::string SerializeGyroCalibration(const Sw2GyroCalibration& cal) {
    char buf[96]{};
    std::snprintf(buf, sizeof(buf), "%.5f,%.5f,%.5f", cal.bias_dps[0], cal.bias_dps[1],
                  cal.bias_dps[2]);
    return std::string{buf};
}

bool ParseGyroCalibration(const std::string& text, Sw2GyroCalibration& out_cal) noexcept {
    if (text.empty()) {
        return false;
    }
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    if (std::sscanf(text.c_str(), "%f,%f,%f", &x, &y, &z) != 3) {
        return false;
    }
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
        return false;
    }
    out_cal.bias_dps = {x, y, z};
    return true;
}

std::string SerializeMagCalibration(const Sw2MagCalibration& cal) {
    char buf[160]{};
    std::snprintf(buf, sizeof(buf), "%.3f,%.3f,%.3f,%.5f,%.5f,%.5f", cal.offset[0], cal.offset[1],
                  cal.offset[2], cal.scale[0], cal.scale[1], cal.scale[2]);
    return std::string{buf};
}

bool ParseMagCalibration(const std::string& text, Sw2MagCalibration& out_cal) noexcept {
    if (text.empty()) {
        return false;
    }
    float ox = 0.0f;
    float oy = 0.0f;
    float oz = 0.0f;
    float sx = 1.0f;
    float sy = 1.0f;
    float sz = 1.0f;
    if (std::sscanf(text.c_str(), "%f,%f,%f,%f,%f,%f", &ox, &oy, &oz, &sx, &sy, &sz) != 6) {
        return false;
    }
    if (!std::isfinite(ox) || !std::isfinite(oy) || !std::isfinite(oz) || !std::isfinite(sx) ||
        !std::isfinite(sy) || !std::isfinite(sz)) {
        return false;
    }
    out_cal.offset = {ox, oy, oz};
    out_cal.scale = {std::clamp(sx, 0.5f, 2.0f), std::clamp(sy, 0.5f, 2.0f),
                     std::clamp(sz, 0.5f, 2.0f)};
    out_cal.valid = true;
    return true;
}

f32 SensitivityScaleForCycleStep(int step) noexcept {
    switch (step % 4) {
    case 1:
        return 0.50f;
    case 2:
        return 1.00f;
    case 3:
        return 1.75f;
    case 0:
    default:
        return 0.0f;
    }
}

void Sw2LinkStats::Reset() noexcept {
    last_us = 0;
    window_start_us = 0;
    window_sum_ms = 0.0;
    window_max_ms = 0.0f;
    window_count = 0;
    last_avg_ms = 0.0f;
    worst_per_sec.clear();
    stall_times_us.clear();
}

void Sw2LinkStats::RecordReport(u64 now_us) {
    if (last_us == 0) {
        last_us = now_us;
        window_start_us = now_us;
        return;
    }
    if (now_us <= last_us) {
        return;
    }
    const f32 gap_ms = static_cast<f32>(now_us - last_us) * 0.001f;
    last_us = now_us;

    window_sum_ms += static_cast<f64>(gap_ms);
    ++window_count;
    if (gap_ms > window_max_ms) {
        window_max_ms = gap_ms;
    }
    if (gap_ms >= kStallThresholdMs) {
        stall_times_us.push_back(now_us);
    }

    if (now_us >= window_start_us + 1'000'000ULL) {
        last_avg_ms = (window_count > 0)
                          ? static_cast<f32>(window_sum_ms / static_cast<f64>(window_count))
                          : 0.0f;
        worst_per_sec.push_back(window_max_ms);
        while (worst_per_sec.size() > 10) {
            worst_per_sec.pop_front();
        }
        window_sum_ms = 0.0;
        window_max_ms = 0.0f;
        window_count = 0;
        window_start_us = now_us;
    }
}

Sw2LinkTelemetry Sw2LinkStats::Read(u64 now_us) {
    while (!stall_times_us.empty() && now_us > stall_times_us.front() + 60'000'000ULL) {
        stall_times_us.pop_front();
    }
    f32 worst = window_max_ms;
    for (const f32 w : worst_per_sec) {
        if (w > worst) {
            worst = w;
        }
    }
    const f32 avg = (last_avg_ms > 0.0f)
                        ? last_avg_ms
                        : ((window_count > 0)
                               ? static_cast<f32>(window_sum_ms / static_cast<f64>(window_count))
                               : 0.0f);
    return {
        .avg_gap_ms = avg,
        .worst_gap_ms = worst,
        .stalls_per_min = static_cast<u32>(stall_times_us.size()),
    };
}

void Sw2PairComboDetector::Reset() noexcept {
    sl_sr_since_us = 0;
    lr_since_us = 0;
    dual_since_us = 0;
    sl_sr_fired = false;
    lr_fired = false;
    dual_fired = false;
}

Sw2PairComboEvent Sw2PairComboDetector::Update(u32 buttons, bool is_joycon_left,
                                               bool is_joycon_right, bool partner_lr_held,
                                               u64 now_us) noexcept {
    if (is_joycon_left || is_joycon_right) {
        const u32 sl_mask = is_joycon_left ? SW2_BTN_SL_L : SW2_BTN_SL_R;
        const u32 sr_mask = is_joycon_left ? SW2_BTN_SR_L : SW2_BTN_SR_R;
        const bool sl_sr = (buttons & sl_mask) != 0 && (buttons & sr_mask) != 0;
        if (sl_sr) {
            if (sl_sr_since_us == 0) {
                sl_sr_since_us = now_us;
            } else if (!sl_sr_fired && now_us >= sl_sr_since_us + kHoldDurationUs) {
                sl_sr_fired = true;
                return Sw2PairComboEvent::SidewaysSingle;
            }
        } else {
            sl_sr_since_us = 0;
            sl_sr_fired = false;
        }

        const u32 shoulder_mask = is_joycon_left ? SW2_BTN_L : SW2_BTN_R;
        const bool dual_held = ((buttons & shoulder_mask) != 0) && partner_lr_held && !sl_sr;
        if (dual_held) {
            if (dual_since_us == 0) {
                dual_since_us = now_us;
            } else if (!dual_fired && now_us >= dual_since_us + kHoldDurationUs) {
                dual_fired = true;
                return Sw2PairComboEvent::DualPair;
            }
        } else {
            dual_since_us = 0;
            dual_fired = false;
        }
        return Sw2PairComboEvent::None;
    }

    const bool lr = (buttons & SW2_BTN_L) != 0 && (buttons & SW2_BTN_R) != 0;
    if (lr) {
        if (lr_since_us == 0) {
            lr_since_us = now_us;
        } else if (!lr_fired && now_us >= lr_since_us + kHoldDurationUs) {
            lr_fired = true;
            return Sw2PairComboEvent::ProFullKey;
        }
    } else {
        lr_since_us = 0;
        lr_fired = false;
    }
    return Sw2PairComboEvent::None;
}

}
