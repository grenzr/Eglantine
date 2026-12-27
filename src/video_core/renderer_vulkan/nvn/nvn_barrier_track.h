// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later


#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "common/common_types.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan::Nvn {

inline constexpr u32 BARRIER_MERGE_BUFFERS = 1;
inline constexpr u32 BARRIER_MERGE_INLINE = 2;
inline constexpr u32 BARRIER_MERGE_ADJACENT = 4;

[[nodiscard]] constexpr u32 BarrierMergeMask(u64 mode) {
    switch (mode) {
    case 0:
        return 0;
    case 2:
        return BARRIER_MERGE_BUFFERS;
    case 3:
        return BARRIER_MERGE_INLINE;
    case 4:
        return BARRIER_MERGE_ADJACENT;
    default:
        return BARRIER_MERGE_BUFFERS | BARRIER_MERGE_INLINE | BARRIER_MERGE_ADJACENT;
    }
}

struct BufferAccess {
    VkBuffer buffer{};
    u64 begin{};
    u64 end{};
    bool write{};
};

class BarrierTracker {
public:
    static constexpr size_t MAX_RANGES = 256;

    [[nodiscard]] bool Empty() const noexcept {
        return ranges.empty() && !saturated;
    }

    [[nodiscard]] bool Conflicts(std::span<const BufferAccess> accesses) const noexcept {
        if (saturated) {
            return !accesses.empty();
        }
        for (const BufferAccess& access : accesses) {
            if (access.buffer == VK_NULL_HANDLE || access.end < access.begin) {
                return true;
            }
            if (access.end == access.begin) {
                continue;
            }
            for (auto i = buckets[Bucket(access.buffer)].first; i != 0; i = next[i - 1]) {
                const BufferAccess& noted = ranges[i - 1];
                if (noted.buffer == access.buffer && noted.begin < access.end &&
                    access.begin < noted.end && (noted.write || access.write)) {
                    return true;
                }
            }
        }
        return false;
    }

    void Note(std::span<const BufferAccess> accesses) {
        for (const BufferAccess& access : accesses) {
            if (access.buffer == VK_NULL_HANDLE || access.end < access.begin) {
                saturated = true;
                continue;
            }
            if (access.end == access.begin) {
                continue;
            }
            Add(access);
        }
    }

    void Clear() noexcept {
        if (!ranges.empty()) {
            buckets.fill({});
            ranges.clear();
        }
        saturated = false;
    }

    [[nodiscard]] size_t Size() const noexcept {
        return ranges.size();
    }
    [[nodiscard]] bool Saturated() const noexcept {
        return saturated;
    }

private:
    using Index = std::uint16_t;
    struct Chain {
        Index first{};
        Index last{};
    };
    static constexpr size_t BUCKETS = 64;
    static size_t Bucket(VkBuffer buffer) noexcept {
        const u64 key = std::bit_cast<u64>(buffer);
        return ((key >> 4) ^ (key >> 10) ^ (key >> 16)) % BUCKETS;
    }

    void Add(BufferAccess access) {
        if (saturated) {
            return;
        }
        auto& chain = buckets[Bucket(access.buffer)];
        for (auto i = chain.first; i != 0; i = next[i - 1]) {
            BufferAccess& noted = ranges[i - 1];
            if (noted.buffer == access.buffer && noted.write == access.write &&
                noted.begin <= access.end && access.begin <= noted.end) {
                noted.begin = (std::min)(noted.begin, access.begin);
                noted.end = (std::max)(noted.end, access.end);
                return;
            }
        }
        if (ranges.size() >= MAX_RANGES) {
            saturated = true;
            return;
        }
        ranges.push_back(access);
        const auto index = static_cast<Index>(ranges.size());
        if (chain.first == 0) {
            chain.first = index;
        } else {
            next[chain.last - 1] = index;
        }
        chain.last = index;
        next[index - 1] = 0;
    }

    std::array<Chain, BUCKETS> buckets{};
    std::array<Index, MAX_RANGES> next{};
    std::vector<BufferAccess> ranges;
    bool saturated{false};
};

class PassReadTracker {
public:
    static constexpr u64 WHOLE = ~u64{0};
    static constexpr size_t MAX_DEFERRED = 16384;

    explicit PassReadTracker(bool defer_ = true) : defer{defer_} {}

    void NoteRead(const void* resource, u64 begin, u64 end) {
        if (begin >= end) {
            return;
        }
        reads_since_barrier = true;
        if (!defer) {
            Join(resource, begin, end);
            return;
        }
        const size_t bucket = Bucket(resource);
        const u64 bit = u64{1} << bucket;
        Deferred& slot = slots[bucket];
        if ((occupied & bit) != 0) {
            if (slot.resource == resource) {
                slot.begin = (std::min)(slot.begin, begin);
                slot.end = (std::max)(slot.end, end);
                return;
            }
            if (deferred.size() >= MAX_DEFERRED) {
                SettleLog();
            }
            deferred.push_back(slot);
        }
        occupied |= bit;
        slot = {resource, begin, end};
    }

    [[nodiscard]] bool CoversAllReads() const noexcept {
        return unknown_recent || unknown_ordered;
    }

    void NoteUnknownRead() noexcept {
        unknown_recent = true;
    }

