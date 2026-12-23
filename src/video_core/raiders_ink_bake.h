// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>

#include "common/game_ids.h"
#include "video_core/engines/maxwell_3d.h"

namespace VideoCommon {

[[nodiscard]] inline bool IsRaidersInkHeightDraw(
    u64 program_id, const Tegra::Engines::Maxwell3D::Regs& regs) noexcept {
    using Maxwell = Tegra::Engines::Maxwell3D::Regs;
    if (program_id != Common::GameIds::SplatoonRaidersProgramId) {
        return false;
    }
    const u32 count = std::min<u32>(regs.rt_control.count, Maxwell::NumRenderTargets);
    for (u32 slot = 0; slot < count; ++slot) {
        const u32 index = regs.rt_control.Map(slot);
        const auto& target = regs.rt[index];
        const auto& mask = regs.color_mask[regs.color_mask_common ? 0 : index];
        if (target.Address() != 0 && target.format == Tegra::RenderTargetFormat::R16_FLOAT &&
            target.width == 6400 && target.height == 6400 && mask.R != 0) {
            return true;
        }
    }
    return false;
}

}
