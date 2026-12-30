// SPDX-FileCopyrightText: Copyright (c) 2026 seedds (nxnative)
// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later AND MIT

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <vector>

#include "common/boot_counter.h"
#include "common/div_ceil.h"
#include "common/logging.h"
#include "core/hle/nvn/hle_call.h"
#include "video_core/nvn/record.h"

namespace Core::NvnHle::Hle {
namespace {

namespace VC = VideoCommon::Nvn;

#define NVN_LOG_ONCE(flag, ...)                                                                  \
    do {                                                                                         \
        static Common::BootCounter flag;                                                         \
        if (flag.First()) {                                                                      \
            LOG_INFO(Core, __VA_ARGS__);                                                         \
        }                                                                                        \
    } while (false)


void nvnCommandBufferInitialize(Call& c) {
    const u64 cmd = c.args.NextPointer();
    static_cast<void>(c.args.NextPointer());
    c.ret.SetBool(c.rec.CommandBufferInitialize(cmd));
}

void nvnCommandBufferFinalize(Call& c) {
    c.rec.CommandBufferFinalize(c.args.NextPointer());
}

void nvnCommandBufferSetMemoryCallback(Call& c) {
    const u64 cmd = c.args.NextPointer();
    c.rec.SetMemoryCallback(cmd, c.args.NextPointer());
}

void nvnCommandBufferSetMemoryCallbackData(Call& c) {
    const u64 cmd = c.args.NextPointer();
    c.rec.SetMemoryCallbackData(cmd, c.args.NextPointer());
}

void nvnCommandBufferGetMemoryCallback(Call& c) {
    c.ret.SetU64(c.rec.GetMemoryCallback(c.args.NextPointer()));
}

void nvnCommandBufferGetMemoryCallbackData(Call& c) {
    c.ret.SetU64(c.rec.GetMemoryCallbackData(c.args.NextPointer()));
}

void nvnCommandBufferAddCommandMemory(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 pool = c.args.NextPointer();
    const s64 offset = c.args.NextS64();
    const u64 size = c.args.NextU64();
    c.rec.AddCommandMemory(cmd, pool, offset, size);
}

void nvnCommandBufferAddControlMemory(Call& c) {
    const u64 cmd = c.args.NextPointer();
    static_cast<void>(c.args.NextPointer());
    c.rec.AddControlMemory(cmd, c.args.NextU64());
}

void nvnCommandBufferGetCommandMemorySize(Call& c) {
    c.ret.SetU64(c.rec.GetCommandMemorySize(c.args.NextPointer()));
}

void nvnCommandBufferGetCommandMemoryUsed(Call& c) {
    c.ret.SetU64(c.rec.GetCommandMemoryUsed(c.args.NextPointer()));
}

void nvnCommandBufferGetCommandMemoryFree(Call& c) {
    c.ret.SetU64(c.rec.GetCommandMemoryFree(c.args.NextPointer()));
}

void nvnCommandBufferGetControlMemorySize(Call& c) {
    c.ret.SetU64(c.rec.GetControlMemorySize(c.args.NextPointer()));
}

void nvnCommandBufferGetControlMemoryUsed(Call& c) {
    static_cast<void>(c.args.NextPointer());
    c.ret.SetU64(0);
}

void nvnCommandBufferGetControlMemoryFree(Call& c) {
    c.ret.SetU64(c.rec.GetControlMemoryFree(c.args.NextPointer()));
}

void nvnCommandBufferBeginRecording(Call& c) {
    c.rec.BeginRecording(c.args.NextPointer());
}

void nvnCommandBufferEndRecording(Call& c) {
    c.ret.SetU64(c.rec.EndRecording(c.args.NextPointer()));
}

void nvnCommandBufferIsRecording(Call& c) {
    c.ret.SetBool(c.rec.IsRecording(c.args.NextPointer()));
}

void nvnCommandBufferCallCommands(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const s32 count = c.args.NextS32();
    c.rec.CallCommands(cmd, count, c.args.NextPointer());
}


void nvnCommandBufferClearTexture(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 texture = c.args.NextPointer();
    const u64 view = c.args.NextPointer();
    const u64 region = c.args.NextPointer();
    const u64 values = c.args.NextPointer();
    c.rec.ClearTexture(cmd, texture, view, region, values, c.args.NextU32(), false);
}

void nvnCommandBufferClearTextureInteger(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 texture = c.args.NextPointer();
    const u64 view = c.args.NextPointer();
    const u64 region = c.args.NextPointer();
    const u64 values = c.args.NextPointer();
    c.rec.ClearTexture(cmd, texture, view, region, values, c.args.NextU32(), true);
}

void nvnCommandBufferClearBuffer(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 address = c.args.NextU64();
    const u64 size = c.args.NextU64();
    c.rec.ClearBuffer(cmd, address, size, c.args.NextU32());
}

struct GuestDirtyTileMapParameters {
    u64 texture;
    u64 view;
    VC::CopyRegion region;
    u32 clear_index_mask;
    u32 color_count;
    u64 address;
    u32 row_stride;
    u32 slice_stride;
    u64 counter_address;
    u64 color_table;
    u64 color_result;
    u32 color_stride;
    u32 tile_width;
    u32 tile_height;
    u32 flags;
    u32 depth_mask;
    u32 stencil_mask;
    std::array<u8, 4> expand;
    u32 reserved;
};
static_assert(offsetof(GuestDirtyTileMapParameters, clear_index_mask) == 0x28);
static_assert(offsetof(GuestDirtyTileMapParameters, address) == 0x30);
static_assert(offsetof(GuestDirtyTileMapParameters, color_table) == 0x48);
static_assert(offsetof(GuestDirtyTileMapParameters, color_stride) == 0x58);
static_assert(offsetof(GuestDirtyTileMapParameters, flags) == 0x64);
static_assert(offsetof(GuestDirtyTileMapParameters, expand) == 0x70);
static_assert(sizeof(GuestDirtyTileMapParameters) == 0x78);

constexpr u32 DirtyTileMapBitmask = 1;
constexpr u32 DefaultDirtyTileSize = 16;
constexpr u64 MaxDirtyTileMapBytes = 1 << 20;

#define DIRTY_TILE_FIELD(member) offsetof(GuestDirtyTileMapParameters, member)

template <typename T>
void SetDirtyTileField(Call& c, u64 params, size_t offset, T value) {
    c.Store<T>(params + offset, value);
}

template <typename T>
void GetDirtyTileField(Call& c, u64 params, size_t offset) {
    if (const u64 out = c.args.NextPointer(); out != 0) {
        c.Store<T>(out, c.Load<T>(params + offset));
    }
}

void nvnDirtyTileMapParametersSetDefaults(Call& c) {
    GuestDirtyTileMapParameters params{};
    params.color_stride = 1;
    params.tile_width = DefaultDirtyTileSize;
    params.tile_height = DefaultDirtyTileSize;
    c.Store(c.args.NextPointer(), params);
}

void nvnDirtyTileMapParametersSetTexture(Call& c) {
    const u64 params = c.args.NextPointer();
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(texture), c.args.NextPointer());
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(view), c.args.NextPointer());
    if (const u64 region = c.args.NextPointer(); region != 0) {
        SetDirtyTileField(c, params, DIRTY_TILE_FIELD(region), c.Load<VC::CopyRegion>(region));
    }
}