    void OnBarrier() {
        if (CoversAllReads()) {
            unknown_ordered = true;
            unknown_recent = false;
            any_ordered = true;
            return;
        }
        if (!std::exchange(reads_since_barrier, false)) {
            return;
        }
        any_ordered = true;
        if (defer) {
            if (deferred.size() >= MAX_DEFERRED) {
                SettleLog();
            }
            LogSlots();
            deferred.push_back({});
        } else {
            OrderRecent();
        }
    }

    [[nodiscard]] bool AnyOrdered() const noexcept {
        return any_ordered;
    }

    [[nodiscard]] bool WriteConflicts(const void* resource, u64 begin, u64 end) {
        if (!any_ordered || begin >= end) {
            return false;
        }
        if (unknown_ordered) {
            return true;
        }
        Settle();
        const u32 at = Find(resource);
        if (at < resources.size()) {
            const Reads& reads = resources[at];
            return reads.ordered.begin < end && begin < reads.ordered.end;
        }
        return false;
    }

    void Clear() noexcept {
        deferred.clear();
        occupied = 0;
        reads_since_barrier = false;
        resources.clear();
        if (++bucket_stamp == 0) {
            for (BucketEntry& bucket : buckets) {
                bucket.stamp = 0;
            }
            bucket_stamp = 1;
        }
        indexed = 0;
        unknown_recent = false;
        unknown_ordered = false;
        any_ordered = false;
    }

private:
    static constexpr size_t BUCKETS = 64;
    static size_t Bucket(const void* resource) noexcept {
        const auto key = reinterpret_cast<std::uintptr_t>(resource);
        return ((key >> 4) ^ (key >> 12)) % BUCKETS;
    }
    static_assert(BUCKETS == 64);

    struct Deferred {
        const void* resource{};
        u64 begin{};
        u64 end{};
    };

    void LogSlots() {
        for (; occupied != 0; occupied &= occupied - 1) {
            deferred.push_back(slots[std::countr_zero(occupied)]);
        }
    }

    void Settle() {
        LogSlots();
        SettleLog();
    }

    void SettleLog() {
        for (const Deferred& read : deferred) {
            if (read.begin < read.end) {
                Join(read.resource, read.begin, read.end);
            } else {
                OrderRecent();
            }
        }
        deferred.clear();
    }

    void Join(const void* resource, u64 begin, u64 end) {
        const u32 at = Find(resource);
        if (at < resources.size()) {
            resources[at].recent.Join(begin, end);
            return;
        }
        resources.push_back({resource, {begin, end}, {}});
        Insert(static_cast<u32>(resources.size() - 1));
    }

    void OrderRecent() noexcept {
        for (Reads& reads : resources) {
            if (!reads.recent.Empty()) {
                reads.ordered.Join(reads.recent.begin, reads.recent.end);
                reads.recent = {};
            }
        }
    }

    struct Span {
        u64 begin{};
        u64 end{};

        [[nodiscard]] bool Empty() const noexcept {
            return begin >= end;
        }
        void Join(u64 other_begin, u64 other_end) noexcept {
            if (Empty()) {
                begin = other_begin;
                end = other_end;
                return;
            }
            begin = (std::min)(begin, other_begin);
            end = (std::max)(end, other_end);
        }
    };
    struct Reads {
        const void* resource{};
        Span recent;
        Span ordered;
    };

    static constexpr size_t TABLE_SIZE = 512;
    struct BucketEntry {
        u32 stamp{};
        u32 index{};
    };
    [[nodiscard]] u32 BucketSlot(const void* resource) const noexcept {
        const u64 hash = reinterpret_cast<std::uintptr_t>(resource) * 0x9e3779b97f4a7c15ULL;
        return static_cast<u32>(hash >> (64 - std::countr_zero(TABLE_SIZE)));
    }
    [[nodiscard]] u32 Find(const void* resource) const noexcept {
        if (!indexed) {
            for (u32 i = 0; i < static_cast<u32>(resources.size()); ++i) {
                if (resources[i].resource == resource) {
                    return i;
                }
            }
            return static_cast<u32>(resources.size());
        }
        u32 at = BucketSlot(resource);
        while (buckets[at].stamp == bucket_stamp) {
            const u32 index = buckets[at].index;
            if (resources[index].resource == resource) {
                return index;
            }
            at = (at + 1) & (TABLE_SIZE - 1);
        }
        return static_cast<u32>(resources.size());
    }
    void Insert(u32 index) noexcept {
        if (resources.size() * 2 > TABLE_SIZE) {
            indexed = 0;
            return;
        }
        if (!indexed) {
            for (u32 i = 0; i < index; ++i) {
                InsertRaw(i);
            }
            indexed = 1;
        }
        InsertRaw(index);
    }
    void InsertRaw(u32 index) noexcept {
        u32 at = BucketSlot(resources[index].resource);
        while (buckets[at].stamp == bucket_stamp) {
            at = (at + 1) & (TABLE_SIZE - 1);
        }
        buckets[at] = {bucket_stamp, index};
    }

    std::array<BucketEntry, TABLE_SIZE> buckets{};
    u32 bucket_stamp{1};
    u8 indexed{};
    std::vector<Reads> resources;
    std::vector<Deferred> deferred;
    std::array<Deferred, BUCKETS> slots{};
    u64 occupied{};
    bool defer{true};
    bool reads_since_barrier{false};
    bool unknown_recent{false};
    bool unknown_ordered{false};
    bool any_ordered{false};
};

}
