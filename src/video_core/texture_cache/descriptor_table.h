// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "common/alignment.h"
#include "common/common_types.h"
#include "common/div_ceil.h"
#include "common/assert.h"
#include "core/memory.h"
#include "video_core/memory_manager.h"
#include "video_core/rasterizer_interface.h"

namespace VideoCommon {

template <typename T, typename Id = u32>
class DescriptorTable {
public:
    struct Snapshot {
        std::vector<std::pair<u32, u32>> runs;
        std::vector<T> entries;
        bool valid{};
    };

    void CaptureSnapshot(std::span<u32> indices, Snapshot& snapshot) const {
        if (indices.size() > 1 && !std::ranges::is_sorted(indices)) {
            std::ranges::sort(indices);
        }
        const auto duplicates = std::ranges::unique(indices);
        snapshot.runs.clear();
        snapshot.entries.clear();
        snapshot.valid = !invalidated;
        for (const u32 index : std::span{indices.begin(), duplicates.begin()}) {
            if (!ContainsIndex(index)) {
                continue;
            }
            if (!HasRead(index)) {
                snapshot.valid = false;
                return;
            }
            if (!snapshot.runs.empty() &&
                snapshot.runs.back().first + snapshot.runs.back().second == index) {
                ++snapshot.runs.back().second;
            } else {
                snapshot.runs.emplace_back(index, 1);
            }
            snapshot.entries.push_back(descriptors[index]);
        }
    }

    template <class MemoryManager>
    [[nodiscard]] const u8* GetPagePointer(const MemoryManager& gpu_memory,
                                           GPUVAddr gpu_addr) const noexcept {
        if constexpr (requires { gpu_memory.HostPointerSerial(); }) {
            const u64 host_serial = gpu_memory.HostPointerSerial();
            const void* const memory_id = static_cast<const void*>(&gpu_memory);
            if (host_serial != cached_host_serial || memory_id != cached_memory) [[unlikely]] {
                ResetHostPageCache(memory_id, host_serial);
            }
            return GetPagePointerPrepared(gpu_memory, gpu_addr);
        } else {
            return gpu_memory.GetPointer(gpu_addr);
        }
    }

    template <class MemoryManager>
    void PrepareRead(const MemoryManager& gpu_memory) noexcept {
        if (invalidated) {
            ClearReadDescriptors();
            invalidated = false;
        }
        if constexpr (requires { gpu_memory.HostPointerSerial(); }) {
            const u64 host_serial = gpu_memory.HostPointerSerial();
            const void* const memory_id = static_cast<const void*>(&gpu_memory);
            if (host_serial != cached_host_serial || memory_id != cached_memory) [[unlikely]] {
                ResetHostPageCache(memory_id, host_serial);
            }
        }
    }

    template <class MemoryManager>
    [[nodiscard]] bool MatchesSnapshot(const MemoryManager& gpu_memory,
                                       const Snapshot& snapshot) const noexcept {
        if (!snapshot.valid) {
            return false;
        }
        const auto* expected = reinterpret_cast<const u8*>(snapshot.entries.data());
        for (const auto& [first, count] : snapshot.runs) {
            GPUVAddr addr = current_gpu_addr + size_t{first} * sizeof(T);
            for (size_t left = size_t{count} * sizeof(T); left != 0;) {
                const size_t bytes =
                    (std::min<size_t>)(left, Core::Memory::YUZU_PAGESIZE -
                                                 (addr & Core::Memory::YUZU_PAGEMASK));
                const u8* host = GetPagePointer(gpu_memory, addr);
                if (!host || std::memcmp(host, expected, bytes) != 0) {
                    return false;
                }
                addr += bytes;
                expected += bytes;
                left -= bytes;
            }
        }
        return true;
    }

    [[nodiscard]] bool Synchronize(GPUVAddr gpu_addr, u32 limit) noexcept {
        bool ret = !(current_gpu_addr == gpu_addr && current_limit == limit);
        if (ret) {
            Refresh(gpu_addr, limit);
        }
        return ret;
    }

    void Invalidate() noexcept {
        invalidated = true;
        ++binding_generation;
        ++changes;
    }

