// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>

#include "common/common_types.h"
#include "common/vector_math.h"

namespace Common::Input {

inline constexpr u64 kGalaxy1BaseTitleId = 0x010099C022B96000ULL;
inline constexpr u64 kGalaxy1Sw2TitleId = 0x040099C022B96000ULL;
inline constexpr u64 kGalaxy2BaseTitleId = 0x0100FD8022DAA000ULL;
inline constexpr u64 kGalaxy2Sw2TitleId = 0x0400FD8022DAA000ULL;

inline bool IsGalaxyTitleId(u64 title_id) noexcept {
    return title_id == kGalaxy1BaseTitleId || title_id == kGalaxy1Sw2TitleId ||
           title_id == kGalaxy2BaseTitleId || title_id == kGalaxy2Sw2TitleId;
}

inline bool IsGalaxy1TitleId(u64 title_id) noexcept {
    return title_id == kGalaxy1BaseTitleId || title_id == kGalaxy1Sw2TitleId;
}

inline bool IsGalaxy2TitleId(u64 title_id) noexcept {
    return title_id == kGalaxy2BaseTitleId || title_id == kGalaxy2Sw2TitleId;
}

enum class GalaxyRoutingMode : int {
    Off = 0,
    P1Only = 1,
    P2Only = 2,
    DualCoop = 3,
    EitherSwap = 4,
};

enum class GalaxyButtonPreset : int {
    Auto = 0,
    JoyCon2Pair = 1,
    JoyConPlusPcMouse = 2,
};

enum class GalaxyMouse5Action : int {
    MenuBackB = 0,
    SwapP1P2 = 1,
};

enum class GalaxyGripAction : int {
    Passthrough = 0,
    SpinY = 1,
    RecenterR = 2,
    ToggleMouseButton = 3,
    ToggleGyroLock = 4,
    SwapP1P2 = 5,
};

enum class GalaxyControllerMode : int {
    MouseMode = 0,
    ButtonMode = 1,
};

enum class GalaxyRecenterStage : int {
    Idle = 0,
    FreezeAndCenter = 1,
    SyncHold = 2,
    Release = 3,
};

enum class GalaxySwapTarget : int {
    Player1 = 0,
    Player2 = 1,
};

enum class GalaxySlotKind : int {
    P1Left = 0,
    P1Right = 1,
    P2CoStar = 2,
};

namespace GalaxyNpadBits {
inline constexpr u64 A = 1ULL << 0;
inline constexpr u64 B = 1ULL << 1;
inline constexpr u64 X = 1ULL << 2;
inline constexpr u64 Y = 1ULL << 3;
inline constexpr u64 StickL = 1ULL << 4;
inline constexpr u64 StickR = 1ULL << 5;
inline constexpr u64 L = 1ULL << 6;
inline constexpr u64 R = 1ULL << 7;
inline constexpr u64 ZL = 1ULL << 8;
inline constexpr u64 ZR = 1ULL << 9;
inline constexpr u64 Plus = 1ULL << 10;
inline constexpr u64 Minus = 1ULL << 11;
inline constexpr u64 Left = 1ULL << 12;
inline constexpr u64 Up = 1ULL << 13;
inline constexpr u64 Right = 1ULL << 14;
inline constexpr u64 Down = 1ULL << 15;
inline constexpr u64 LeftSL = 1ULL << 24;
inline constexpr u64 LeftSR = 1ULL << 25;
inline constexpr u64 RightSL = 1ULL << 26;
inline constexpr u64 RightSR = 1ULL << 27;
}

namespace GalaxyRawBtn {
inline constexpr u32 Left = 1u << 0;
inline constexpr u32 Right = 1u << 1;
inline constexpr u32 Middle = 1u << 2;
inline constexpr u32 X1 = 1u << 3;
inline constexpr u32 X2 = 1u << 4;
}

struct GalaxyQuat {
    f32 w{1.0f};
    f32 x{0.0f};
    f32 y{0.0f};
    f32 z{0.0f};