void nvnDirtyTileMapParametersSetInputs(Call& c) {
    const u64 params = c.args.NextPointer();
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(flags), c.args.NextU32());
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(clear_index_mask), c.args.NextU32());
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(tile_width), c.args.NextU32());
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(tile_height), c.args.NextU32());
}

void nvnDirtyTileMapParametersSetOutputs(Call& c) {
    const u64 params = c.args.NextPointer();
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(address), c.args.NextU64());
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(row_stride), c.args.NextU32());
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(slice_stride), c.args.NextU32());
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(counter_address), c.args.NextU64());
}

void nvnDirtyTileMapParametersSetConstantColorTable(Call& c) {
    const u64 params = c.args.NextPointer();
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(color_table), c.args.NextU64());
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(color_count), c.args.NextU32());
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(color_stride), c.args.NextU32());
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(color_result), c.args.NextU64());
}

void nvnDirtyTileMapParametersSetDepthStencilMask(Call& c) {
    const u64 params = c.args.NextPointer();
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(depth_mask), c.args.NextU32());
    SetDirtyTileField(c, params, DIRTY_TILE_FIELD(stencil_mask), c.args.NextU32());
}

void nvnDirtyTileMapParametersSetExpandFootprint(Call& c) {
    const u64 params = c.args.NextPointer();
    for (size_t i = 0; i < 4; ++i) {
        SetDirtyTileField(c, params, DIRTY_TILE_FIELD(expand) + i,
                          static_cast<u8>(c.args.NextU32()));
    }
}

void nvnDirtyTileMapParametersGetTexture(Call& c) {
    const u64 params = c.args.NextPointer();
    GetDirtyTileField<u64>(c, params, DIRTY_TILE_FIELD(texture));
    GetDirtyTileField<u64>(c, params, DIRTY_TILE_FIELD(view));
    GetDirtyTileField<VC::CopyRegion>(c, params, DIRTY_TILE_FIELD(region));
}

void nvnDirtyTileMapParametersGetInputs(Call& c) {
    const u64 params = c.args.NextPointer();
    GetDirtyTileField<u32>(c, params, DIRTY_TILE_FIELD(flags));
    GetDirtyTileField<u32>(c, params, DIRTY_TILE_FIELD(clear_index_mask));
    GetDirtyTileField<u32>(c, params, DIRTY_TILE_FIELD(tile_width));
    GetDirtyTileField<u32>(c, params, DIRTY_TILE_FIELD(tile_height));
}

