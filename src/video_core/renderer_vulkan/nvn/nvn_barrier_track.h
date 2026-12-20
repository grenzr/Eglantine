// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later


#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <span>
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
            for (const BufferAccess& noted : ranges) {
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
        ranges.clear();
        saturated = false;
    }

    [[nodiscard]] size_t Size() const noexcept {
        return ranges.size();
    }
    [[nodiscard]] bool Saturated() const noexcept {
        return saturated;
    }

private:
    void Add(BufferAccess access) {
        if (saturated) {
            return;
        }
        for (BufferAccess& noted : ranges) {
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
    }

    std::vector<BufferAccess> ranges;
    bool saturated{false};
};

class PassReadTracker {
public:
    static constexpr u64 WHOLE = ~u64{0};

    void NoteRead(const void* resource, u64 begin, u64 end) {
        if (begin >= end) {
            return;
        }
        const u32 at = Find(resource);
        if (at < resources.size()) {
            resources[at].recent.Join(begin, end);
            return;
        }
        resources.push_back({resource, {begin, end}, {}});
        Insert(static_cast<u32>(resources.size() - 1));
    }

    void NoteUnknownRead() noexcept {
        unknown_recent = true;
    }

    void OnBarrier() noexcept {
        for (Reads& reads : resources) {
            if (!reads.recent.Empty()) {
                reads.ordered.Join(reads.recent.begin, reads.recent.end);
                reads.recent = {};
                any_ordered = true;
            }
        }
        unknown_ordered |= unknown_recent;
        any_ordered |= unknown_recent;
        unknown_recent = false;
    }

    [[nodiscard]] bool AnyOrdered() const noexcept {
        return any_ordered;
    }

    [[nodiscard]] bool WriteConflicts(const void* resource, u64 begin, u64 end) const noexcept {
        if (!any_ordered || begin >= end) {
            return false;
        }
        if (unknown_ordered) {
            return true;
        }
        const u32 at = Find(resource);
        if (at < resources.size()) {
            const Reads& reads = resources[at];
            return reads.ordered.begin < end && begin < reads.ordered.end;
        }
        return false;
    }

    void Clear() noexcept {
        resources.clear();
        if (++bucket_stamp == 0) {
            for (Bucket& bucket : buckets) {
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
    static constexpr size_t BUCKETS = 512;
    struct Bucket {
        u32 stamp{};
        u32 index{};
    };
    [[nodiscard]] u32 BucketSlot(const void* resource) const noexcept {
        const u64 hash = reinterpret_cast<std::uintptr_t>(resource) * 0x9e3779b97f4a7c15ULL;
        return static_cast<u32>(hash >> (64 - std::countr_zero(BUCKETS)));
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
            at = (at + 1) & (BUCKETS - 1);
        }
        return static_cast<u32>(resources.size());
    }
    void Insert(u32 index) noexcept {
        if (resources.size() * 2 > BUCKETS) {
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
            at = (at + 1) & (BUCKETS - 1);
        }
        buckets[at] = {bucket_stamp, index};
    }

    std::array<Bucket, BUCKETS> buckets{};
    u32 bucket_stamp{1};
    u8 indexed{};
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

    std::vector<Reads> resources;
    bool unknown_recent{false};
    bool unknown_ordered{false};
    bool any_ordered{false};
};

}