    [[nodiscard]] GalaxyQuat Normalized() const noexcept;
    [[nodiscard]] static GalaxyQuat FromYawPitchRoll(f32 yaw_rad, f32 pitch_rad,
                                                     f32 roll_rad) noexcept;
    [[nodiscard]] static GalaxyQuat FromOrientationMatrix(
        const std::array<Common::Vec<f32, 3>, 3>& m) noexcept;
    [[nodiscard]] std::array<Common::Vec<f32, 3>, 3> ToOrientationMatrix() const noexcept;
    [[nodiscard]] static GalaxyQuat Slerp(const GalaxyQuat& a, const GalaxyQuat& b,
                                          f32 t) noexcept;
    [[nodiscard]] static Common::Vec<f32, 3> AngularVelocityBetween(const GalaxyQuat& from,
                                                                    const GalaxyQuat& to,
                                                                    f32 dt_s) noexcept;
};

struct GalaxyMouseConfig {
    GalaxyRoutingMode routing_mode{GalaxyRoutingMode::Off};
    std::string p1_mouse_device_id;
    std::string p1_mouse_device_label;
    std::string p2_mouse_device_id;
    std::string p2_mouse_device_label;
    int p2_sens{100};
    bool either_recenter_on_return{false};
    int swap_hotkey_qt{0x01000037};
    int mode_toggle_hotkey_qt{'M'};

    int p1_jc2_sens{100};
    int p1_pc_sens{100};
    int p1_sens_x{100};
    int p1_sens_y{100};
    bool p1_invert_x{false};
    bool p1_invert_y{false};
    bool p1_aspect_ratio_lock{true};
    f32 p1_deadzone{0.0f};
    f32 max_yaw_deg{26.0f};
    f32 max_pitch_deg{15.0f};
    f32 edge_margin_x_deg{0.0f};
    f32 edge_margin_y_deg{0.0f};
    int recenter_hold_ms{65};
    bool p1_auto_recenter_on_mouse_enter{true};
    bool p1_handheld_touch_mode{false};

    GalaxyButtonPreset p1_button_preset{GalaxyButtonPreset::Auto};
    bool p1_swap_jump_shoot{false};
    bool p1_three_button_mouse_mode{false};
    GalaxyMouse5Action p1_mouse5_action{GalaxyMouse5Action::MenuBackB};
    GalaxyGripAction gl_action{GalaxyGripAction::Passthrough};
    GalaxyGripAction gr_action{GalaxyGripAction::Passthrough};

    int handoff_slerp_ms{150};
    int liftoff_suppress_ms{220};
    int auto_mouse_debounce_ms{300};
    bool p1_left_jc_imu_fallback{true};
    bool p1_left_jc_tilt_invert_roll{false};
    bool p1_left_jc_tilt_invert_pitch{false};

    bool rumble_mouse_desk_mode{true};
    f32 rumble_mouse_low_band_scale{0.35f};
    f32 rumble_mouse_high_band_scale{0.85f};
    bool rumble_fold_right_to_left{true};
    bool rumble_follow_either_target{true};
    int rumble_p1_gain{100};
    int rumble_p2_gain{100};
    int rumble_low_punch_trim{100};
    int rumble_high_crisp_trim{100};
    bool rumble_low_battery_throttle{true};

    bool led_flash_on_swap{true};
    bool chime_on_slot_bind{true};
    bool chime_on_swap{false};
    bool show_calibration_overlay{false};
    bool show_hud_toasts{true};

    [[nodiscard]] bool HasDuplicateCoopDevice() const noexcept {
        return routing_mode == GalaxyRoutingMode::DualCoop && !p1_mouse_device_id.empty() &&
               p1_mouse_device_id == p2_mouse_device_id;
    }

    [[nodiscard]] std::string Serialize() const;
    static GalaxyMouseConfig Deserialize(const std::string& text);
};

struct GalaxyButtonLatch {
    u64 suppressed_mask{0};
    u32 suppressed_pc_mask{0};