void nvnDirtyTileMapParametersGetOutputs(Call& c) {
    const u64 params = c.args.NextPointer();
    GetDirtyTileField<u64>(c, params, DIRTY_TILE_FIELD(address));
    GetDirtyTileField<u32>(c, params, DIRTY_TILE_FIELD(row_stride));
    GetDirtyTileField<u32>(c, params, DIRTY_TILE_FIELD(slice_stride));
    GetDirtyTileField<u64>(c, params, DIRTY_TILE_FIELD(counter_address));
}

void nvnDirtyTileMapParametersGetConstantColorTable(Call& c) {
    const u64 params = c.args.NextPointer();
    GetDirtyTileField<u64>(c, params, DIRTY_TILE_FIELD(color_table));
    GetDirtyTileField<u32>(c, params, DIRTY_TILE_FIELD(color_count));
    GetDirtyTileField<u32>(c, params, DIRTY_TILE_FIELD(color_stride));
    GetDirtyTileField<u64>(c, params, DIRTY_TILE_FIELD(color_result));
}

void nvnDirtyTileMapParametersGetDepthStencilMask(Call& c) {
    const u64 params = c.args.NextPointer();
    GetDirtyTileField<u32>(c, params, DIRTY_TILE_FIELD(depth_mask));
    GetDirtyTileField<u32>(c, params, DIRTY_TILE_FIELD(stencil_mask));
}

void nvnDirtyTileMapParametersGetExpandFootprint(Call& c) {
    const u64 params = c.args.NextPointer();
    for (size_t i = 0; i < 4; ++i) {
        GetDirtyTileField<u8>(c, params, DIRTY_TILE_FIELD(expand) + i);
    }
}

#undef DIRTY_TILE_FIELD

void RecordDirtyTileMap(Call& c, u64 cmd, const GuestDirtyTileMapParameters& p) {
    if (p.region.width <= 0 || p.region.height <= 0 || p.tile_width == 0 || p.tile_height == 0) {
        return;
    }
    if ((p.flags & DirtyTileMapBitmask) == 0) {
        NVN_LOG_ONCE(once, "[nvn] a dirty tile map with flags {:#x} is not supported, not written",
                     p.flags);
        return;
    }
    const u64 tiles = Common::DivCeil<u64>(static_cast<u32>(p.region.width), p.tile_width);
    const u64 rows = Common::DivCeil<u64>(static_cast<u32>(p.region.height), p.tile_height);
    const u64 slices = p.region.depth >= 2 ? static_cast<u32>(p.region.depth) : 1;
    const u64 row_bytes = Common::DivCeil<u64>(tiles, 8U);
    const u64 row_stride = p.row_stride != 0 ? p.row_stride : row_bytes;
    const u64 slice_stride = p.slice_stride != 0 ? p.slice_stride : row_stride * rows;
    if (row_stride < row_bytes || rows * slices > MaxDirtyTileMapBytes ||
        row_stride * rows > MaxDirtyTileMapBytes) {
        NVN_LOG_ONCE(once, "[nvn] a dirty tile map of {}x{}x{} tiles with stride {} is not written",
                     tiles, rows, slices, row_stride);
        return;
    }
    std::vector<u8> row(row_bytes, 0xFF);
    if (tiles % 8 != 0) {
        row.back() = static_cast<u8>((1U << (tiles % 8)) - 1);
    }
    const bool packed = row_stride - row_bytes < sizeof(u32);
    std::vector<u8> map;
    if (packed) {
        map.resize(row_stride * (rows - 1) + row_bytes);
        for (u64 y = 0; y < rows; ++y) {
            std::ranges::copy(row, map.begin() + static_cast<std::ptrdiff_t>(y * row_stride));
        }
    }
    for (u64 z = 0; p.address != 0 && z < slices; ++z) {
        const u64 slice = p.address + z * slice_stride;
        if (packed) {
            c.rec.WriteBuffer(cmd, slice, map);
            continue;
        }
        for (u64 y = 0; y < rows; ++y) {
            c.rec.WriteBuffer(cmd, slice + y * row_stride, row);
        }
    }
    if (p.counter_address != 0) {
        constexpr std::array<u8, sizeof(u32)> AnyDirty{1, 0, 0, 0};
        c.rec.WriteBuffer(cmd, p.counter_address, AnyDirty);
    }
}

void nvnCommandBufferComputeDirtyTileMapEx(Call& c) {
    const u64 cmd = c.args.NextPointer();
    RecordDirtyTileMap(c, cmd, c.Load<GuestDirtyTileMapParameters>(c.args.NextPointer()));
}

void nvnCommandBufferComputeDirtyTileMap(Call& c) {
    const u64 cmd = c.args.NextPointer();
    GuestDirtyTileMapParameters params{};
    params.texture = c.args.NextPointer();
    params.view = c.args.NextPointer();
    params.region = c.Load<VC::CopyRegion>(c.args.NextPointer());
    params.clear_index_mask = c.args.NextU32();
    params.address = c.args.NextU64();
    params.row_stride = c.args.NextU32();
    params.slice_stride = c.args.NextU32();
    params.tile_width = DefaultDirtyTileSize;
    params.tile_height = DefaultDirtyTileSize;
    params.flags = DirtyTileMapBitmask;
    RecordDirtyTileMap(c, cmd, params);
}

