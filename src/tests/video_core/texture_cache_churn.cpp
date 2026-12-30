// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "video_core/texture_cache/clear_overwrite.h"
#include "video_core/texture_cache/util.h"

namespace {
using Regs = Tegra::Engines::Maxwell3D::Regs;
using VideoCommon::ImageInfo;
using VideoCommon::ImageType;
using VideoCore::Surface::PixelFormat;

ImageInfo Target(PixelFormat format, u32 width, u32 height) {
    ImageInfo info;
    info.format = format;
    info.type = ImageType::e2D;
    info.size = {width, height, 1};
    info.resources.levels = 1;
    info.resources.layers = 1;
    info.num_samples = 1;
    info.is_color_target = true;
    return info;
}

void SetFullColorClear(Regs& regs, GPUVAddr address, u32 width, u32 height) {
    regs.rt_control.count.Assign(1);
    regs.rt[0].address_high = static_cast<u32>(address >> 32);
    regs.rt[0].address_low = static_cast<u32>(address);
    regs.rt[0].width = width;
    regs.rt[0].height = height;
    regs.rt[0].format = Tegra::RenderTargetFormat::A8B8G8R8_UNORM;
    regs.clear_surface.R.Assign(1);
    regs.clear_surface.G.Assign(1);
    regs.clear_surface.B.Assign(1);
    regs.clear_surface.A.Assign(1);
    regs.clear_surface.RT.Assign(0);
    regs.clear_surface.layer.Assign(0);
    regs.clear_control.use_scissor.Assign(0);
}

void SetFullDepthClear(Regs& regs, GPUVAddr address, u32 width, u32 height) {
    regs.zeta_enable = 1;
    regs.zeta.address_high = static_cast<u32>(address >> 32);
    regs.zeta.address_low = static_cast<u32>(address);
    regs.zeta.format = Tegra::DepthFormat::Z32_FLOAT;
    regs.zeta_size.width = width;
    regs.zeta_size.height = height;
    regs.clear_surface.Z.Assign(1);
    regs.clear_surface.S.Assign(1);
    regs.stencil_front_mask = 0xFF;
    regs.clear_surface.layer.Assign(0);
    regs.clear_control.use_scissor.Assign(0);
}
}