    [[nodiscard]] bool ContainsIndex(u32 index) const noexcept {
        return index <= current_limit && index < bound_ids.size();
    }

    void Retry(u32 index) noexcept {
        read_descriptors[index / 64] &= ~(1ULL << (index % 64));
    }

    template <class MemoryManager>
    [[nodiscard]] std::pair<T, bool> Read(const MemoryManager& gpu_memory, u32 index) noexcept {
        PrepareRead(gpu_memory);
        return ReadPrepared(gpu_memory, index);
    }

    template <class MemoryManager>
    [[nodiscard]] std::pair<const T&, bool> ReadReference(const MemoryManager& gpu_memory,
                                                        u32 index, bool graphics) noexcept {
        PrepareRead(gpu_memory);
        return ReadReferencePrepared(gpu_memory, index, graphics);
    }

    template <class MemoryManager>
    [[nodiscard]] std::pair<const T&, bool> ReadReferencePrepared(const MemoryManager& gpu_memory,
                                                                  u32 index,
                                                                  bool graphics) noexcept {
        static_assert(sizeof(T) == sizeof(std::declval<T>().raw));
        static constexpr bool enabled = true;
        if (!enabled || !graphics) {
            const auto result = ReadPrepared(gpu_memory, index);
            return {descriptors[index], result.second};
        }
        DEBUG_ASSERT(index <= current_limit);
        const GPUVAddr gpu_addr = current_gpu_addr + index * sizeof(T);
        const u64 page_offset = gpu_addr & Core::Memory::YUZU_PAGEMASK;
        const u8* source = nullptr;
        if (page_offset + sizeof(T) <= Core::Memory::YUZU_PAGESIZE) [[likely]] {
            source = GetPagePointerPrepared(gpu_memory, gpu_addr);
        }
        T fallback;
        if (source == nullptr) {
            gpu_memory.ReadBlockUnsafe(gpu_addr, &fallback, sizeof(T));
            source = reinterpret_cast<const u8*>(&fallback);
        }
        const u64 bit = u64{1} << (index % 64);
        u64& seen = read_descriptors[index / 64];
        static constexpr bool word_reads = true;
        if (word_reads) {
            static_assert(sizeof(T) == 4 * sizeof(u64));
            std::array<u64, 4> words;
            std::memcpy(&words[0], source, sizeof(u64));
            std::memcpy(&words[1], source + sizeof(u64), sizeof(u64));
            std::memcpy(&words[2], source + 2 * sizeof(u64), sizeof(u64));
            std::memcpy(&words[3], source + 3 * sizeof(u64), sizeof(u64));
            T& cached = descriptors[index];
            const bool changed = (seen & bit) == 0 || words[0] != cached.raw[0] ||
                                 words[1] != cached.raw[1] || words[2] != cached.raw[2] ||
                                 words[3] != cached.raw[3];
            if (changed) {
                cached.raw[0] = words[0];
                cached.raw[1] = words[1];
                cached.raw[2] = words[2];
                cached.raw[3] = words[3];
                seen |= bit;
            }
            return {cached, changed};
        }
        const bool changed = (seen & bit) == 0 ||
                             std::memcmp(source, &descriptors[index], sizeof(T)) != 0;
        if (changed) {
            std::memcpy(&descriptors[index], source, sizeof(T));
            seen |= bit;
        }
        return {descriptors[index], changed};
    }

    void Refresh(GPUVAddr gpu_addr, u32 limit) noexcept {
        ++binding_generation;
        ++table_generation;
        ++changes;
        current_gpu_addr = gpu_addr;
        current_limit = limit;
        const size_t num_descriptors = ((limit + 0x80000) & (~0x7ffff)) + 1;
        read_descriptors.resize(Common::DivCeil(num_descriptors, 64U));
        ClearReadDescriptors();
        invalidated = false;
        descriptors.resize(num_descriptors);
        bound_ids.resize(num_descriptors, Id{0});
        base_page = gpu_addr >> Core::Memory::YUZU_PAGEBITS;
        const u64 byte_span = static_cast<u64>(limit) * sizeof(T) + sizeof(T) - 1;
        if (gpu_addr <= ~u64{0} - byte_span) {
            const u64 last_page = (gpu_addr + byte_span) >> Core::Memory::YUZU_PAGEBITS;
            const u64 num_pages = last_page - base_page + 1;
            if (num_pages <= 65536) {
                host_pages.assign(static_cast<size_t>(num_pages), UnresolvedPage());
            } else {
                host_pages.clear();
            }
        } else {
            host_pages.clear();
        }
        cached_memory = nullptr;
        cached_host_serial = 0;
    }

