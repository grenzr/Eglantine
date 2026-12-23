// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "common/game_ids.h"
#include "video_core/raiders_ink_bake.h"

namespace {

using Maxwell = Tegra::Engines::Maxwell3D::Regs;
constexpr u64 Raiders = Common::GameIds::SplatoonRaidersProgramId;

Maxwell HeightTarget() {
    Maxwell regs{};
    regs.rt_control.count.Assign(1);
    regs.rt_control.target0.Assign(0);
    regs.rt[0].address_low = 0x1000;
    regs.rt[0].width = 6400;
    regs.rt[0].height = 6400;
    regs.rt[0].format = Tegra::RenderTargetFormat::R16_FLOAT;
    regs.color_mask[0].R.Assign(1);
    return regs;
}

}

TEST_CASE("Raiders height atlas writes are protected after earlier output", "[raiders][ink]") {
    auto regs = HeightTarget();
    REQUIRE(VideoCommon::IsRaidersInkHeightDraw(Raiders, regs));
    regs.zeta_enable = 1;
    regs.depth_test_enable = 1;
    REQUIRE(VideoCommon::IsRaidersInkHeightDraw(Raiders, regs));
}

TEST_CASE("Raiders height atlas protection follows mapped and common color masks",
          "[raiders][ink]") {
    auto regs = HeightTarget();
    regs.rt[3] = regs.rt[0];
    regs.rt_control.target0.Assign(3);
    REQUIRE_FALSE(VideoCommon::IsRaidersInkHeightDraw(Raiders, regs));
    regs.color_mask[3].R.Assign(1);
    REQUIRE(VideoCommon::IsRaidersInkHeightDraw(Raiders, regs));
    regs.color_mask[3].raw = 0;
    regs.color_mask_common = 1;
    REQUIRE(VideoCommon::IsRaidersInkHeightDraw(Raiders, regs));
}

TEST_CASE("Raiders height atlas protection excludes unrelated draws", "[raiders][ink]") {
    auto regs = HeightTarget();
    REQUIRE_FALSE(VideoCommon::IsRaidersInkHeightDraw(Raiders + 1, regs));
    regs.rt_control.count.Assign(0);
    REQUIRE_FALSE(VideoCommon::IsRaidersInkHeightDraw(Raiders, regs));
    regs.rt_control.count.Assign(1);
    regs.rt[0].address_low = 0;
    REQUIRE_FALSE(VideoCommon::IsRaidersInkHeightDraw(Raiders, regs));
    regs.rt[0].address_low = 0x1000;
    regs.rt[0].width = 6399;
    REQUIRE_FALSE(VideoCommon::IsRaidersInkHeightDraw(Raiders, regs));
    regs.rt[0].width = 6400;
    regs.rt[0].height = 6399;
    REQUIRE_FALSE(VideoCommon::IsRaidersInkHeightDraw(Raiders, regs));
    regs.rt[0].height = 6400;
    regs.rt[0].format = Tegra::RenderTargetFormat::R16G16_FLOAT;
    REQUIRE_FALSE(VideoCommon::IsRaidersInkHeightDraw(Raiders, regs));
    regs.rt[0].format = Tegra::RenderTargetFormat::R16_FLOAT;
    regs.color_mask[0].raw = 0x10;
    REQUIRE_FALSE(VideoCommon::IsRaidersInkHeightDraw(Raiders, regs));
}
