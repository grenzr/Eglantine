// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <type_traits>

#include "common/common_types.h"
#include "shader_recompiler/shader_info.h"

namespace VideoCommon::Nx2ComputeWrites {

static constexpr size_t MaxWrittenSsbos = 8;
static constexpr size_t MaxWrittenImages = 4;
static constexpr size_t TableSets = 2048;
static constexpr size_t TableWays = 2;

struct WrittenSsboSlot {
    u32 cbuf_index{};
    u32 cbuf_offset{};
    u32 indirect_offset{~0U};
};

struct WrittenImageSlot {
    u32 cbuf_index{};
    u32 cbuf_offset{};
    u32 size_shift{};
};

struct Schema {
    u64 address_space{};
    u64 code_addr{};
    u64 map_serial{};
    u64 generation{};
    u8 image_count{};
    u8 count{};
    bool placeable{};
    std::array<WrittenSsboSlot, MaxWrittenSsbos> slots{};
    std::array<WrittenImageSlot, MaxWrittenImages> images{};
};

namespace Detail {

static constexpr size_t HeaderWords = 5;
static constexpr size_t SlotWords = 2;
static constexpr size_t SchemaWords =
    HeaderWords + MaxWrittenSsbos * SlotWords + MaxWrittenImages * SlotWords;

struct Slot {
    std::atomic<u32> seq{0};
    std::array<std::atomic<u64>, SchemaWords> words{};
};

struct Table {
    std::atomic<u64> generation{1};
    std::array<std::array<Slot, TableWays>, TableSets> sets;
};

[[nodiscard]] inline Table& GetTable() {
    static Table table;
    return table;
}

[[nodiscard]] inline size_t SetIndex(u64 address_space, u64 code_addr,
                                     u64 map_serial) noexcept {
    u64 h = (code_addr ^ (map_serial * 0x9E3779B97F4A7C15ULL) ^
             (address_space * 0xBF58476D1CE4E5B9ULL)) *
            0xD6E8FEB86659FD93ULL;
    h ^= h >> 32;
    return static_cast<size_t>(h & (TableSets - 1));
}

inline void Encode(const Schema& schema, std::array<u64, SchemaWords>& out) noexcept {
    out.fill(0);
    out[0] = schema.address_space;
    out[1] = schema.code_addr;
    out[2] = schema.map_serial;
    out[3] = schema.generation;
    out[4] = (static_cast<u64>(schema.placeable) ? 1 : 0) | (u64{schema.count} << 8) |
             (u64{schema.image_count} << 16);
    for (size_t i = 0; i < schema.count && i < MaxWrittenSsbos; ++i) {
        const WrittenSsboSlot& slot = schema.slots[i];
        out[HeaderWords + i * SlotWords] =
            u64{slot.cbuf_index} | (u64{slot.cbuf_offset} << 32);
        out[HeaderWords + i * SlotWords + 1] = u64{slot.indirect_offset};
    }
    const size_t image_base = HeaderWords + MaxWrittenSsbos * SlotWords;
    for (size_t i = 0; i < schema.image_count && i < MaxWrittenImages; ++i) {
        const WrittenImageSlot& slot = schema.images[i];
        out[image_base + i * SlotWords] =
            u64{slot.cbuf_index} | (u64{slot.cbuf_offset} << 32);
        out[image_base + i * SlotWords + 1] = u64{slot.size_shift};
    }
}

inline Schema Decode(const std::array<u64, SchemaWords>& in) noexcept {
    Schema schema{};
    schema.address_space = in[0];
    schema.code_addr = in[1];
    schema.map_serial = in[2];
    schema.generation = in[3];
    schema.placeable = (in[4] & 1) != 0;
    schema.count = static_cast<u8>((in[4] >> 8) & 0xff);
    schema.image_count = static_cast<u8>((in[4] >> 16) & 0xff);
    if (schema.count > MaxWrittenSsbos) {
        schema.count = MaxWrittenSsbos;
    }
    if (schema.image_count > MaxWrittenImages) {
        schema.image_count = MaxWrittenImages;
    }
    for (size_t i = 0; i < schema.count; ++i) {
        const u64 first = in[HeaderWords + i * SlotWords];
        schema.slots[i].cbuf_index = static_cast<u32>(first & 0xffffffffULL);
        schema.slots[i].cbuf_offset = static_cast<u32>(first >> 32);
        schema.slots[i].indirect_offset =
            static_cast<u32>(in[HeaderWords + i * SlotWords + 1]);
    }
    const size_t image_base = HeaderWords + MaxWrittenSsbos * SlotWords;
    for (size_t i = 0; i < schema.image_count; ++i) {
        const u64 first = in[image_base + i * SlotWords];
        schema.images[i].cbuf_index = static_cast<u32>(first & 0xffffffffULL);
        schema.images[i].cbuf_offset = static_cast<u32>(first >> 32);
        schema.images[i].size_shift =
            static_cast<u32>(in[image_base + i * SlotWords + 1]);
    }
    return schema;
}

}

[[nodiscard]] inline u64 Generation() noexcept {
    return Detail::GetTable().generation.load(std::memory_order_acquire);
}

inline void InvalidateAll() noexcept {
    Detail::GetTable().generation.fetch_add(1, std::memory_order_release);
}

inline void Publish(u64 address_space, u64 code_addr, u64 map_serial,
                    const Shader::Info& info, bool null_slots_empty,
                    bool mapping_sized) noexcept {
    Schema schema{};
    schema.address_space = address_space;
    schema.code_addr = code_addr;
    schema.map_serial = map_serial;
    schema.generation = Generation();
    bool ok = null_slots_empty && !mapping_sized && !info.stores_global_memory &&
              !info.stores_raw_global_memory && info.global_atomics == 0 &&
              !info.raw_global_table_ssbo && !info.is_task && !info.is_mesh;
    if (ok) {
        for (const auto& desc : info.storage_buffers_descriptors) {
            if (!desc.is_written && !desc.is_atomic_target) {
                continue;
            }
            if (desc.count != 1 || desc.cbuf_index >= 8 ||
                schema.count >= MaxWrittenSsbos || desc.cbuf_index == Shader::RAW_GLOBAL_TABLE_CBUF) {
                ok = false;
                break;
            }
            schema.slots[schema.count++] = WrittenSsboSlot{
                .cbuf_index = desc.cbuf_index,
                .cbuf_offset = desc.cbuf_offset,
                .indirect_offset = desc.indirect_offset,
            };
        }
    }
    if (ok) {
        const auto add_image = [&](const auto& desc) {
            if (!desc.is_written) {
                return;
            }
            if (desc.count != 1 || desc.cbuf_index >= 8 ||
                desc.handle_program != ~0U ||
                schema.image_count >= MaxWrittenImages) {
                ok = false;
                return;
            }
            schema.images[schema.image_count++] = WrittenImageSlot{
                .cbuf_index = desc.cbuf_index,
                .cbuf_offset = desc.cbuf_offset,
                .size_shift = desc.size_shift,
            };
        };
        for (const auto& desc : info.image_descriptors) {
            add_image(desc);
            if (!ok) {
                break;
            }
        }
        for (const auto& desc : info.image_buffer_descriptors) {
            if (!ok) {
                break;
            }
            add_image(desc);
        }
    }
    schema.placeable = ok;
    auto& set = Detail::GetTable().sets[Detail::SetIndex(address_space, code_addr, map_serial)];
    std::array<u64, Detail::SchemaWords> encoded{};
    Detail::Encode(schema, encoded);
    size_t target = 0;
    for (size_t w = 0; w < TableWays; ++w) {
        Detail::Slot& cur = set[w];
        const u32 seq = cur.seq.load(std::memory_order_acquire);
        if ((seq & 1U) == 0) {
            std::array<u64, Detail::SchemaWords> existing{};
            for (size_t i = 0; i < Detail::SchemaWords; ++i) {
                existing[i] = cur.words[i].load(std::memory_order_relaxed);
            }
            if (existing[0] == schema.address_space && existing[1] == schema.code_addr &&
                existing[2] == schema.map_serial && existing[3] == schema.generation &&
                existing[4] == encoded[4]) {
                bool same = true;
                for (size_t i = Detail::HeaderWords; i < Detail::SchemaWords && same; ++i) {
                    same = existing[i] == encoded[i];
                }
                if (same) {
                    std::atomic_thread_fence(std::memory_order_release);
                    return;
                }
            }
        }
        target = (w + 1) % TableWays;
    }
    Detail::Slot& slot = set[target];
    const u32 seq = slot.seq.fetch_add(1, std::memory_order_acq_rel);
    if ((seq & 1U) != 0) {
        slot.seq.fetch_add(1, std::memory_order_release);
        return;
    }
    for (size_t i = 0; i < Detail::SchemaWords; ++i) {
        slot.words[i].store(encoded[i], std::memory_order_relaxed);
    }
    slot.seq.fetch_add(1, std::memory_order_release);
}

[[nodiscard]] inline bool Lookup(u64 address_space, u64 code_addr, u64 map_serial,
                                 Schema& out) noexcept {
    const u64 generation = Generation();
    const auto& set = Detail::GetTable().sets[Detail::SetIndex(address_space, code_addr, map_serial)];
    for (size_t w = 0; w < TableWays; ++w) {
        const Detail::Slot& slot = set[w];
        for (int attempt = 0; attempt < 4; ++attempt) {
            const u32 seq0 = slot.seq.load(std::memory_order_acquire);
            if ((seq0 & 1U) != 0) {
                continue;
            }
            std::array<u64, Detail::SchemaWords> words{};
            for (size_t i = 0; i < Detail::SchemaWords; ++i) {
                words[i] = slot.words[i].load(std::memory_order_relaxed);
            }
            std::atomic_thread_fence(std::memory_order_acquire);
            if (slot.seq.load(std::memory_order_relaxed) != seq0) {
                continue;
            }
            if (words[0] == address_space && words[1] == code_addr &&
                words[2] == map_serial && words[3] == generation) {
                out = Detail::Decode(words);
                return true;
            }
            break;
        }
    }
    return false;
}

}
