// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "video_core/renderer_vulkan/fixed_pipeline_state.h"

using Vulkan::Maxwell;
using GeometryClip = Maxwell::ViewportClipControl::GeometryClip;

template <typename Check>
static void ForEachClipControl(Check&& check) {
    auto regs = std::make_unique<Maxwell>();
    auto& control = regs->viewport_clip_control;
    for (u32 mode = 0; mode < 8; ++mode) {
        const auto clip = static_cast<GeometryClip>(mode);
        const bool clips_z = clip == GeometryClip::Passthrough ||
                             clip == GeometryClip::FrustumXYZ || clip == GeometryClip::FrustumZ;
        for (u32 bits = 0; bits < 8; ++bits) {
            control.geometry_clip.Assign(clip);
            control.depth_0_to_1.Assign(bits >> 2);
            control.pixel_min_z.Assign(bits & 1);
            control.pixel_max_z.Assign((bits >> 1) & 1);
            CAPTURE(mode, bits);
            check(*regs, clips_z, bits != 0 && bits < 4);
        }
    }
}

TEST_CASE("Depth clamp follows the pixel depth controls with separate depth clip", "[video_core]") {
    ForEachClipControl([](const Maxwell& regs, bool clips_z, bool clamps_pixels) {
        const auto depth = Vulkan::MaxwellDepthClampClip(regs, true);
        REQUIRE(depth.clamp == clamps_pixels);
        REQUIRE(depth.clip == clips_z);
    });
}

TEST_CASE("Depth clamp follows the geometry clip mode without separate depth clip",
          "[video_core]") {
    ForEachClipControl([](const Maxwell& regs, bool clips_z, bool) {
        const auto depth = Vulkan::MaxwellDepthClampClip(regs, false);
        REQUIRE(depth.clamp == !clips_z);
        REQUIRE(depth.clip == clips_z);
    });
}
