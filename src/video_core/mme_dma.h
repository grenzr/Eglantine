// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

#include "common/common_types.h"
#include "video_core/gpu_split.h"
#include "video_core/memory_manager.h"
#include "video_core/nx2.h"
#include "video_core/rasterizer_interface.h"

namespace Tegra::MmeDma {

inline constexpr u32 AddressHigh = 0x154;
inline constexpr u32 AddressLow = 0x155;
inline constexpr u32 DataRamAddress = 0x156;
inline constexpr u32 Read = 0x157;
inline constexpr u32 ReadFifoed = 0x158;
inline constexpr u32 Write = 0x159;
inline constexpr u32 Reduction = 0x15a;
inline constexpr u32 SysmemBarrier = 0x15b;
inline constexpr u32 Sync = 0x15c;
inline constexpr u32 MaxReadWords = 0x1000;

[[nodiscard]] constexpr bool IsRead(u32 method) {
    return method == Read || method == ReadFifoed;
}

[[nodiscard]] constexpr bool IsWrite(u32 method) {
    return method >= Write && method <= Sync;
}

[[nodiscard]] constexpr bool IsDma(u32 method) {
    return method >= Read && method <= Sync;
}

[[nodiscard]] constexpr GPUVAddr Address(u32 high, u32 low) {
    return (GPUVAddr{high & 0x1ffffff} << 32) | low;
}

[[nodiscard]] constexpr u32 ReductionBytes(u32 control) {
    return (control >> 8) & 1 ? sizeof(u64) : sizeof(u32);
}

template <typename Unsigned, typename Signed>
[[nodiscard]] constexpr Unsigned ReduceValue(u32 operation, bool is_signed, Unsigned value,
                                             Unsigned operand) {
    switch (operation) {
    case 0:
        return value + operand;
    case 1:
        return is_signed ? static_cast<Unsigned>((std::min)(static_cast<Signed>(value),
                                                            static_cast<Signed>(operand)))
                         : (std::min)(value, operand);
    case 2:
        return is_signed ? static_cast<Unsigned>((std::max)(static_cast<Signed>(value),
                                                            static_cast<Signed>(operand)))
                         : (std::max)(value, operand);
    case 3:
        return value >= operand ? 0 : value + 1;
    case 4:
        return value == 0 || value > operand ? operand : value - 1;
    case 5:
        return value & operand;
    case 6:
        return value | operand;
    default:
        return value ^ operand;
    }
}

[[nodiscard]] constexpr u64 Reduce(u32 control, u64 value, u64 operand) {
    const u32 operation = control & 7;
    const bool is_signed = ((control >> 4) & 3) == 1;
    if (ReductionBytes(control) == sizeof(u64)) {
        return ReduceValue<u64, s64>(operation, is_signed, value, operand);
    }
    return ReduceValue<u32, s32>(operation, is_signed, static_cast<u32>(value),
                                 static_cast<u32>(operand));
}

inline void FlushGpuData(MemoryManager& memory, GPUVAddr address, u64 bytes) {
    if (memory.IsMemoryDirty(address, bytes, VideoCommon::CacheType::BufferCache)) {
        memory.FlushRegion(address, bytes, VideoCommon::CacheType::BufferCache);
    }
    memory.FlushQueryResults(address, bytes);
}

inline void WriteWords(MemoryManager& memory, VideoCore::RasterizerInterface& rasterizer,
                       GPUVAddr address, std::span<const u32> words) {
    rasterizer.AccelerateInlineToMemory(
        address, words.size_bytes(),
        std::span<const u8>{reinterpret_cast<const u8*>(words.data()), words.size_bytes()});
    for (size_t i = 0; i < words.size(); ++i) {
        if (const auto device = memory.GpuToCpuAddress(address + i * sizeof(u32))) {
            Nx2SemaphoreWaiters::Get().OnWrite(*device, words[i]);
        }
    }
}

inline void ReduceMemory(MemoryManager& memory, VideoCore::RasterizerInterface& rasterizer,
                         GPUVAddr address, u32 control, u64 operand) {
    const u32 bytes = ReductionBytes(control);
    FlushGpuData(memory, address, bytes);
    std::array<u32, 2> words{};
    memory.ReadBlock(address, words.data(), bytes);
    const u64 result = Reduce(control, (u64{words[1]} << 32) | words[0], operand);
    words = {static_cast<u32>(result), static_cast<u32>(result >> 32)};
    WriteWords(memory, rasterizer, address,
               std::span<const u32>{words}.first(bytes / sizeof(u32)));
}

inline void RunWrite(VideoCommon::GpuSplit* split, MemoryManager& memory,
                     VideoCore::RasterizerInterface& rasterizer, std::span<u32> data_ram,
                     GPUVAddr address, u32 ram, u32 method, u32 value) {
    const auto queue = [&](const auto& func, GPUVAddr begin, u64 bytes) {
        if (split == nullptr) {
            func();
            return;
        }
        split->Defer(func, VideoCommon::GpuSplit::Effect::None);
        split->NoteWrite(memory, begin, bytes, VideoCommon::GpuSplit::WriteKind::Other);
    };
    switch (method) {
    case Write: {
        if (ram >= data_ram.size()) {
            break;
        }
        const auto words = data_ram.subspan(ram, (std::min<size_t>)(value, data_ram.size() - ram));
        constexpr size_t ChunkWords = 16;
        for (size_t done = 0; done < words.size(); done += ChunkWords) {
            const auto part = words.subspan(done, (std::min)(ChunkWords, words.size() - done));
            std::array<u32, ChunkWords> chunk{};
            std::ranges::copy(part, chunk.begin());
            const GPUVAddr begin = address + done * sizeof(u32);
            queue([memory = &memory, rasterizer = &rasterizer, begin, chunk,
                   count = part.size()] {
                WriteWords(*memory, *rasterizer, begin, std::span<const u32>{chunk}.first(count));
            }, begin, part.size_bytes());
        }
        break;
    }
    case Reduction: {
        const auto word = [&](size_t index) {
            return index < data_ram.size() ? data_ram[index] : 0U;
        };
        const u64 operand = (u64{word(size_t{ram} + 1)} << 32) | word(ram);
        queue([memory = &memory, rasterizer = &rasterizer, address, value, operand] {
            ReduceMemory(*memory, *rasterizer, address, value, operand);
        }, address, ReductionBytes(value));
        break;
    }
    case Sync:
        if (ram < data_ram.size()) {
            data_ram[ram] = value;
        }
        break;
    default:
        break;
    }
}

inline void RunRead(VideoCommon::GpuSplit* split, MemoryManager& memory, std::span<u32> data_ram,
                    std::vector<u32>& fifo, GPUVAddr address, u32 ram, u32 method, u32 count) {
    const u32 words = (std::min)(count, MaxReadWords);
    const u64 bytes = u64{words} * sizeof(u32);
    if (words == 0) {
        return;
    }
    if (split != nullptr) {
        split->Drain(VideoCommon::DrainSite::MacroDmaRead);
        split->Run([memory = &memory, address, bytes] { FlushGpuData(*memory, address, bytes); },
                   VideoCommon::DrainSite::MacroDmaFlush, VideoCommon::GpuSplit::FastDrawNeutral);
    } else {
        FlushGpuData(memory, address, bytes);
    }
    if (method == ReadFifoed) {
        const size_t old_size = fifo.size();
        fifo.resize(old_size + words);
        memory.ReadWordsUnsafe(address, fifo.data() + old_size, words);
    } else if (ram < data_ram.size()) {
        memory.ReadWordsUnsafe(address, data_ram.data() + ram,
                               (std::min<size_t>)(words, data_ram.size() - ram));
    }
}

}