void nvnCommandBufferCopyBufferToBuffer(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 src = c.args.NextU64();
    const u64 dst = c.args.NextU64();
    const u64 size = c.args.NextU64();
    c.rec.CopyBufferToBuffer(cmd, src, dst, size, c.args.NextU32());
}

void nvnCommandBufferCopyBufferToTexture(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 src = c.args.NextU64();
    const u64 texture = c.args.NextPointer();
    const u64 view = c.args.NextPointer();
    const u64 region = c.args.NextPointer();
    c.rec.CopyBufferToTexture(cmd, src, texture, view, region, c.args.NextU32());
}

void nvnCommandBufferCopyTextureToBuffer(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 texture = c.args.NextPointer();
    const u64 view = c.args.NextPointer();
    const u64 region = c.args.NextPointer();
    const u64 dst = c.args.NextU64();
    c.rec.CopyTextureToBuffer(cmd, texture, view, region, dst, c.args.NextU32());
}

void nvnCommandBufferCopyTextureToTexture(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 src = c.args.NextPointer();
    const u64 src_view = c.args.NextPointer();
    const u64 src_region = c.args.NextPointer();
    const u64 dst = c.args.NextPointer();
    const u64 dst_view = c.args.NextPointer();
    const u64 dst_region = c.args.NextPointer();
    c.rec.CopyTextureToTexture(cmd, src, src_view, src_region, dst, dst_view, dst_region,
                               c.args.NextU32());
}

void nvnCommandBufferDownsample(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 src = c.args.NextPointer();
    c.rec.Downsample(cmd, src, c.args.NextPointer());
}

constexpr u32 CopyFlagResolve = 0x40000000;

void nvnCommandBufferDownsampleTextureView(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 src = c.args.NextPointer();
    const u64 src_view = c.args.NextPointer();
    const u64 dst = c.args.NextPointer();
    const u64 dst_view = c.args.NextPointer();
    if (src_view == 0 && dst_view == 0) {
        c.rec.Downsample(cmd, src, dst);
        return;
    }
    const auto src_desc = c.rec.GetTexture(src);
    const auto dst_desc = c.rec.GetTexture(dst);
    if (!src_desc || !dst_desc) {
        return;
    }
    const VC::CopyRegion regions[2] = {
        {0, 0, 0, static_cast<s32>(src_desc->width), static_cast<s32>(src_desc->height), 1},
        {0, 0, 0, static_cast<s32>(dst_desc->width), static_cast<s32>(dst_desc->height), 1},
    };
    const u64 scratch = (c.ctx.sp - sizeof(regions)) & ~u64{15};
    if (!c.mem.Write(scratch, regions, sizeof(regions))) {
        return;
    }
    c.rec.CopyTextureToTexture(cmd, src, src_view, scratch, dst, dst_view,
                               scratch + sizeof(VC::CopyRegion), CopyFlagResolve);
}

void nvnCommandBufferSetCopyRowStride(Call& c) {
    const u64 cmd = c.args.NextPointer();
    c.rec.SetCopyRowStride(cmd, c.args.NextS64());
}

void nvnCommandBufferSetCopyImageStride(Call& c) {
    const u64 cmd = c.args.NextPointer();
    c.rec.SetCopyImageStride(cmd, c.args.NextS64());
}

void nvnCommandBufferGetCopyRowStride(Call& c) {
    c.ret.SetU64(static_cast<u64>(c.rec.GetCopyRowStride(c.args.NextPointer())));
}

void nvnCommandBufferGetCopyImageStride(Call& c) {
    c.ret.SetU64(static_cast<u64>(c.rec.GetCopyImageStride(c.args.NextPointer())));
}

void nvnCommandBufferUpdateUniformBuffer(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 address = c.args.NextU64();
    static_cast<void>(c.args.NextU64());
    const u32 offset = static_cast<u32>(c.args.NextU64());
    const u32 size = static_cast<u32>(c.args.NextU64()) & ~3U;
    c.rec.UpdateUniformBuffer(cmd, address, offset, size, c.args.NextPointer());
}


void nvnCommandBufferFenceSync(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 sync = c.args.NextPointer();
    const u32 condition = c.args.NextU32();
    c.rec.FenceSync(cmd, sync, condition, c.args.NextU32());
}

void nvnCommandBufferWaitSync(Call& c) {
    const u64 cmd = c.args.NextPointer();
    c.rec.WaitSync(cmd, c.args.NextPointer());
}

void nvnCommandBufferSignalEvent(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 event = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    const u32 location = c.args.NextU32();
    const u32 flags = c.args.NextU32();
    c.rec.SignalEvent(cmd, event, mode, location, flags, c.args.NextU32());
}