    void Engage(u64 current_npad_mask, u32 current_pc_mask) noexcept;
    [[nodiscard]] u64 FilterNpad(u64 current_npad_mask) noexcept;
    [[nodiscard]] u32 FilterPc(u32 current_pc_mask) noexcept;
    void Reset() noexcept;
};

struct GalaxyRumbleSample {
    f32 low_amp{0.0f};
    f32 low_freq{160.0f};
    f32 high_amp{0.0f};
    f32 high_freq{320.0f};
};

struct GalaxySlotBatteryState {
    u8 percent{100};
    bool charging{false};
    bool connected{false};
    bool warned_15{false};
    bool warned_5{false};
};

struct GalaxyP1SixAxisSample {
    Common::Vec<f32, 3> accel{0.0f, 0.0f, -1.0f};
    Common::Vec<f32, 3> gyro{0.0f, 0.0f, 0.0f};
    Common::Vec<f32, 3> rotation{0.0f, 0.0f, 0.0f};
    std::array<Common::Vec<f32, 3>, 3> orientation{
        Common::Vec<f32, 3>{1.0f, 0.0f, 0.0f},
        Common::Vec<f32, 3>{0.0f, 1.0f, 0.0f},
        Common::Vec<f32, 3>{0.0f, 0.0f, 1.0f},
    };
    bool assert_r_recenter{false};
    bool active{false};
    bool at_edge_x{false};
    bool at_edge_y{false};
};

struct GalaxyP1RemapResult {
    u64 npad_buttons{0};
    bool trigger_recenter{false};
    bool toggle_mode{false};
    bool toggle_gyro_lock{false};
    bool trigger_swap{false};
};

struct GalaxyP2MouseSnapshot {
    bool connected{false};
    bool on_surface{false};
    s32 delta_x{0};
    s32 delta_y{0};
    u32 buttons{0};
    bool spin_pulse_active{false};
};

struct GalaxyHudToast {
    std::string message;
    u64 expires_us{0};
};

struct GalaxyTelemetrySnapshot {
    bool active{false};
    GalaxyRoutingMode routing_mode{GalaxyRoutingMode::Off};
    GalaxyControllerMode p1_mode{GalaxyControllerMode::ButtonMode};
    GalaxyControllerMode p2_mode{GalaxyControllerMode::MouseMode};
    GalaxySwapTarget swap_target{GalaxySwapTarget::Player1};
    GalaxyRecenterStage recenter_stage{GalaxyRecenterStage::Idle};
    bool gyro_locked{false};
    bool at_edge_x{false};
    bool at_edge_y{false};
    f64 raw_dx{0.0};
    f64 raw_dy{0.0};
    f32 yaw_deg{0.0f};
    f32 pitch_deg{0.0f};
    f32 pointer_norm_x{0.5f};
    f32 pointer_norm_y{0.5f};
    bool handheld_touch_pressed{false};
    bool desk_dampened{false};
    u64 dropped_pkts{0};
    std::array<GalaxySlotBatteryState, 3> battery{};
    std::array<GalaxyRumbleSample, 3> rumble{};
};

class GalaxyMouseModule {
public:
    static GalaxyMouseModule& Instance() noexcept;

    static u64 SteadyNowUs() noexcept;
    static f32 OrientationDeterminant(const std::array<Common::Vec<f32, 3>, 3>& m) noexcept;
    static void ClampAndLiftSuppressAccel(const Common::Vec<f32, 3>& raw_accel,
                                          bool in_suppress_window, f32 blend_alpha,
                                          Common::Vec<f32, 3>& out_accel) noexcept;
    static GalaxyRumbleSample FoldRightIntoLeft(const GalaxyRumbleSample& left,
                                                const GalaxyRumbleSample& right) noexcept;
    static u8 LedPatternForSlot(std::size_t player_index) noexcept;

    void SetConfig(const GalaxyMouseConfig& cfg);
    [[nodiscard]] GalaxyMouseConfig GetConfig() const;

    void SetActiveTitleId(u64 title_id) noexcept;
    [[nodiscard]] u64 GetActiveTitleId() const noexcept;
    [[nodiscard]] bool IsActiveForCurrentTitle() const noexcept;
    [[nodiscard]] bool IsDualCoopStrictRawActive() const noexcept;
    [[nodiscard]] bool ShouldLockPcCursor() const noexcept;

    void SetPcCaptureEnabled(bool enabled, u64 now_us = 0);
    [[nodiscard]] bool IsPcCaptureEnabled() const noexcept;

    bool TryBindDevice(GalaxySwapTarget target, const std::string& device_id,
                       const std::string& display_label, std::string& out_error);

    void FeedRawPcDelta(const std::string& device_id, f64 raw_dx, f64 raw_dy, s32 wheel_y,
                        u32 buttons, u64 now_us = 0);
    void FeedJoyCon2Optical(std::size_t player_index, int side, f64 raw_dx, f64 raw_dy,
                            bool on_surface, bool rail_gravity_match, f32 gyro_mag_dps,
                            f32 accel_mag_g, u32 buttons, u64 now_us = 0);

