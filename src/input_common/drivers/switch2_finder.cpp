// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "input_common/drivers/switch2_finder.h"

#include <algorithm>

#include "sw2_input_bridge.h"

namespace InputCommon {

Sw2FinderStateMachine::Sw2FinderStateMachine(Sw2FinderTuning tuning_) noexcept
    : tuning{tuning_} {}

std::uint32_t Sw2FinderStateMachine::SideForKind(std::uint32_t kind) noexcept {
    if (kind == SW2_KIND_JOYCON2_LEFT) {
        return SW2_RUMBLE_SIDE_LEFT;
    }
    if (kind == SW2_KIND_JOYCON2_RIGHT) {
        return SW2_RUMBLE_SIDE_RIGHT;
    }
    return SW2_RUMBLE_SIDE_BOTH;
}

bool Sw2FinderStateMachine::IsProKind(std::uint32_t kind) noexcept {
    return kind == SW2_KIND_PRO_CONTROLLER2 || kind == SW2_KIND_THIRD_PARTY_SW2;
}

void Sw2FinderStateMachine::StartTap(std::uint32_t slot, std::uint32_t kind,
                                     std::uint64_t now_us) noexcept {
    mode = Sw2FinderMode::Tap;
    target_slot = slot;
    target_kind = kind;
    target_side = SideForKind(kind);
    start_us = now_us;
    duration_us = static_cast<std::uint64_t>(tuning.tap_duration_ms) * 1000ULL;
    pending_stop = false;
}

void Sw2FinderStateMachine::StartHold(std::uint32_t slot, std::uint32_t kind,
                                      std::uint64_t now_us) noexcept {
    mode = Sw2FinderMode::Hold;
    target_slot = slot;
    target_kind = kind;
    target_side = SideForKind(kind);
    start_us = now_us;
    duration_us = 0;
    pending_stop = false;
}

void Sw2FinderStateMachine::StartRing(std::uint32_t slot, std::uint32_t kind,
                                      std::uint32_t duration_ms, std::uint64_t now_us) noexcept {
    mode = Sw2FinderMode::Ring;
    target_slot = slot;
    target_kind = kind;
    target_side = SideForKind(kind);
    start_us = now_us;
    const std::uint32_t dur = duration_ms > 0 ? duration_ms : tuning.default_ring_ms;
    duration_us = static_cast<std::uint64_t>(dur) * 1000ULL;
    pending_stop = false;
}

void Sw2FinderStateMachine::Stop(std::uint64_t) noexcept {
    if (mode != Sw2FinderMode::Idle) {
        pending_stop = true;
    }
    mode = Sw2FinderMode::Idle;
    duration_us = 0;
}

void Sw2FinderStateMachine::NotifyDisconnected(std::uint32_t slot, std::uint64_t now_us) noexcept {
    if (mode != Sw2FinderMode::Idle && target_slot == slot) {
        Stop(now_us);
    }
}

float Sw2FinderStateMachine::EnvelopeFactor(std::uint32_t pos_ms,
                                            std::uint32_t dur_ms) const noexcept {
    if (dur_ms == 0 || tuning.envelope_ramp_ms == 0) {
        return 1.0f;
    }
    const std::uint32_t ramp = (std::min)(tuning.envelope_ramp_ms, dur_ms / 2u);
    if (ramp == 0) {
        return 1.0f;
    }
    if (pos_ms < ramp) {
        return static_cast<float>(pos_ms + 1u) / static_cast<float>(ramp);
    }
    if (pos_ms + ramp >= dur_ms) {
        const std::uint32_t rem = (pos_ms < dur_ms) ? (dur_ms - pos_ms) : 0u;
        return static_cast<float>(rem) / static_cast<float>(ramp);
    }
    return 1.0f;
}

Sw2FinderSample Sw2FinderStateMachine::MakeNeutralStop() noexcept {
    pending_stop = false;
    Sw2FinderSample s{};
    s.active = false;
    s.neutral_stop = true;
    s.slot = target_slot;
    s.side = target_side;
    return s;
}

Sw2FinderSample Sw2FinderStateMachine::Sample(std::uint64_t now_us) noexcept {
    if (mode == Sw2FinderMode::Idle) {
        if (pending_stop) {
            return MakeNeutralStop();
        }
        return {};
    }

    const std::uint64_t elapsed_us = now_us >= start_us ? (now_us - start_us) : 0ULL;
    if ((mode == Sw2FinderMode::Tap || mode == Sw2FinderMode::Ring) && elapsed_us >= duration_us) {
        mode = Sw2FinderMode::Idle;
        duration_us = 0;
        return MakeNeutralStop();
    }

    Sw2FinderSample out{};
    out.active = true;
    out.slot = target_slot;
    out.side = target_side;

    if (mode == Sw2FinderMode::Tap) {
        const std::uint32_t ms = static_cast<std::uint32_t>(elapsed_us / 1000ULL);
        const float env = EnvelopeFactor(ms, tuning.tap_duration_ms);
        out.low_freq = tuning.tap_low_freq_hz;
        out.low_amp = tuning.tap_low_amp * env;
        out.high_freq = tuning.tap_high_freq_hz;
        out.high_amp = tuning.tap_high_amp * env;
        return out;
    }

    const std::uint32_t cycle = tuning.chirp_cycle_ms > 0 ? tuning.chirp_cycle_ms : 720u;
    const std::uint32_t pos_ms = static_cast<std::uint32_t>((elapsed_us / 1000ULL) % cycle);
    const bool is_pro = IsProKind(target_kind);

    const float t1_hz = is_pro ? tuning.pro2_tone1_hz : tuning.jc2_tone1_hz;
    const float t2_hz = is_pro ? tuning.pro2_tone2_hz : tuning.jc2_tone2_hz;
    const float hf_amp = is_pro ? tuning.pro2_chirp_high_amp : tuning.jc2_chirp_high_amp;
    const float lf_hz = is_pro ? tuning.pro2_pulse_low_hz : tuning.jc2_pulse_low_hz;
    const float lf_amp = is_pro ? tuning.pro2_pulse_low_amp : tuning.jc2_pulse_low_amp;

    if (pos_ms >= tuning.tone1_start_ms && pos_ms < tuning.tone1_end_ms) {
        const std::uint32_t dur = tuning.tone1_end_ms - tuning.tone1_start_ms;
        const float env = EnvelopeFactor(pos_ms - tuning.tone1_start_ms, dur);
        out.high_freq = t1_hz;
        out.high_amp = hf_amp * env;
        out.low_freq = lf_hz;
        out.low_amp = lf_amp * env;
    } else if (pos_ms >= tuning.tone2_start_ms && pos_ms < tuning.tone2_end_ms) {
        const std::uint32_t dur = tuning.tone2_end_ms - tuning.tone2_start_ms;
        const float env = EnvelopeFactor(pos_ms - tuning.tone2_start_ms, dur);
        out.high_freq = t2_hz;
        out.high_amp = hf_amp * env;
        out.low_freq = lf_hz;
        out.low_amp = lf_amp * 0.85f * env;
    }
    return out;
}

}