void nvnCommandBufferWaitEvent(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 event = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    c.rec.WaitEvent(cmd, event, mode, c.args.NextU32());
}

void nvnCommandBufferReportValue(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 value = c.args.NextU32();
    c.rec.ReportValue(cmd, value, c.args.NextU64());
}

void nvnCommandBufferReportCounter(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 type = c.args.NextU32();
    c.rec.ReportCounter(cmd, type, c.args.NextU64());
}

void nvnCommandBufferResetCounter(Call& c) {
    const u64 cmd = c.args.NextPointer();
    c.rec.ResetCounter(cmd, c.args.NextU32());
}

void nvnCommandBufferBarrier(Call& c) {
    const u64 cmd = c.args.NextPointer();
    c.rec.Barrier(cmd, c.args.NextU32());
}


void nvnCommandBufferDrawArrays(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    const s32 first = c.args.NextS32();
    const u32 count = c.args.NextU32();
    c.rec.DrawArrays(cmd, mode, first, count, 1, 0);
}

void nvnCommandBufferDrawArraysInstanced(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    const s32 first = c.args.NextS32();
    const u32 count = c.args.NextU32();
    const u32 base_instance = c.args.NextU32();
    const u32 instances = c.args.NextU32();
    c.rec.DrawArrays(cmd, mode, first, count, instances, base_instance);
}

void nvnCommandBufferDrawArraysIndirect(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    c.rec.DrawArraysIndirect(cmd, mode, c.args.NextU64());
}

void nvnCommandBufferDrawElements(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    const u32 index_type = c.args.NextU32();
    const u32 count = c.args.NextU32();
    c.rec.DrawElements(cmd, mode, index_type, count, c.args.NextU64(), 0, 0, 1);
}

void nvnCommandBufferDrawElementsBaseVertex(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    const u32 index_type = c.args.NextU32();
    const u32 count = c.args.NextU32();
    const u64 indices = c.args.NextU64();
    c.rec.DrawElements(cmd, mode, index_type, count, indices, c.args.NextS32(), 0, 1);
}

void nvnCommandBufferDrawElementsInstanced(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    const u32 index_type = c.args.NextU32();
    const u32 count = c.args.NextU32();
    const u64 indices = c.args.NextU64();
    const s32 base_vertex = c.args.NextS32();
    const u32 base_instance = c.args.NextU32();
    const u32 instances = c.args.NextU32();
    c.rec.DrawElements(cmd, mode, index_type, count, indices, base_vertex, base_instance,
                       instances);
}

void nvnCommandBufferDrawElementsIndirect(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    const u32 index_type = c.args.NextU32();
    const u64 indices = c.args.NextU64();
    c.rec.DrawElementsIndirect(cmd, mode, index_type, indices, c.args.NextU64());
}

void nvnCommandBufferMultiDrawArraysIndirectCount(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    const u64 indirect = c.args.NextU64();
    const u64 count_address = c.args.NextU64();
    const s32 max_draws = c.args.NextS32();
    const s64 stride = c.args.NextS64();
    c.rec.MultiDrawArraysIndirectCount(cmd, mode, indirect, count_address,
                                       max_draws < 0 ? 0 : static_cast<u32>(max_draws), stride);
}

void nvnCommandBufferMultiDrawElementsIndirectCount(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    const u32 index_type = c.args.NextU32();
    const u64 indices = c.args.NextU64();
    const u64 indirect = c.args.NextU64();
    const u64 count_address = c.args.NextU64();
    const s32 max_draws = c.args.NextS32();
    const s64 stride = c.args.NextS64();
    c.rec.MultiDrawElementsIndirectCount(cmd, mode, index_type, indices, indirect, count_address,
                                         max_draws < 0 ? 0 : static_cast<u32>(max_draws),
                                         stride);
}

void nvnCommandBufferDrawTexture(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 handle = c.args.NextU64();
    const u64 dst = c.args.NextPointer();
    c.rec.DrawTexture(cmd, handle, dst, c.args.NextPointer());
}

void nvnCommandBufferDispatchCompute(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 x = c.args.NextU32();
    const u32 y = c.args.NextU32();
    const u32 z = c.args.NextU32();
    c.rec.DispatchCompute(cmd, x, y, z, c.ctx.lr);
}

void nvnCommandBufferDispatchComputeIndirect(Call& c) {
    const u64 cmd = c.args.NextPointer();
    c.rec.DispatchComputeIndirect(cmd, c.args.NextU64(), c.ctx.lr);
}

constexpr u32 MESH_TASKS_1D_ARGS_BYTES = 8;
constexpr u32 MESH_TASKS_3D_ARGS_BYTES = 12;

void nvnCommandBufferDrawMeshTasks(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 first = c.args.NextU32();
    const u32 count = c.args.NextU32();
    c.rec.DrawMeshTasks(cmd, 1, first, count, 1, 1);
}