    void NotifyWindowFocus(bool focused, u64 now_us = 0);
    void NotifyDeviceDisconnected(const std::string& device_id, u64 now_us = 0);
    void NotifyDeviceReconnected(const std::string& device_id, u64 now_us = 0);

    void ToggleP1Mode(u64 now_us = 0);
    void SetP1Mode(GalaxyControllerMode mode, u64 now_us = 0);
    [[nodiscard]] GalaxyControllerMode GetP1Mode() const noexcept;

    void ToggleGyroLock(u64 now_us = 0);
    void SetGyroLock(bool locked, u64 now_us = 0);
    [[nodiscard]] bool IsGyroLocked() const noexcept;

    void TriggerEitherSwap(u64 now_us = 0);
    [[nodiscard]] GalaxySwapTarget GetSwapTarget() const noexcept;

    void TriggerP1Recenter(u64 now_us = 0);
    [[nodiscard]] GalaxyRecenterStage GetRecenterStage() const noexcept;

    [[nodiscard]] bool ShouldSuppressGlobalRailSpoof(std::size_t player_index, int side) const noexcept;
    [[nodiscard]] bool ShouldUseLeftJcImuFallback(bool right_imu_connected) const noexcept;

    [[nodiscard]] GalaxyP1SixAxisSample StepP1SixAxis(
        u64 now_us, const Common::Vec<f32, 3>& phys_accel, const Common::Vec<f32, 3>& phys_gyro,
        const std::array<Common::Vec<f32, 3>, 3>& phys_orientation, bool phys_imu_present,
        bool left_jc_imu_used);

    [[nodiscard]] GalaxyP1RemapResult RemapP1Buttons(u64 physical_npad_mask, u32 physical_pc_mask,
                                                     bool using_jc2_optical, bool capture_pressed,
                                                     bool gl_pressed, bool gr_pressed,
                                                     u64 now_us = 0);

    [[nodiscard]] GalaxyP2MouseSnapshot ConsumeP2Mouse(u64 now_us = 0);
    [[nodiscard]] GalaxyP2MouseSnapshot PeekP2MouseButtons(u64 now_us = 0) const noexcept;
    [[nodiscard]] u32 GetP1RawPcButtons() const noexcept;
    void SetP1GripButtons(bool gl, bool gr) noexcept;
    void GetP1GripButtons(bool& out_gl, bool& out_gr) const noexcept;
    [[nodiscard]] bool GetHandheldTouchPointer(f32& out_norm_x, f32& out_norm_y,
                                               bool& out_pressed) const noexcept;

    [[nodiscard]] GalaxyRumbleSample ProcessRumbleSample(std::size_t player_index, int side,
                                                         const GalaxyRumbleSample& in,
                                                         bool* out_should_fold_to_left = nullptr,
                                                         u64 now_us = 0);
    [[nodiscard]] GalaxyRumbleSample GetLastProcessedRumble(std::size_t player_index,
                                                            int side) const noexcept;
    bool ConsumePendingRumbleStop(std::size_t player_index, int side);
    void RequestRumbleStopAll();

    using RumbleForwardCallback = std::function<void(const GalaxyRumbleSample&)>;
    void SetRumbleForwardCallback(RumbleForwardCallback cb);
    [[nodiscard]] bool ShouldForwardP2RumbleToP1() const noexcept;
    void ForwardP2RumbleToP1(const GalaxyRumbleSample& sample);

    void UpdateSlotBattery(GalaxySlotKind slot, u8 percent, bool charging, bool connected);
    [[nodiscard]] GalaxySlotBatteryState GetSlotBattery(GalaxySlotKind slot) const;
    [[nodiscard]] u8 GetEffectiveLedPattern(std::size_t player_index, u8 base_pattern,
                                              u64 now_us = 0) const noexcept;

    using ChimeCallback = std::function<void(GalaxySlotKind)>;
    void SetChimeCallback(ChimeCallback cb);
    void RequestFinderChime(GalaxySlotKind slot);

    void PushToast(const std::string& message, u64 duration_ms = 2200, u64 now_us = 0);
    [[nodiscard]] std::string GetActiveToastText(u64 now_us = 0);
    [[nodiscard]] GalaxyTelemetrySnapshot GetTelemetrySnapshot() const;

