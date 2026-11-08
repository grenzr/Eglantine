// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "common/logging.h"
#include "core/core.h"
#include "core/memory.h"
#include "core/vr/memory_scanner.h"

namespace Core::VR {

namespace {

inline f32 LoadFloat(const u8* page, u64 page_base, u64 address) {
    f32 value{};
    std::memcpy(&value, page + (address - page_base), sizeof(f32));
    return value;
}

inline bool InRange(f32 value, const ScanConfig& config) {
    if (!std::isfinite(value)) {
        return false;
    }
    if (config.nonzero && value == 0.0f) {
        return false;
    }
    return value >= config.min && value <= config.max;
}

} // namespace

MemoryScanner::MemoryScanner(Core::System& system_) : system{system_} {}

bool MemoryScanner::Begin(const u64 start, const u64 end, const ScanConfig& config,
                          std::string* error) {
    candidates.clear();
    window_start = start;
    window_end = end;

    if (end <= start) {
        if (error) {
            *error = "end must be greater than start";
        }
        return false;
    }
    if (end - start > MaxWindow) {
        if (error) {
            *error = "window larger than 1 GiB; narrow the range";
        }
        return false;
    }

    auto& memory = system.ApplicationMemory();
    candidates.reserve(1 << 20);

    const u64 aligned_start = (start + sizeof(f32) - 1) & ~u64{sizeof(f32) - 1};
    for (u64 cursor = aligned_start; cursor + sizeof(f32) <= end;) {
        const u64 page_base = cursor & ~(PageSize - 1);
        const u8* page = memory.GetPointerSilent(Common::ProcessAddress(page_base));
        if (!page) {
            cursor = page_base + PageSize;
            continue;
        }

        const u64 page_end = std::min(end, page_base + PageSize);
        for (u64 at = std::max(cursor, page_base); at + sizeof(f32) <= page_end; at += sizeof(f32)) {
            const f32 value = LoadFloat(page, page_base, at);
            if (!InRange(value, config)) {
                continue;
            }
            if (config.triplet) {
                if (at + 3 * sizeof(f32) > page_end) {
                    continue;
                }
                const f32 b = LoadFloat(page, page_base, at + sizeof(f32));
                const f32 c = LoadFloat(page, page_base, at + 2 * sizeof(f32));
                if (!InRange(b, config) || !InRange(c, config)) {
                    continue;
                }
            }
            candidates.push_back(Candidate{at, value});
            if (candidates.size() >= MaxCandidates) {
                candidates.clear();
                if (error) {
                    *error = "too many candidates; narrow the range or tighten min/max";
                }
                return false;
            }
        }
        cursor = page_end;
    }

    LOG_INFO(Core, "VR: scan {:016x}-{:016x} kept {} candidates", start, end, candidates.size());
    return true;
}

std::vector<Region> MemoryScanner::MapRegions(const u64 start, const u64 end,
                                              const u64 granularity) const {
    std::vector<Region> regions;
    if (end <= start || granularity == 0) {
        return regions;
    }

    auto& memory = system.ApplicationMemory();
    bool open = false;
    for (u64 cursor = start; cursor < end; cursor += granularity) {
        const bool mapped = memory.GetPointerSilent(Common::ProcessAddress(cursor)) != nullptr;
        if (mapped && !open) {
            regions.push_back(Region{cursor, cursor + granularity});
            open = true;
        } else if (mapped) {
            regions.back().end = cursor + granularity;
        } else {
            open = false;
        }
    }
    return regions;
}

std::size_t MemoryScanner::Filter(const ScanFilter filter, const f32 min_arg, const f32 max_arg) {    if (candidates.empty()) {
        return 0;
    }

    auto& memory = system.ApplicationMemory();

    // Group by page so each page is fetched once per filter pass.
    std::unordered_map<u64, std::vector<std::size_t>> by_page;
    by_page.reserve(candidates.size() / 8 + 16);
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        by_page[candidates[i].address & ~(PageSize - 1)].push_back(i);
    }

    std::vector<Candidate> kept;
    kept.reserve(candidates.size());

    for (auto& [page_base, indices] : by_page) {
        const u8* page = memory.GetPointerSilent(Common::ProcessAddress(page_base));
        if (!page) {
            continue; // region went away
        }
        for (const std::size_t index : indices) {
            const Candidate& candidate = candidates[index];
            const f32 current = LoadFloat(page, page_base, candidate.address);
            const f32 previous = candidate.value;

            bool keep = false;
            switch (filter) {
            case ScanFilter::Changed:
                keep = std::memcmp(&current, &previous, sizeof(f32)) != 0;
                break;
            case ScanFilter::Unchanged:
                keep = std::memcmp(&current, &previous, sizeof(f32)) == 0;
                break;
            case ScanFilter::Increased:
                keep = current > previous;
                break;
            case ScanFilter::Decreased:
                keep = current < previous;
                break;
            case ScanFilter::Range:
                keep = std::isfinite(current) && current >= min_arg && current <= max_arg;
                break;
            }

            if (keep) {
                kept.push_back(Candidate{candidate.address, current});
            }
        }
    }

    candidates = std::move(kept);
    LOG_INFO(Core, "VR: filter kept {} candidates", candidates.size());
    return candidates.size();
}

} // namespace Core::VR
