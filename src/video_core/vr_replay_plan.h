// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

namespace VideoCommon::VR {

inline bool IsPrivateImageLayerRange(unsigned base, unsigned count, unsigned capacity) {
    return capacity >= 1 && capacity <= 2 && count >= 1 && base < capacity &&
           count <= capacity - base;
}

// A descriptor alias group must keep its relative offsets, including overlapping read/write
// views. Unknown aliases and oversized groups fail closed rather than falling back to guest writes.
struct ReplayBufferRange {
    std::uint64_t handle{}, begin{}, end{};
    bool written{};
};

class ReplayBufferPlan {
public:
    void Add(std::uint64_t handle, std::uint64_t offset, std::uint64_t size, bool written) {
        if (!handle) {
            return;
        }
        if (!size || size > std::numeric_limits<std::uint64_t>::max() - offset) {
            valid = false;
            return;
        }
        for (auto& range : ranges) {
            if (range.handle == handle) {
                range.begin = std::min(range.begin, offset);
                range.end = std::max(range.end, offset + size);
                range.written |= written;
                return;
            }
        }
        ranges.push_back({handle, offset, offset + size, written});
    }

    bool Fits(std::uint64_t budget) const {
        if (!valid) {
            return false;
        }
        for (const auto& range : ranges) {
            if (!range.written) {
                continue;
            }
            const auto size = range.end - range.begin;
            if ((range.begin & 3) != 0 || (size & 3) != 0 || size > budget / 2) {
                return false;
            }
            budget -= 2 * size;
        }
        return true;
    }

    const std::vector<ReplayBufferRange>& Ranges() const { return ranges; }
    void Reject() { valid = false; }

private:
    std::vector<ReplayBufferRange> ranges;
    bool valid{true};
};

} // namespace VideoCommon::VR
