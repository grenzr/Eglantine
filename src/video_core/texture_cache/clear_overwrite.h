// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "video_core/engines/maxwell_3d.h"
#include "video_core/surface.h"
#include "video_core/texture_cache/image_info.h"

namespace VideoCommon {

[[nodiscard]] inline bool ClearOverwritesImage(const Tegra::Engines::Maxwell3D::Regs& regs,
                                               bool clearing, const ImageInfo& candidate,
                                               const ImageInfo& image,
                                               GPUVAddr gpu_addr) noexcept {
    if (!clearing || candidate.type != ImageType::e2D || image.type != ImageType::e2D ||
        candidate.size != image.size || candidate.resources != image.resources ||
        candidate.num_samples != image.num_samples || image.resources.levels != 1 ||
        image.resources.layers != 1 || image.num_samples != 1) {
        return false;
    }
    const auto& surface = regs.clear_surface;
    if (surface.layer != 0) {
        return false;
    }
    const u32 width = image.size.width;
    const u32 height = image.size.height;
    if (regs.clear_control.use_scissor != 0) {
        const auto& scissor = regs.scissor_test[0];
        if (scissor.min_x != 0 || scissor.min_y != 0 || scissor.max_x < width ||
            scissor.max_y < height) {
            return false;
        }
    }
    constexpr u32 num_render_targets = Tegra::Engines::Maxwell3D::Regs::NumRenderTargets;
    for (u32 index = 0; index < regs.rt_control.count && index < num_render_targets; ++index) {
        const auto& rt = regs.rt[index];
        if (rt.Address() != 0 && rt.format != Tegra::RenderTargetFormat::NONE &&
            (rt.width < width || rt.height < height)) {
            return false;
        }
    }
    if (regs.zeta_enable && regs.zeta.Address() != 0 &&
        (regs.zeta_size.width < width || regs.zeta_size.height < height)) {
        return false;
    }
    const bool is_depth_target = regs.zeta_enable && regs.zeta.Address() == gpu_addr;
    const bool full_stencil = surface.S && regs.stencil_front_mask == 0xFF;
    switch (VideoCore::Surface::GetFormatType(image.format)) {
    case VideoCore::Surface::SurfaceType::ColorTexture: {
        const u32 index = surface.RT;
        return surface.R && surface.G && surface.B && surface.A &&
               index < num_render_targets &&
               index < regs.rt_control.count && regs.rt[index].Address() == gpu_addr;
    }
    case VideoCore::Surface::SurfaceType::Depth:
        return is_depth_target && surface.Z;
    case VideoCore::Surface::SurfaceType::Stencil:
        return is_depth_target && full_stencil;
    case VideoCore::Surface::SurfaceType::DepthStencil:
        return is_depth_target && surface.Z && full_stencil;
    default:
        return false;
    }
}

}
