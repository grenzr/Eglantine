// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstring>
#include <limits>

#include "common/algorithm.h"
#include "common/assert.h"
#include "core/savestate/enabled.h"
#include "video_core/engines/engine_upload.h"
#include "video_core/guest_memory.h"
#include "video_core/memory_manager.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/textures/decoders.h"

namespace Tegra::Engines::Upload {

State::State(MemoryManager& memory_manager_, Registers& regs_)
    : regs{regs_}, memory_manager{memory_manager_} {}

State::~State() = default;

void State::BindRasterizer(VideoCore::RasterizerInterface* rasterizer_) {
    rasterizer = rasterizer_;
}

void State::ProcessExec(const bool is_linear_) {
    write_offset = 0;
    flushed_offset = 0;
    const u64 size = u64{regs.line_length_in} * regs.line_count;
    copy_size = size > (std::numeric_limits<u32>::max)() ? 0 : static_cast<u32>(size);
    inner_buffer.resize_destructive(copy_size);
    is_linear = is_linear_;
}

void State::ProcessData(const u32 data, const bool is_last_call) {
    const u32 sub_copy_size = (std::min)(4U, copy_size - write_offset);
    if (sub_copy_size != 0) {
        std::memcpy(inner_buffer.data() + write_offset, &data, sub_copy_size);
    }
    write_offset += sub_copy_size;
    if (!is_last_call) {
        return;
    }
    if (sub_copy_size == 0 && flushed_offset == write_offset) {
        return;
    }
    if (native_partial && is_linear && regs.line_count == 1) {
        const u32 count = write_offset - flushed_offset;
        if (count) {
            rasterizer->AccelerateInlineToMemory(regs.dest.Address() + flushed_offset, count,
                std::span<const u8>{inner_buffer.data() + flushed_offset, count});
            flushed_offset = write_offset;
        }
        return;
    }
    flushed_offset = write_offset;
    ProcessData(std::span<const u8>{inner_buffer.data(), write_offset});
}

void State::ProcessData(const u32* data, size_t num_data) {
    if (native_partial && is_linear && regs.line_count == 1) {
        if (write_offset > flushed_offset) {
            const u32 pending = write_offset - flushed_offset;
            rasterizer->AccelerateInlineToMemory(
                regs.dest.Address() + flushed_offset, pending,
                std::span<const u8>{inner_buffer.data() + flushed_offset, pending});
            flushed_offset = write_offset;
        }
        const auto count = std::min<size_t>(num_data * sizeof(u32), copy_size - write_offset);
        if (count) {
            if (Core::SaveState::Enabled()) {
                std::memcpy(inner_buffer.data() + write_offset, data, count);
            }
            rasterizer->AccelerateInlineToMemory(regs.dest.Address() + write_offset, count,
                std::span<const u8>{reinterpret_cast<const u8*>(data), count});
            write_offset += static_cast<u32>(count);
            flushed_offset = write_offset;
        }
        return;
    }
    std::span<const u8> read_buffer(reinterpret_cast<const u8*>(data), num_data * sizeof(u32));
    if (write_offset == 0 && read_buffer.size() >= copy_size) {
        write_offset = copy_size;
        flushed_offset = copy_size;
        ProcessData(read_buffer.first(copy_size));
        return;
    }
    const size_t count = (std::min)(read_buffer.size(), size_t{copy_size - write_offset});
    if (count != 0) {
        std::memcpy(inner_buffer.data() + write_offset, read_buffer.data(), count);
        write_offset += static_cast<u32>(count);
    }
    if (write_offset == copy_size && flushed_offset != copy_size) {
        flushed_offset = copy_size;
        ProcessData(inner_buffer);
    }
}

void State::ProcessData(std::span<const u8> read_buffer) {
    if (read_buffer.empty()) {
        return;
    }
    const GPUVAddr address{regs.dest.Address()};
    const u64 needed = u64{regs.line_length_in} * regs.line_count;
    if (is_linear) {
        const u64 line_length = regs.line_length_in;
        for (u64 line = 0; line_length != 0 && line < regs.line_count; ++line) {
            const u64 start = line * line_length;
            if (start >= read_buffer.size()) {
                break;
            }
            const u64 length = (std::min<u64>)(line_length, read_buffer.size() - start);
            const GPUVAddr dest_line = address + line * regs.dest.pitch;
            rasterizer->AccelerateInlineToMemory(
                dest_line, length, read_buffer.subspan(static_cast<size_t>(start), length));
        }
    } else {
        if (read_buffer.size() < needed) {
            return;
        }
        u32 width = regs.dest.width;
        u32 x_elements = regs.line_length_in;
        u32 x_offset = regs.dest.x;
        const u32 bpp_shift = Common::FoldRight(
            4U, [](u32 x, u32 y) { return (std::min)(x, static_cast<u32>(std::countr_zero(y))); },
            width, x_elements, x_offset, static_cast<u32>(address));
        width >>= bpp_shift;
        x_elements >>= bpp_shift;
        x_offset >>= bpp_shift;
        const u32 bytes_per_pixel = 1U << bpp_shift;
        const std::size_t dst_size = Tegra::Texture::CalculateSize(
            true, bytes_per_pixel, width, regs.dest.height, regs.dest.depth,
            regs.dest.BlockHeight(), regs.dest.BlockDepth());

        Tegra::Memory::GpuGuestMemoryScoped<u8,
                                            Tegra::Memory::GuestMemoryFlags::SafeReadCachedWrite>
            tmp(memory_manager, address, dst_size, &tmp_buffer);

        Tegra::Texture::SwizzleSubrect(tmp, read_buffer, bytes_per_pixel, width, regs.dest.height,
                                       regs.dest.depth, x_offset, regs.dest.y, x_elements,
                                       regs.line_count, regs.dest.BlockHeight(),
                                       regs.dest.BlockDepth(), regs.line_length_in);
    }
}

}
