// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <vector>

#include "common/common_types.h"

namespace Core {
class System;
}

namespace Core::VR {

enum class ScanFilter {
    Changed,
    Unchanged,
    Increased,
    Decreased,
    Range,
};

struct ScanConfig {
    f32 min{-10000.0f};
    f32 max{10000.0f};
    /// Discard exact zeros; a kart camera axis is rarely identically 0.
    bool nonzero{true};
    /// Require three consecutive in-range floats. Triples the odds of finding a position
    /// vector and drops most scalar noise in one pass.
    bool triplet{true};
};

struct Candidate {
    u64 address{};
    f32 value{};
};

struct Region {
    u64 start{};
    u64 end{};
};

/// Cheat-engine style float scanner over the guest application address space.
/// First pass snapshots a window; each Filter() keeps or drops addresses by comparing the
/// current value against the previous one. Addresses survive across filters, so a sequence
/// of "changed" scans converges on the camera.
class MemoryScanner {
public:
    static constexpr u64 PageSize = 0x1000;
    static constexpr u64 MaxWindow = 0x40000000ULL;      // 1 GiB of guest space per scan
    static constexpr std::size_t MaxCandidates = 20'000'000;

    explicit MemoryScanner(Core::System& system);

    bool Begin(u64 start, u64 end, const ScanConfig& config, std::string* error);
    std::size_t Filter(ScanFilter filter, f32 min_arg = 0.0f, f32 max_arg = 0.0f);

    /// Coarse map of mapped guest pages, so a scan window can be chosen instead of guessed.
    std::vector<Region> MapRegions(u64 start, u64 end, u64 granularity) const;

    const std::vector<Candidate>& Candidates() const {
        return candidates;
    }
    std::size_t Count() const {
        return candidates.size();
    }
    u64 Start() const {
        return window_start;
    }
    u64 End() const {
        return window_end;
    }
    bool Active() const {
        return !candidates.empty();
    }

private:
    Core::System& system;
    u64 window_start{};
    u64 window_end{};
    std::vector<Candidate> candidates;
};

} // namespace Core::VR
