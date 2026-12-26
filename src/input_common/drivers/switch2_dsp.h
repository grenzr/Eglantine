// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <string>

#include "common/common_types.h"

namespace InputCommon {

enum class Sw2MouseMode : int {
    Off = 0,
    AutoSurface = 1,
    AlwaysOn = 2,
    RightHybridOverlay = 3,
};

enum class Sw2MouseStabilizer : int {
    Raw = 0,
    Stable = 1,
    VStable = 2,
};

enum class Sw2GyroMode : int {
    SixAxisOnly = 0,
    NineAxisAssist = 1,
};

enum class Sw2DjgDominantSide : int {
    Left = 0,
    Right = 1,
    None = 2,
};

enum class Sw2DjgTriggerAction : int {
    SwitchDominantSide = 0,
    SwitchGyroSide = 1,
    SingleSideToggle = 2,
};

enum class Sw2ExtraButtonAction : int {
    Native = 0,
    BtnA = 1,
    BtnB = 2,
    BtnX = 3,
    BtnY = 4,
    BtnL = 5,
    BtnR = 6,
    BtnZL = 7,
    BtnZR = 8,
    BtnPlus = 9,
    BtnMinus = 10,
    BtnLStick = 11,
    BtnRStick = 12,
    BtnDUp = 13,
    BtnDDown = 14,
    BtnDLeft = 15,
    BtnDRight = 16,
    BtnSL = 17,
    BtnSR = 18,
    CustomChord = 19,
    DjgTrigger = 20,
    MouseSensCycle = 21,
    MouseRightOverlayToggle = 22,
    MouseHandOverrideToggle = 23,
};

enum class Sw2ButtonPreset : int {
    DefaultNative = 0,
    Shooter = 1,
    Action = 2,
    MouseHybrid = 3,
};

struct Sw2OpticalConfig {
    bool enabled{true};
    Sw2MouseMode mode{Sw2MouseMode::AutoSurface};
    Sw2MouseStabilizer stabilizer{Sw2MouseStabilizer::Stable};
    bool smoothing_1000hz{true};
    u16 liftoff_threshold{1000};
    f32 sensitivity_scale{1.0f};
};

struct Sw2OpticalInput {
    s16 raw_x{0};
    s16 raw_y{0};
    u16 quality_mq{0};
    u16 surface_ms{0};
    bool is_right_side{true};
    bool hybrid_overlay_active{false};
    u64 now_us{0};
    f32 accel_x{0.0f};
    f32 accel_y{0.0f};
    f32 accel_z{0.0f};
    bool has_accel{false};
    f32 stick_magnitude{0.0f};
    bool dpad_active{false};
};

struct Sw2OpticalOutput {
    bool active{false};
    bool on_surface{false};
    s32 dx{0};
    s32 dy{0};
};

class Sw2OpticalMouseFilter {
public:
    void Reset() noexcept;

    Sw2OpticalOutput ProcessRaw(s16 raw_x, s16 raw_y, u16 quality_mq, u16 surface_ms,
                                bool is_right_side, bool hybrid_overlay_active,
                                u64 now_us, const Sw2OpticalConfig& cfg) noexcept;

    Sw2OpticalOutput ProcessRaw(const Sw2OpticalInput& in,
                                const Sw2OpticalConfig& cfg) noexcept;

    Sw2OpticalOutput StepInterpolator(u64 now_us, const Sw2OpticalConfig& cfg) noexcept;

    bool IsOnSurface() const noexcept {
        return last_on_surface;
    }

private:
    struct Profile {
        s32 deadzone;
        s32 clamp;
        f32 smoothing_alpha;
        f32 min_step;
    };

    static Profile GetProfile(Sw2MouseStabilizer preset) noexcept;