TEST_CASE("A full clear overwrites a matching color target even with joined storage",
          "[video_core][texture_cache]") {
    constexpr GPUVAddr address = 0x81234000;
    Regs regs{};
    SetFullColorClear(regs, address, 640, 480);
    const ImageInfo candidate = Target(PixelFormat::A8B8G8R8_UNORM, 640, 480);
    const ImageInfo image = candidate;
    REQUIRE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));

    CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, false, candidate, image, address));
    SECTION("candidate differs from stored attachment") {
        auto changed = candidate;
        changed.size.width = 632;
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, changed, image, address));
        changed = candidate;
        changed.resources.levels = 2;
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, changed, image, address));
    }
    SECTION("image layout is not a single 2D layer") {
        auto layered = image;
        layered.resources.layers = 2;
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, layered, address));
        auto mipmapped = image;
        mipmapped.resources.levels = 2;
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, mipmapped, address));
        auto multisampled = image;
        multisampled.num_samples = 2;
        auto candidate_msaa = candidate;
        candidate_msaa.num_samples = 2;
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate_msaa, multisampled,
                                                      address));
    }
    SECTION("clear masks do not cover every channel") {
        regs.clear_surface.A.Assign(0);
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
    }
    SECTION("target geometry or address does not match") {
        regs.rt[0].width = 320;
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
        SetFullColorClear(regs, address + 0x1000, 640, 480);
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
        SetFullColorClear(regs, address, 640, 480);
        regs.clear_surface.RT.Assign(1);
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
        regs.rt_control.count.Assign(2);
        regs.rt[1] = regs.rt[0];
        CHECK(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
        regs.rt[1].address_low += 0x100;
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
    }
    SECTION("base layer or scissor leaves pixels untouched") {
        regs.clear_surface.layer.Assign(1);
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
        regs.clear_surface.layer.Assign(0);
        regs.clear_control.use_scissor.Assign(1);
        regs.scissor_test[0].min_x.Assign(0);
        regs.scissor_test[0].max_x.Assign(640);
        regs.scissor_test[0].min_y.Assign(0);
        regs.scissor_test[0].max_y.Assign(480);
        CHECK(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
        regs.scissor_test[0].min_x.Assign(1);
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
        regs.scissor_test[0].min_x.Assign(0);
        regs.scissor_test[0].max_y.Assign(479);
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
    }
}

TEST_CASE("A full clear overwrites a matching depth target without masking it",
          "[video_core][texture_cache]") {
    constexpr GPUVAddr address = 0x8150f6b000;
    Regs regs{};
    SetFullDepthClear(regs, address, 512, 512);
    const ImageInfo candidate = Target(PixelFormat::D32_FLOAT, 512, 512);
    const ImageInfo image = candidate;
    REQUIRE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));

    SECTION("depth clear disabled") {
        regs.clear_surface.Z.Assign(0);
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
    }
    SECTION("depth target address differs") {
        regs.zeta.address_low += 0x1000;
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
    }
    SECTION("zeta size is smaller than the image") {
        regs.zeta_size.width = 256;
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, candidate, image, address));
    }
    SECTION("depth-stencil requires the full stencil mask") {
        const ImageInfo ds_candidate = Target(PixelFormat::D24_UNORM_S8_UINT, 512, 512);
        const ImageInfo ds_image = ds_candidate;
        REQUIRE(VideoCommon::ClearOverwritesImage(regs, true, ds_candidate, ds_image, address));
        regs.stencil_front_mask = 0x7F;
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, ds_candidate, ds_image, address));
        regs.stencil_front_mask = 0xFF;
        regs.clear_surface.S.Assign(0);
        CHECK_FALSE(VideoCommon::ClearOverwritesImage(regs, true, ds_candidate, ds_image, address));
        regs.clear_surface.S.Assign(1);
        REQUIRE(VideoCommon::ClearOverwritesImage(regs, true, ds_candidate, ds_image, address));
    }
}

TEST_CASE("Blitted image sizes reuse only when the aligned layout matches",
          "[video_core][texture_cache]") {
    using VideoCommon::FindSubresource;
    using VideoCommon::ImageBase;
    using VideoCommon::RelaxedOptions;
    constexpr GPUVAddr address = 0x8150f6b000;
    ImageInfo existing_info = Target(PixelFormat::D32_FLOAT, 528, 520);
    existing_info.block = {0, 4, 0};
    const ImageBase existing(existing_info, address, 0);
    ImageInfo candidate = Target(PixelFormat::D32_FLOAT, 520, 520);
    candidate.block = existing_info.block;
    REQUIRE(VideoCommon::CalculateGuestSizeInBytes(candidate) ==
            VideoCommon::CalculateGuestSizeInBytes(existing_info));
    REQUIRE(FindSubresource(candidate, existing, address, RelaxedOptions::Size, false, true));
    REQUIRE_FALSE(FindSubresource(candidate, existing, address, RelaxedOptions{}, false, true));
    REQUIRE(FindSubresource(candidate, existing, address, RelaxedOptions::RenderTarget, false,
                            true));

    ImageInfo mismatched = Target(PixelFormat::D32_FLOAT, 512, 520);
    mismatched.block = existing_info.block;
    CHECK_FALSE(FindSubresource(mismatched, existing, address, RelaxedOptions::Size, false, true));
    CHECK_FALSE(FindSubresource(mismatched, existing, address, RelaxedOptions::RenderTarget, false,
                                true));

    ImageInfo wrong_format = Target(PixelFormat::A8B8G8R8_UNORM, 520, 520);
    wrong_format.block = existing_info.block;
    CHECK_FALSE(FindSubresource(wrong_format, existing, address, RelaxedOptions::Size, false, true));
    CHECK_FALSE(FindSubresource(wrong_format, existing, address, RelaxedOptions::RenderTarget,
                                false, true));
}