void nvnCommandBufferDrawMeshTasks3D(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 x = c.args.NextU32();
    const u32 y = c.args.NextU32();
    const u32 z = c.args.NextU32();
    c.rec.DrawMeshTasks(cmd, 3, 0, x, y, z);
}

void nvnCommandBufferDrawMeshTasksIndirect(Call& c) {
    const u64 cmd = c.args.NextPointer();
    c.rec.DrawMeshTasksIndirect(cmd, 1, c.args.NextU64(), 0, 1, 0);
}

void nvnCommandBufferDrawMeshTasks3DIndirect(Call& c) {
    const u64 cmd = c.args.NextPointer();
    c.rec.DrawMeshTasksIndirect(cmd, 3, c.args.NextU64(), 0, 1, 0);
}

template <u32 Dims, bool HasCount>
void MultiDrawMeshTasksImpl(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u64 indirect = c.args.NextU64();
    const u64 count_address = HasCount ? c.args.NextU64() : 0;
    const s32 draws = c.args.NextS32();
    const s32 stride = c.args.NextS32();
    if (draws <= 0) {
        return;
    }
    constexpr u32 args_bytes = Dims == 1 ? MESH_TASKS_1D_ARGS_BYTES : MESH_TASKS_3D_ARGS_BYTES;
    c.rec.DrawMeshTasksIndirect(cmd, Dims, indirect, count_address, static_cast<u32>(draws),
                                stride > 0 ? static_cast<u32>(stride) : args_bytes);
}


template <bool Compute>
void PushConstants(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 block = c.args.NextU32();
    const u32 offset = c.args.NextU32();
    u32 size = c.args.NextU32();
    const u64 data = c.args.NextPointer();
    if (size > 0xFF) {
        size = 0x100;
    }
    if (size < 4) {
        return;
    }
    c.rec.PushConstants(cmd, Compute, block, Compute ? offset & ~3U : offset & 0xFFU, size & ~3U,
                        data);
}

void nvnCommandBufferPushGraphicsConstants(Call& c) {
    PushConstants<false>(c);
}

void nvnCommandBufferPushComputeConstants(Call& c) {
    PushConstants<true>(c);
}


void nvnCommandBufferBindTransformFeedbackBuffer(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const s32 index = c.args.NextS32();
    const u64 address = c.args.NextU64();
    c.rec.BindTransformFeedbackBuffer(cmd, index, address, c.args.NextU64());
}

void nvnCommandBufferBindTransformFeedbackBuffers(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const s32 first = c.args.NextS32();
    const s32 count = c.args.NextS32();
    const u64 ranges = c.args.NextPointer();
    constexpr s64 TransformFeedbackSlots = 4;
    if (first < 0 || count < 0 || s64{first} + s64{count} > TransformFeedbackSlots) {
        return;
    }
    for (s32 i = 0; i < count; ++i) {
        const auto range = c.Load<VC::BufferRange>(ranges + static_cast<u64>(i) * sizeof(VC::BufferRange));
        c.rec.BindTransformFeedbackBuffer(cmd, first + i, range.address, range.size);
    }
}

template <u32 What>
void TransformFeedbackState(Call& c) {
    const u64 cmd = c.args.NextPointer();
    c.rec.TransformFeedbackState(cmd, What, c.args.NextU64());
}

void nvnCommandBufferDrawTransformFeedback(Call& c) {
    const u64 cmd = c.args.NextPointer();
    const u32 mode = c.args.NextU32();
    c.rec.DrawTransformFeedback(cmd, mode, c.args.NextU64());
}


void NoOp(Call& c) {
    static_cast<void>(c);
}

void nvnCommandBufferSetRecordingMode(Call& c) {
    static_cast<void>(c.args.NextPointer());
    const s32 mode = c.args.NextS32();
    NVN_LOG_ONCE(logged, "[nvn] nvnCommandBufferSetRecordingMode {}: the host records every command buffer alike", mode);
}

void nvnCommandBufferSetConservativeRasterDilate(Call& c) {
    NVN_LOG_ONCE(logged, "[nvn] SetConservativeRasterDilate: ignored by the host");
    static_cast<void>(c);
}

void nvnCommandBufferSetConservativeRasterMode(Call& c) {
    NVN_LOG_ONCE(logged, "[nvn] SetConservativeRasterMode: ignored by the host");
    static_cast<void>(c);
}

void nvnCommandBufferSetSubpixelPrecisionBias(Call& c) {
    NVN_LOG_ONCE(logged, "[nvn] SetSubpixelPrecisionBias: ignored by the host");
    static_cast<void>(c);
}

}