    bool seen{false};
    bool last_on_surface{false};
    bool last_active{false};
    s16 prev_x{0};
    s16 prev_y{0};
    f32 filtered_dx{0.0f};
    f32 filtered_dy{0.0f};
    f32 backlog_x{0.0f};
    f32 backlog_y{0.0f};
    f32 frac_x{0.0f};
    f32 frac_y{0.0f};
    u64 last_report_us{0};
    u64 last_step_us{0};
    u64 lift_since_us{0};
    u64 upright_since_us{0};
    u64 last_optical_motion_us{0};
    u64 handoff_cooldown_until_us{0};
    f32 est_report_dt_us{15'000.0f};
};

struct Sw2GyroConfig {
    Sw2GyroMode mode{Sw2GyroMode::NineAxisAssist};
    bool horizon_lock{false};
    f32 soft_deadzone_dps{0.0f};
};

struct Sw2GyroCalibration {
    std::array<f32, 3> bias_dps{0.0f, 0.0f, 0.0f};
};

struct Sw2MagCalibration {
    std::array<f32, 3> offset{0.0f, 0.0f, 0.0f};
    std::array<f32, 3> scale{1.0f, 1.0f, 1.0f};
    bool valid{false};
};

struct Sw2MotionSample {
    f32 accel_x{0.0f};
    f32 accel_y{0.0f};
    f32 accel_z{0.0f};
    f32 gyro_x{0.0f};
    f32 gyro_y{0.0f};
    f32 gyro_z{0.0f};
    u64 delta_us{15'000};
};

class Sw2GyroProcessor {
public:
    void Reset() noexcept;
    void SetGyroCalibration(const Sw2GyroCalibration& cal) noexcept;
    void SetMagCalibration(const Sw2MagCalibration& cal) noexcept;

    Sw2MotionSample Process(const Sw2MotionSample& raw, s16 mag_x, s16 mag_y, s16 mag_z,
                            bool mag_valid, const Sw2GyroConfig& cfg) noexcept;

    f32 GetMagConfidence() const noexcept {
        return mag_confidence;
    }

    const std::array<f32, 4>& GetOrientationWxyz() const noexcept {
        return q_wxyz;
    }

private:
    static std::array<f32, 3> RotateVectorWxyz(const std::array<f32, 4>& q,
                                               const std::array<f32, 3>& v) noexcept;
    static f32 ApplySoftDeadzone(f32 value, f32 deadzone) noexcept;

    Sw2GyroCalibration gyro_cal{};
    Sw2MagCalibration mag_cal{};
    std::array<f32, 4> q_wxyz{1.0f, 0.0f, 0.0f, 0.0f};
    bool orientation_valid{false};
    f32 mag_baseline_norm{0.0f};
    u32 mag_baseline_count{0};
    f32 mag_ref_yaw{0.0f};
    bool mag_ref_valid{false};
    f32 mag_confidence{0.0f};
    f32 mag_recovery_s{0.0f};
    std::array<f32, 3> runtime_bias_dps{0.0f, 0.0f, 0.0f};
    f32 stationary_dwell_s{0.0f};
};

struct Sw2DjgConfig {
    bool enabled{false};
    Sw2DjgDominantSide dominant_side{Sw2DjgDominantSide::Right};
    Sw2DjgTriggerAction trigger_action{Sw2DjgTriggerAction::SwitchDominantSide};
    f32 sub_scale{1.0f};
};

class Sw2DjgFusion {
public:
    void Reset() noexcept;

    static f32 FuseAxis(f32 dominant, f32 sub, f32 sub_scale) noexcept;

    Sw2MotionSample Fuse(const Sw2MotionSample& left, bool left_present,
                         const Sw2MotionSample& right, bool right_present,
                         const Sw2DjgConfig& cfg) const noexcept;

    void HandleTrigger(bool from_left, bool pressed, Sw2DjgConfig& cfg) noexcept;

    bool IsLeftActive() const noexcept {
        return left_active;
    }