    std::vector<u64> read_descriptors;
    std::vector<T> descriptors;
    std::vector<Id> bound_ids;
    GPUVAddr current_gpu_addr{};
    u32 current_limit{};
    u64 binding_generation{};
    u64 table_generation{};
    u64 changes{};
    bool invalidated{};

private:
    [[nodiscard]] bool HasRead(u32 index) const noexcept {
        return (read_descriptors[index / 64] & (1ULL << (index % 64))) != 0;
    }

    template <class MemoryManager>
    [[nodiscard]] const u8* GetPagePointerPrepared(const MemoryManager& gpu_memory,
                                                   GPUVAddr gpu_addr) const noexcept {
        if constexpr (requires { gpu_memory.HostPointerSerial(); }) {
            const size_t page_offset =
                static_cast<size_t>(gpu_addr & Core::Memory::YUZU_PAGEMASK);
            const size_t page_idx =
                static_cast<size_t>((gpu_addr >> Core::Memory::YUZU_PAGEBITS) - base_page);
            if (page_idx < host_pages.size()) [[likely]] {
                const u8* page = host_pages[page_idx];
                if (page == UnresolvedPage()) [[unlikely]] {
                    page = gpu_memory.GetPointer(gpu_addr & ~GPUVAddr{Core::Memory::YUZU_PAGEMASK});
                    host_pages[page_idx] = page;
                }
                return page != nullptr ? page + page_offset : nullptr;
            }
            return gpu_memory.GetPointer(gpu_addr);
        } else {
            return gpu_memory.GetPointer(gpu_addr);
        }
    }

    template <class MemoryManager>
    [[nodiscard]] std::pair<T, bool> ReadPrepared(const MemoryManager& gpu_memory,
                                                  u32 index) noexcept {
        DEBUG_ASSERT(index <= current_limit);
        const GPUVAddr gpu_addr = current_gpu_addr + index * sizeof(T);
        const u64 page_offset = gpu_addr & Core::Memory::YUZU_PAGEMASK;
        std::pair<T, bool> result;
        if (page_offset + sizeof(T) <= Core::Memory::YUZU_PAGESIZE) [[likely]] {
            if (const u8* const host_ptr = GetPagePointerPrepared(gpu_memory, gpu_addr)) {
                std::memcpy(std::addressof(result.first), host_ptr, sizeof(T));
            } else {
                gpu_memory.ReadBlockUnsafe(gpu_addr, std::addressof(result.first), sizeof(T));
            }
        } else {
            gpu_memory.ReadBlockUnsafe(gpu_addr, std::addressof(result.first), sizeof(T));
        }
        if (HasRead(index)) {
            result.second = result.first != descriptors[index];
        } else {
            read_descriptors[index / 64] |= 1ULL << (index % 64);
            result.second = true;
        }
        if (result.second) {
            descriptors[index] = result.first;
        }
        return result;
    }

    static const u8* UnresolvedPage() noexcept {
        return reinterpret_cast<const u8*>(uintptr_t{1});
    }

    void ResetHostPageCache(const void* memory_id, u64 serial) const noexcept {
        std::fill(host_pages.begin(), host_pages.end(), UnresolvedPage());
        cached_memory = memory_id;
        cached_host_serial = serial;
    }

    void ClearReadDescriptors() noexcept {
        const size_t words = (std::min)(read_descriptors.size(), size_t{current_limit} / 64 + 1);
        std::fill_n(read_descriptors.begin(), words, u64{0});
        const size_t ids = (std::min)(bound_ids.size(), size_t{current_limit} + 1);
        std::fill_n(bound_ids.begin(), ids, Id{0});
    }

    mutable std::vector<const u8*> host_pages;
    u64 base_page{};
    mutable const void* cached_memory{};
    mutable u64 cached_host_serial{};
};

}
