// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "common/common_types.h"
#include "common/settings_common.h"
#include "common/settings_enums.h"
#include "common/settings_input.h"
#include "common/settings_setting.h"

namespace Settings {

const char* TranslateCategory(Settings::Category category);

constexpr u32 JitCodeCacheMinMiB = 32;
constexpr u32 JitCodeCacheMaxMiB = 1024;
#if defined(ARCHITECTURE_arm64) || defined(__sun__) || defined(__NetBSD__) || \
    defined(__DragonFly__) || defined(__OpenBSD__)
constexpr bool JitCodeCacheSizeConfigurable = false;
#else
constexpr bool JitCodeCacheSizeConfigurable = true;
#endif
[[nodiscard]] u32 EffectiveJitCodeCacheSizeMiB(u32 configured_size_mib);

struct ResolutionScalingInfo {
    u32 up_scale{1};
    u32 down_shift{0};
    u32 down_divisor{1};
    f32 up_factor{1.0f};
    f32 down_factor{1.0f};
    bool active{};
    bool downscale{};
    bool preserve_guest_dimensions{};

    s32 ScaleUp(s32 value) const {
        if (value == 0) {
            return 0;
        }
        return (std::max)(((value * static_cast<s32>(up_scale)) >> static_cast<s32>(down_shift)) /
                              static_cast<s32>(down_divisor), 1);
    }

    u32 ScaleUp(u32 value) const {
        if (value == 0U) {
            return 0U;
        }
        return (std::max)(((value * up_scale) >> down_shift) / down_divisor, 1U);
    }
};

#ifndef CANNOT_EXPLICITLY_INSTANTIATE
#define SETTING(TYPE, RANGED) extern template class Setting<TYPE, RANGED>
#define SWITCHABLE(TYPE, RANGED) extern template class SwitchableSetting<TYPE, RANGED>

SETTING(AudioEngine, false);
SETTING(bool, false);
SETTING(int, false);
SETTING(s32, false);
SETTING(std::string, false);
SETTING(std::string, false);
SETTING(u16, false);
SWITCHABLE(AnisotropyMode, true);
SWITCHABLE(AntiAliasing, false);
SWITCHABLE(AspectRatio, true);
SWITCHABLE(AstcDecodeMode, true);
SWITCHABLE(AstcRecompression, true);
SWITCHABLE(AudioMode, true);
SWITCHABLE(CpuBackend, true);
SWITCHABLE(CpuAccuracy, true);
SWITCHABLE(FullscreenMode, true);
SWITCHABLE(GpuAccuracy, true);
SWITCHABLE(Language, true);
SWITCHABLE(MemoryLayout, true);
SWITCHABLE(NvdecEmulation, false);
SWITCHABLE(Region, true);
SWITCHABLE(RendererBackend, true);
SWITCHABLE(ScalingFilter, false);
SWITCHABLE(SpirvOptimizeMode, true);
SWITCHABLE(TimeZone, true);
SETTING(VSyncMode, true);
SWITCHABLE(bool, false);
SWITCHABLE(int, false);
SWITCHABLE(int, true);
SWITCHABLE(s64, false);
SWITCHABLE(u16, true);
SWITCHABLE(u32, false);
SWITCHABLE(u8, false);
SWITCHABLE(u8, true);

SWITCHABLE(ConfirmStop, true);

#undef SETTING
#undef SWITCHABLE
#endif

template <typename Type>
class InputSetting final {
public:
    InputSetting() = default;
    explicit InputSetting(Type val) : Setting<Type>(val) {}
    ~InputSetting() = default;
    void SetGlobal(bool to_global) {
        use_global = to_global;
    }
    [[nodiscard]] bool UsingGlobal() const {
        return use_global;
    }
    [[nodiscard]] Type& GetValue(bool need_global = false) {
        if (use_global || need_global) {
            return global;
        }
        return custom;
    }

private:
    bool use_global{true};
    Type global{};
    Type custom{};
};

struct TouchFromButtonMap {
    std::string name;
    std::vector<std::string> buttons;
};

struct Values {
#include "common/settings_values.inc"
};

extern Values values;

constexpr u32 MIN_FRAME_GEN_MULTIPLIER = 2;
constexpr u32 MAX_FRAME_GEN_MULTIPLIER = 4;

[[nodiscard]] u32 FrameGenMultiplier();

[[nodiscard]] size_t FrameGenGenerations();

[[nodiscard]] size_t FrameGenMaxGenerations();

bool GetDebugKnobAt(u8 i);

void UpdateGPUAccuracy();
bool IsGPULevelHigh();

bool IsDMALevelDefault();
bool IsDMALevelSafe();

bool IsGPUFenceBehaviorDefault();
bool IsGPUFenceBehaviorBalanced();
bool IsGPUFenceBehaviorAccurate();

bool IsFastmemEnabled();
void SetNceEnabled(bool is_64bit);
bool IsNceEnabled();

void SetCurrentProgramID(u64 program_id);
u64 GetCurrentProgramID();

void SetCurrentProgramIsSwitch2(bool is_switch2);
bool CurrentProgramIsSwitch2();

enum class NvnHleReason {
    EnvironmentOn,
    EnvironmentOff,
    SettingHle,
    SettingEmulated,
    NotSwitch2,
};
struct NvnHleChoice {
    bool hle{};
    NvnHleReason reason{NvnHleReason::SettingEmulated};
};
[[nodiscard]] NvnHleChoice ChooseNvnHle(const char* environment, GraphicsPath setting,
                                        bool switch2_program);
[[nodiscard]] NvnHleChoice ResolveNvnHle();
[[nodiscard]] const char* NvnHleReasonText(NvnHleReason reason);
[[nodiscard]] bool EmulatedBindlessTable();

AstcRecompression GetAstcRecompression();

u64 GetVramReserve(u64 budget);
void SetAstcRecompressionOverride(std::optional<AstcRecompression> recompression);


bool IsDockedMode();

float Volume();

u16 SpeedLimit();
u32 FrameRateCap();
void SetSpeedMode(const SpeedMode &mode);
void ToggleStandardMode();
void ToggleTurboMode();
void ToggleSlowMode();

std::string GetTimeZoneString(TimeZone time_zone);

void LogSettings();

void TranslateResolutionInfo(ResolutionSetup setup, ResolutionScalingInfo& info);
void TranslateNx2ResolutionInfo(Nx2RenderTarget target, bool docked, ResolutionScalingInfo& info);
std::optional<Nx2RenderTarget> MatchingNx2RenderTarget(ResolutionSetup setup, bool docked);
void UpdateRescalingInfo();

void RestoreGlobalState(bool is_powered_on);

bool IsConfiguringGlobal();
void SetConfiguringGlobal(bool is_global);

}