    bool IsRightActive() const noexcept {
        return right_active;
    }

private:
    bool left_active{true};
    bool right_active{true};
};

struct Sw2ExtraButtonConfig {
    Sw2ExtraButtonAction gl_action{Sw2ExtraButtonAction::Native};
    Sw2ExtraButtonAction gr_action{Sw2ExtraButtonAction::Native};
    Sw2ExtraButtonAction c_action{Sw2ExtraButtonAction::Native};
    u32 gl_chord_mask{0};
    u32 gr_chord_mask{0};
    u32 c_chord_mask{0};
};

struct Sw2ExtraButtonResult {
    u32 output_buttons{0};
    u32 injected_buttons{0};
    bool djg_trigger_edge{false};
    bool djg_trigger_from_left{false};
    bool mouse_sens_cycle_edge{false};
    bool mouse_right_overlay_edge{false};
    bool mouse_hand_override_edge{false};
};

class Sw2ExtraButtonMapper {
public:
    void Reset() noexcept;

    static Sw2ExtraButtonConfig ConfigForPreset(Sw2ButtonPreset preset) noexcept;
    static u32 ActionToButtonMask(Sw2ExtraButtonAction action, u32 custom_chord) noexcept;

    Sw2ExtraButtonResult Apply(u32 raw_buttons, bool is_left_controller,
                               const Sw2ExtraButtonConfig& cfg) noexcept;

private:
    bool prev_gl{false};
    bool prev_gr{false};
    bool prev_c{false};
};

struct Sw2CalibratorState {
    bool gyro_active{false};
    bool mag_active{false};
    u64 start_us{0};
    u64 duration_us{0};
    u32 samples{0};
    std::array<double, 3> gyro_sum{0.0, 0.0, 0.0};
    std::array<f32, 3> mag_min{1e9f, 1e9f, 1e9f};
    std::array<f32, 3> mag_max{-1e9f, -1e9f, -1e9f};
    bool mag_has_sample{false};
};

void StartGyroCalibration(Sw2CalibratorState& state, u64 now_us,
                          u64 duration_us = 2'000'000ULL) noexcept;
bool FeedGyroCalibration(Sw2CalibratorState& state, f32 gx_dps, f32 gy_dps, f32 gz_dps,
                         u64 now_us, Sw2GyroCalibration& out_cal) noexcept;

void StartMagCalibration(Sw2CalibratorState& state, u64 now_us,
                         u64 duration_us = 7'000'000ULL) noexcept;
bool FeedMagCalibration(Sw2CalibratorState& state, s16 mx, s16 my, s16 mz, bool mag_valid,
                        u64 now_us, Sw2MagCalibration& out_cal) noexcept;

std::string SerializeGyroCalibration(const Sw2GyroCalibration& cal);
bool ParseGyroCalibration(const std::string& text, Sw2GyroCalibration& out_cal) noexcept;

std::string SerializeMagCalibration(const Sw2MagCalibration& cal);
bool ParseMagCalibration(const std::string& text, Sw2MagCalibration& out_cal) noexcept;

f32 SensitivityScaleForCycleStep(int step) noexcept;

struct Sw2LinkTelemetry {
    f32 avg_gap_ms{0.0f};
    f32 worst_gap_ms{0.0f};
    u32 stalls_per_min{0};
};

class Sw2LinkStats {
public:
    static constexpr f32 kStallThresholdMs = 50.0f;

    void Reset() noexcept;
    void RecordReport(u64 now_us);
    Sw2LinkTelemetry Read(u64 now_us);

private:
    u64 last_us{0};
    u64 window_start_us{0};
    f64 window_sum_ms{0.0};
    f32 window_max_ms{0.0f};
    u32 window_count{0};
    f32 last_avg_ms{0.0f};
    std::deque<f32> worst_per_sec;
    std::deque<u64> stall_times_us;
};

enum class Sw2PairComboEvent : int {
    None = 0,
    DualPair = 1,
    SidewaysSingle = 2,
    ProFullKey = 3,
};

class Sw2PairComboDetector {
public:
    static constexpr u64 kHoldDurationUs = 400'000ULL;

    void Reset() noexcept;
    Sw2PairComboEvent Update(u32 buttons, bool is_joycon_left, bool is_joycon_right,
                             bool partner_lr_held, u64 now_us) noexcept;

private:
    u64 sl_sr_since_us{0};
    u64 lr_since_us{0};
    u64 dual_since_us{0};
    bool sl_sr_fired{false};
    bool lr_fired{false};
    bool dual_fired{false};
};

}