    void ResetRuntimeForTest();

private:
    GalaxyMouseModule() = default;

    struct RumbleChannelState {
        GalaxyRumbleSample last_out{};
        f32 peak_high_amp{0.0f};
        f32 peak_high_freq{320.0f};
        u64 peak_hold_until_us{0};
        f32 desk_blend{0.0f};
        u64 last_update_us{0};
        bool pending_stop{false};
    };

    [[nodiscard]] GalaxyButtonPreset ResolveP1PresetLocked(bool using_jc2_optical) const noexcept;
    [[nodiscard]] f32 EffectiveMaxYawDegLocked() const noexcept;
    [[nodiscard]] f32 EffectiveMaxPitchDegLocked() const noexcept;
    void StartRecenterLocked(u64 now_us) noexcept;
    void ResetVirtualPointerLocked(bool zero_pose) noexcept;
    void PushToastLocked(const std::string& message, u64 duration_ms, u64 now_us);
    void TriggerSwapLocked(u64 now_us);
    void ApplyP1ModeTransitionLocked(GalaxyControllerMode next_mode, u64 now_us);
    void ToggleGyroLockLocked(u64 now_us);

    mutable std::mutex mutex;
    GalaxyMouseConfig config{};
    std::atomic<u64> active_title_id{0};

    GalaxyControllerMode p1_mode{GalaxyControllerMode::ButtonMode};
    GalaxyControllerMode p2_mode{GalaxyControllerMode::MouseMode};
    GalaxySwapTarget swap_target{GalaxySwapTarget::Player1};
    bool gyro_locked{false};
    bool window_focused{true};
    bool pc_capture_enabled{true};
    bool p1_using_jc2_optical{false};

    f64 p1_accum_raw_x{0.0};
    f64 p1_accum_raw_y{0.0};
    f64 p1_last_raw_dx{0.0};
    f64 p1_last_raw_dy{0.0};
    f64 p1_jitter_acc_x{0.0};
    f64 p1_jitter_acc_y{0.0};
    f32 p1_yaw_deg{0.0f};
    f32 p1_pitch_deg{0.0f};
    f32 p1_prev_yaw_deg{0.0f};
    f32 p1_prev_pitch_deg{0.0f};
    bool p1_at_edge_x{false};
    bool p1_at_edge_y{false};
    u64 p1_last_step_us{0};
    bool p1_pointer_primary_held{false};

    f64 p2_accum_dx{0.0};
    f64 p2_accum_dy{0.0};
    u32 p2_buttons{0};
    bool p2_connected{false};
    bool p2_on_surface{false};
    u64 p2_spin_pulse_until_us{0};

    u32 p1_pc_buttons{0};
    u64 p1_wheel_up_until_us{0};
    u64 p1_wheel_down_until_us{0};

    GalaxyRecenterStage recenter_stage{GalaxyRecenterStage::Idle};
    u64 recenter_stage_until_us{0};

    GalaxyButtonLatch p1_latch{};
    GalaxyButtonLatch p2_latch{};
    u64 last_p1_phys_npad{0};
    u32 last_p1_phys_pc{0};
    u32 last_p2_phys_pc{0};
    bool prev_capture{false};
    bool prev_gl{false};
    bool prev_gr{false};
    bool p1_grip_gl{false};
    bool p1_grip_gr{false};
    bool prev_minus_hotkey{false};
    bool prev_x2_swap{false};
    bool prev_l3_recenter{false};
    bool prev_mmb_recenter{false};

    bool handoff_blend_active{false};
    u64 handoff_start_us{0};
    GalaxyQuat last_virtual_quat{};
    GalaxyQuat prev_output_quat{};
    bool liftoff_suppress_active{false};
    u64 liftoff_start_us{0};
    u64 auto_mouse_candidate_since_us{0};

    std::array<std::array<RumbleChannelState, 2>, 2> rumble_state{};
    u64 dropped_pkts{0};

    std::array<GalaxySlotBatteryState, 3> slot_battery{};
    u64 led_flash_until_us{0};
    std::size_t led_flash_player{0};

    ChimeCallback chime_cb;
    RumbleForwardCallback rumble_forward_cb;
    std::deque<GalaxyHudToast> toasts;
};

}
