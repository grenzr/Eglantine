// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <mutex>
#include <span>

#include "audio_core/common.h"
#include "common/common_types.h"
#include "common/fixed_point.h"

namespace AudioCore::Renderer {
struct UpsamplerState {
    static constexpr u16 HistorySize = 20;

    Common::FixedPoint<16, 16> ratio;
    std::array<Common::FixedPoint<24, 8>, HistorySize> history;
    u16 window_size;
    u16 history_output_index;
    u16 history_input_index;
    u16 history_start_index;
    u16 history_end_index;
    bool initialized;
    u8 sample_index;
};

}

namespace AudioCore::Renderer {
class UpsamplerManager;

struct UpsamplerInfo {
    std::array<UpsamplerState, MaxChannels> states{};
    UpsamplerManager* manager{};
    CpuAddr samples_pos{};
    u32 sample_count{};
    u32 input_count{};
    bool enabled{};
    std::array<s16, MaxChannels> inputs{};
};

}

namespace AudioCore::Renderer {
class UpsamplerManager {
public:
    UpsamplerManager(u32 count, std::span<UpsamplerInfo> infos, std::span<s32> workbuffer);

    UpsamplerInfo* Allocate();

    void Free(UpsamplerInfo* info);

private:
    const u32 count;
    std::span<UpsamplerInfo> upsampler_infos;
    std::span<s32> workbuffer;
    std::mutex lock{};
};

}