void RegisterCommandBufferFunctions(Registry& registry) {
    NVN_HLE(registry, nvnCommandBufferInitialize);
    NVN_HLE(registry, nvnCommandBufferFinalize);
    NVN_HLE(registry, nvnCommandBufferSetMemoryCallback);
    NVN_HLE(registry, nvnCommandBufferSetMemoryCallbackData);
    NVN_HLE(registry, nvnCommandBufferGetMemoryCallback);
    NVN_HLE(registry, nvnCommandBufferGetMemoryCallbackData);
    NVN_HLE(registry, nvnCommandBufferAddCommandMemory);
    NVN_HLE(registry, nvnCommandBufferAddControlMemory);
    NVN_HLE(registry, nvnCommandBufferGetCommandMemorySize);
    NVN_HLE(registry, nvnCommandBufferGetCommandMemoryUsed);
    NVN_HLE(registry, nvnCommandBufferGetCommandMemoryFree);
    NVN_HLE(registry, nvnCommandBufferGetControlMemorySize);
    NVN_HLE(registry, nvnCommandBufferGetControlMemoryUsed);
    NVN_HLE(registry, nvnCommandBufferGetControlMemoryFree);
    NVN_HLE(registry, nvnCommandBufferBeginRecording);
    NVN_HLE(registry, nvnCommandBufferEndRecording);
    NVN_HLE(registry, nvnCommandBufferIsRecording);
    registry.Add<&nvnCommandBufferCallCommands>("nvnCommandBufferCallCommands",
        &Registry::Record<VideoCommon::Nvn::ScalarCommand::CallCommands>);
    registry.Add<&nvnCommandBufferCallCommands>("nvnCommandBufferCopyCommands");

    NVN_HLE(registry, nvnCommandBufferClearTexture);
    registry.Add<&nvnCommandBufferClearTextureInteger>("nvnCommandBufferClearTexturei");
    registry.Add<&nvnCommandBufferClearTextureInteger>("nvnCommandBufferClearTextureui");
    NVN_HLE(registry, nvnCommandBufferClearBuffer);
    NVN_HLE(registry, nvnCommandBufferComputeDirtyTileMap);
    NVN_HLE(registry, nvnCommandBufferComputeDirtyTileMapEx);
    NVN_HLE(registry, nvnDirtyTileMapParametersGetConstantColorTable);
    NVN_HLE(registry, nvnDirtyTileMapParametersGetDepthStencilMask);
    NVN_HLE(registry, nvnDirtyTileMapParametersGetExpandFootprint);
    NVN_HLE(registry, nvnDirtyTileMapParametersGetInputs);
    NVN_HLE(registry, nvnDirtyTileMapParametersGetOutputs);
    NVN_HLE(registry, nvnDirtyTileMapParametersGetTexture);
    NVN_HLE(registry, nvnDirtyTileMapParametersSetConstantColorTable);
    NVN_HLE(registry, nvnDirtyTileMapParametersSetDefaults);
    NVN_HLE(registry, nvnDirtyTileMapParametersSetDepthStencilMask);
    NVN_HLE(registry, nvnDirtyTileMapParametersSetExpandFootprint);
    NVN_HLE(registry, nvnDirtyTileMapParametersSetInputs);
    NVN_HLE(registry, nvnDirtyTileMapParametersSetOutputs);
    NVN_HLE(registry, nvnDirtyTileMapParametersSetTexture);
    NVN_HLE(registry, nvnCommandBufferCopyBufferToBuffer);
    NVN_HLE(registry, nvnCommandBufferCopyBufferToTexture);
    NVN_HLE(registry, nvnCommandBufferCopyTextureToBuffer);
    NVN_HLE(registry, nvnCommandBufferCopyTextureToTexture);
    NVN_HLE(registry, nvnCommandBufferDownsample);
    registry.Add<&nvnCommandBufferDownsample>("nvnCommandBufferTiledDownsample");
    NVN_HLE(registry, nvnCommandBufferDownsampleTextureView);
    registry.Add<&nvnCommandBufferDownsampleTextureView>(
        "nvnCommandBufferTiledDownsampleTextureView");
    NVN_HLE(registry, nvnCommandBufferSetCopyRowStride);
    NVN_HLE(registry, nvnCommandBufferSetCopyImageStride);
    NVN_HLE(registry, nvnCommandBufferGetCopyRowStride);
    NVN_HLE(registry, nvnCommandBufferGetCopyImageStride);
    NVN_HLE(registry, nvnCommandBufferUpdateUniformBuffer);

    NVN_HLE(registry, nvnCommandBufferFenceSync);
    NVN_HLE(registry, nvnCommandBufferWaitSync);
    NVN_HLE(registry, nvnCommandBufferSignalEvent);
    NVN_HLE(registry, nvnCommandBufferWaitEvent);
    NVN_HLE(registry, nvnCommandBufferReportValue);
    NVN_HLE(registry, nvnCommandBufferReportCounter);
    NVN_HLE(registry, nvnCommandBufferResetCounter);
    NVN_HLE(registry, nvnCommandBufferBarrier);

    NVN_HLE(registry, nvnCommandBufferDrawArrays);
    NVN_HLE(registry, nvnCommandBufferDrawArraysInstanced);
    NVN_HLE(registry, nvnCommandBufferDrawArraysIndirect);
    NVN_HLE(registry, nvnCommandBufferDrawElements);
    NVN_HLE(registry, nvnCommandBufferDrawElementsBaseVertex);
    NVN_HLE(registry, nvnCommandBufferDrawElementsInstanced);
    NVN_HLE(registry, nvnCommandBufferDrawElementsIndirect);
    NVN_HLE(registry, nvnCommandBufferMultiDrawArraysIndirectCount);
    NVN_HLE(registry, nvnCommandBufferMultiDrawElementsIndirectCount);
    NVN_HLE(registry, nvnCommandBufferDrawTexture);
    NVN_HLE(registry, nvnCommandBufferDispatchCompute);
    NVN_HLE(registry, nvnCommandBufferDispatchComputeIndirect);
    NVN_HLE(registry, nvnCommandBufferDrawMeshTasks);
    NVN_HLE(registry, nvnCommandBufferDrawMeshTasks3D);
    NVN_HLE(registry, nvnCommandBufferDrawMeshTasksIndirect);
    NVN_HLE(registry, nvnCommandBufferDrawMeshTasks3DIndirect);
    registry.Add<&MultiDrawMeshTasksImpl<1, false>>("nvnCommandBufferMultiDrawMeshTasksIndirect");
    registry.Add<&MultiDrawMeshTasksImpl<1, true>>(
        "nvnCommandBufferMultiDrawMeshTasksIndirectCount");
    registry.Add<&MultiDrawMeshTasksImpl<3, false>>(
        "nvnCommandBufferMultiDrawMeshTasks3DIndirect");
    registry.Add<&MultiDrawMeshTasksImpl<3, true>>(
        "nvnCommandBufferMultiDrawMeshTasks3DIndirectCount");

    NVN_HLE(registry, nvnCommandBufferPushGraphicsConstants);
    NVN_HLE(registry, nvnCommandBufferPushComputeConstants);

    NVN_HLE(registry, nvnCommandBufferBindTransformFeedbackBuffer);
    NVN_HLE(registry, nvnCommandBufferBindTransformFeedbackBuffers);
    registry.Add<&TransformFeedbackState<0>>("nvnCommandBufferBeginTransformFeedback");
    registry.Add<&TransformFeedbackState<1>>("nvnCommandBufferEndTransformFeedback");
    registry.Add<&TransformFeedbackState<2>>("nvnCommandBufferPauseTransformFeedback");
    registry.Add<&TransformFeedbackState<3>>("nvnCommandBufferResumeTransformFeedback");
    NVN_HLE(registry, nvnCommandBufferDrawTransformFeedback);

    NVN_HLE(registry, nvnCommandBufferSetRecordingMode);
    NVN_HLE(registry, nvnCommandBufferSetConservativeRasterDilate);
    NVN_HLE(registry, nvnCommandBufferSetConservativeRasterMode);
    NVN_HLE(registry, nvnCommandBufferSetSubpixelPrecisionBias);
    static constexpr std::string_view NoOps[] = {
        "nvnCommandBufferSetDebugLabel",
        "nvnCommandBufferSetCommandMemoryCallbackEnabled",
        "nvnCommandBufferSetControlMemoryCallbackEnabled",
        "nvnCommandBufferSetTiledCacheAction",
        "nvnCommandBufferSetTiledCacheTileSize",
        "nvnCommandBufferSetShaderScratchMemory",
        "nvnCommandBufferSaveZCullData",
        "nvnCommandBufferRestoreZCullData",
        "nvnCommandBufferSetStencilCullCriteria",
        "nvnCommandBufferDiscardColor",
        "nvnCommandBufferDiscardDepthStencil",
        "nvnCommandBufferSetColorReductionEnable",
        "nvnCommandBufferSetColorReductionThresholds",
        "nvnCommandBufferSetComputeWorkloadPriority",
        "nvnCommandBufferSetGraphicsWorkloadPriority",
        "nvnCommandBufferPushDebugGroup",
        "nvnCommandBufferPushDebugGroupStatic",
        "nvnCommandBufferPushDebugGroupDynamic",
        "nvnCommandBufferPushDebugGroupCompute",
        "nvnCommandBufferPushDebugGroupGraphics",
        "nvnCommandBufferPopDebugGroup",
        "nvnCommandBufferPopDebugGroupId",
        "nvnCommandBufferPopDebugGroupCompute",
        "nvnCommandBufferPopDebugGroupGraphics",
        "nvnCommandBufferInsertDebugMarker",
        "nvnCommandBufferInsertDebugMarkerStatic",
        "nvnCommandBufferInsertDebugMarkerDynamic",
        "nvnCommandBufferInsertDebugMarkerCompute",
        "nvnCommandBufferInsertDebugMarkerGraphics",
        "nvnCommandBufferInsertCheckpointStatic",
        "nvnCommandBufferInsertCheckpointDynamic",
    };
    for (const std::string_view name : NoOps) {
        registry.Add<&NoOp>(name);
    }
}

}
