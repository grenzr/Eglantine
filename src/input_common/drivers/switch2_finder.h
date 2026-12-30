// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

namespace InputCommon {

struct Sw2FinderTuning {
    std::uint32_t hold_threshold_ms{250};
    std::uint32_t tap_duration_ms{200};
    float tap_low_freq_hz{180.0f};
    float tap_low_amp{0.78f};
    float tap_high_freq_hz{360.0f};
    float tap_high_amp{0.18f};

    std::uint32_t chirp_cycle_ms{720};
    std::uint32_t tone1_start_ms{0};
    std::uint32_t tone1_end_ms{120};
    std::uint32_t tone2_start_ms{160};
    std::uint32_t tone2_end_ms{300};
    std::uint32_t default_ring_ms{5000};

    float jc2_tone1_hz{987.77f};
    float jc2_tone2_hz{1244.51f};
    float jc2_chirp_high_amp{0.72f};
    float jc2_pulse_low_hz{200.0f};
    float jc2_pulse_low_amp{0.58f};

    float pro2_tone1_hz{880.0f};
    float pro2_tone2_hz{1174.66f};
    float pro2_chirp_high_amp{0.82f};
    float pro2_pulse_low_hz{180.0f};
    float pro2_pulse_low_amp{0.68f};

    std::uint32_t envelope_ramp_ms{15};
};

enum class Sw2FinderMode : int {
    Idle = 0,
    Tap = 1,
    Hold = 2,
    Ring = 3,
};

struct Sw2FinderSample {
    bool active{false};
    bool neutral_stop{false};
    std::uint32_t slot{0};
    std::uint32_t side{0};
    float low_amp{0.0f};
    float low_freq{160.0f};
    float high_amp{0.0f};
    float high_freq{320.0f};
};

class Sw2FinderStateMachine {
public:
    explicit Sw2FinderStateMachine(Sw2FinderTuning tuning_ = {}) noexcept;

    [[nodiscard]] const Sw2FinderTuning& Tuning() const noexcept {
        return tuning;
    }

    static std::uint32_t SideForKind(std::uint32_t kind) noexcept;
    static bool IsProKind(std::uint32_t kind) noexcept;

    void StartTap(std::uint32_t slot, std::uint32_t kind, std::uint64_t now_us) noexcept;
    void StartHold(std::uint32_t slot, std::uint32_t kind, std::uint64_t now_us) noexcept;
    void StartRing(std::uint32_t slot, std::uint32_t kind, std::uint32_t duration_ms,
                   std::uint64_t now_us) noexcept;
    void Stop(std::uint64_t now_us) noexcept;
    void NotifyDisconnected(std::uint32_t slot, std::uint64_t now_us) noexcept;

    [[nodiscard]] Sw2FinderMode Mode() const noexcept {
        return mode;
    }
    [[nodiscard]] bool IsActive() const noexcept {
        return mode != Sw2FinderMode::Idle;
    }
    [[nodiscard]] std::uint32_t TargetSlot() const noexcept {
        return target_slot;
    }
    [[nodiscard]] std::uint32_t TargetKind() const noexcept {
        return target_kind;
    }
    [[nodiscard]] Sw2FinderSample Sample(std::uint64_t now_us) noexcept;

private:
    float EnvelopeFactor(std::uint32_t pos_ms, std::uint32_t dur_ms) const noexcept;
    Sw2FinderSample MakeNeutralStop() noexcept;

    Sw2FinderTuning tuning{};
    Sw2FinderMode mode{Sw2FinderMode::Idle};
    std::uint32_t target_slot{0};
    std::uint32_t target_kind{0};
    std::uint32_t target_side{0};
    std::uint64_t start_us{0};
    std::uint64_t duration_us{0};
    bool pending_stop{false};
};

}
