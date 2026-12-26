// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <span>
#include <string>
#include <vector>

#include "common/common_types.h"

namespace VideoCommon::Nvn {

enum class GpuContentKind : u32 {
    PoolPages = 1,
    TextureImage = 2,
    SparseTiles = 3,
};

enum class GpuContentRestore : u32 {
    Restored,
    Skipped,
    Failed,
};

struct GpuContentHeader {
    GpuContentKind kind{};
    u32 host_format{};
    u64 serial{};
    u64 offset{};
    u64 range{};
    u32 gpu_written{};
    u32 standin_class{};
    u32 gpu_levels{};
    u32 guest_rewritten{};
};
static_assert(sizeof(GpuContentHeader) == 48);

struct SparseTilesHeader {
    u32 tiles{};
    u32 tails{};
};

struct GpuContentStats {
    u64 pools{};
    u64 pool_bytes{};
    u64 pool_bytes_changed{};
    u64 textures{};
    u64 texture_bytes{};
    u64 sparse_textures{};
    u64 sparse_tiles{};
    u64 skipped_sparse{};
    u64 skipped_multisampled{};
    u64 skipped_large{};
    u64 skipped_unreferenced{};
};

using GpuContentEmit = std::function<bool(const GpuContentHeader&, std::span<const u8>)>;

inline constexpr u32 GPU_CONTENT_STANDIN_CLASSES = 4;
inline constexpr u64 GPU_CONTENT_PAGE = 4096;
inline constexpr u64 GPU_CONTENT_POOL_RANGE = u64{64} << 20;
inline constexpr u64 GPU_CONTENT_SPARSE_BYTES = u64{64} << 20;
inline constexpr u64 MAX_GPU_CONTENT_BYTES = u64{512} << 20;

struct GpuContentRun {
    u64 offset;
    std::span<const u8> bytes;
};

[[nodiscard]] std::vector<u8> EncodeChangedPages(std::span<const u8> gpu,
                                                 std::span<const u8> guest);
[[nodiscard]] bool DecodeChangedPages(std::span<const u8> payload, u64 range,
                                      std::vector<GpuContentRun>& runs);

}
