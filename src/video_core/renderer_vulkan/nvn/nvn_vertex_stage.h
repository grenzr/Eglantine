// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later


#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <bit>
#include <span>
#include <vector>

#include "common/common_types.h"
#include "video_core/nvn/record.h"
#include "video_core/renderer_vulkan/nvn/nvn_pass_segments.h"

namespace Vulkan::Nvn {

struct MirrorPageHeat {
    static constexpr u16 REUSE_PRESENTS = 8;
    static constexpr u16 REST_PRESENTS = 240;
    static constexpr u8 HOT_UPLOADS = 3;

    u16 present{};
    u8 uploads{};
    bool known{};

    void NoteUpload(u64 now) noexcept {
        const u16 current = static_cast<u16>(now);
        const u16 age = static_cast<u16>(current - present);
        if (known && age == 0) {
            return;
        }
        uploads = known && age <= REUSE_PRESENTS
                      ? static_cast<u8>((std::min)(uploads + 1, int{HOT_UPLOADS}))
                      : u8{0};
        present = current;
        known = true;
    }

    [[nodiscard]] bool Rests(u64 now) const noexcept {
        return known && uploads >= HOT_UPLOADS &&
               static_cast<u16>(static_cast<u16>(now) - present) < REST_PRESENTS;
    }
};

struct VertexStageLimits {
    u32 min_draws;
    u64 max_range_bytes;
    u64 max_total_bytes;
    u64 max_gap_bytes;
    u64 max_span_bytes;
};

inline constexpr VertexStageLimits VERTEX_STAGE_LIMITS{
    .min_draws = 32,
    .max_range_bytes = MAX_VERTEX_RANGE_BYTES,
    .max_total_bytes = u64{64} << 20,
    .max_gap_bytes = u64{4} << 10,
    .max_span_bytes = u64{2} << 20,
};

inline constexpr u64 VTX_MIRROR_COPY_BYTES = u64{4} << 20;

class StagedVertexPages {
public:
    void Clear() {
        pages.reset();
    }

    void Note(u64 address, u64 size) {
        if (!size) {
            return;
        }
        const u64 first = address >> SHIFT;
        const u64 last = (address + size - 1) >> SHIFT;
        if (last - first >= COUNT) {
            pages.set();
            return;
        }
        for (u64 page = first; page <= last; ++page) {
            pages[Slot(page)] = true;
        }
    }

    [[nodiscard]] bool MayOverlap(u64 address, u64 size) const {
        if (!size) {
            return false;
        }
        const u64 first = address >> SHIFT;
        const u64 last = (address + size - 1) >> SHIFT;
        if (last - first >= 32) {
            return true;
        }
        for (u64 page = first; page <= last; ++page) {
            if (pages[Slot(page)]) {
                return true;
            }
        }
        return false;
    }

private:
    static constexpr u32 SHIFT = 18;
    static constexpr size_t COUNT = 2048;
    static constexpr size_t Slot(u64 page) {
        return (page ^ (page >> 11)) % COUNT;
    }
    std::bitset<COUNT> pages;
};

class ServedVertexRanges {
public:
    void NextScan() {
        if (++scan == 0) {
            slots.fill({});
            scan = 1;
        }
    }

    void Note(const VideoCommon::Nvn::BufferRange& range) {
        slots[Slot(range.address)] = {range.address, range.size, scan};
    }

    [[nodiscard]] bool Contains(const VideoCommon::Nvn::BufferRange& range) const {
        const Entry& entry = slots[Slot(range.address)];
        return entry.scan == scan && entry.address == range.address && entry.size >= range.size;
    }

private:
    struct Entry {
        u64 address{};
        u64 size{};
        u32 scan{};
    };
    static constexpr u32 BITS = 10;
    static constexpr size_t Slot(u64 address) {
        return ((address >> 4) * 0x9E3779B97F4A7C15ull) >> (64 - BITS);
    }
    std::array<Entry, size_t{1} << BITS> slots{};
    u32 scan{1};
};

struct VertexStageScan {
    struct IndexEntry {
        u64 address{};
        size_t index{};
        u32 stamp{};
        u32 pad{};
    };
    std::vector<VideoCommon::Nvn::BufferRange> ranges;
    u32 draws{};
    u64 bytes{};
    bool capped{};
    const u64* end{};
    std::vector<VertexRun> open_runs;
    std::vector<IndexEntry> index;
    u32 index_stamp{};
    u32 index_shift{56};

    void Clear() {
        ranges.clear();
        if (index.empty()) {
            index.resize(256);
            index_shift = static_cast<u32>(64 - std::countr_zero(index.size()));
        }
        if (++index_stamp == 0) {
            for (IndexEntry& entry : index) {
                entry.stamp = 0;
            }
            index_stamp = 1;
        }
        draws = 0;
        bytes = 0;
        capped = false;
        end = nullptr;
    }
};

template <typename Keeps>
struct SpanWindow {
    Keeps keeps;
    bool crossed{};

    [[nodiscard]] bool operator()(VideoCommon::Nvn::Op op) {
        namespace VC = VideoCommon::Nvn;
        if (op == VC::Op::SetRenderTargets) {
            crossed = true;
            return true;
        }
        if (crossed && (op == VC::Op::Barrier || op == VC::Op::SetRenderCondition ||
                        op == VC::Op::CallList)) {
            return false;
        }
        return keeps(op);
    }
};
template <typename Keeps>
SpanWindow(Keeps) -> SpanWindow<Keeps>;

struct ScanEveryRange {
    [[nodiscard]] constexpr bool operator()(const VideoCommon::Nvn::BufferRange&) const noexcept {
        return false;
    }
};

struct ScanEveryRun {
    [[nodiscard]] constexpr bool operator()(const VertexRun&) const noexcept {
        return false;
    }
};

template <typename KeepsPass, typename Served = ScanEveryRange, typename ServedRun = ScanEveryRun>
void ScanPassVertexRanges(std::span<const u64> records,
                          std::span<const VideoCommon::Nvn::BufferRange> bound,
                          const VertexStageLimits& limits, const IndexStageFilter& indices,
                          KeepsPass&& keeps_pass, VertexStageScan& out, Served&& served = {},
                          PassSegmentCursor segments = {}, ServedRun&& served_run = {}) {
    namespace VC = VideoCommon::Nvn;
    out.Clear();
    const auto probe = [&](u64 address) {
        const u64 hash = address * 0x9e3779b97f4a7c15ULL;
        return static_cast<size_t>(hash >> out.index_shift) & (out.index.size() - 1);
    };
    const auto grow = [&]() {
        std::vector<VertexStageScan::IndexEntry> grown(out.index.size() * 2);
        const u64 mask = grown.size() - 1;
        const u32 shift = 64 - std::countr_zero(grown.size());
        for (const VertexStageScan::IndexEntry& entry : out.index) {
            if (entry.stamp != out.index_stamp) {
                continue;
            }
            const u64 hash = entry.address * 0x9e3779b97f4a7c15ULL;
            size_t at = static_cast<size_t>(hash >> shift) & mask;
            while (grown[at].stamp == out.index_stamp) {
                at = (at + 1) & mask;
            }
            grown[at] = entry;
        }
        out.index_shift = shift;
        out.index = std::move(grown);
    };
    const auto add = [&](const VC::BufferRange& range) {
        if (range.address == 0 || range.size == 0 || range.size > limits.max_range_bytes ||
            served(range)) {
            return;
        }
        const size_t mask = out.index.size() - 1;
        const u32 stamp = out.index_stamp;
        size_t at = probe(range.address);
        while (out.index[at].stamp == stamp) {
            if (out.index[at].address == range.address) {
                VC::BufferRange& known = out.ranges[out.index[at].index];
                if (range.size > known.size) {
                    if (out.bytes + (range.size - known.size) <= limits.max_total_bytes) {
                        out.bytes += range.size - known.size;
                        known.size = range.size;
                    } else {
                        out.capped = true;
                    }
                }
                return;
            }
            at = (at + 1) & mask;
        }
        if (out.bytes + range.size > limits.max_total_bytes) {
            out.capped = true;
            return;
        }
        if ((out.ranges.size() + 1) * 2 > out.index.size()) {
            grow();
            const size_t grown_mask = out.index.size() - 1;
            at = probe(range.address);
            while (out.index[at].stamp == stamp) {
                at = (at + 1) & grown_mask;
            }
        }
        out.index[at] = {range.address, out.ranges.size(), stamp, 0};
        out.ranges.push_back(range);
        out.bytes += range.size;
    };
    for (const VC::BufferRange& range : bound) {
        add(range);
    }
    VC::RecordReader reader{records.data(), records.size()};
    out.end = records.data();
    const u64* const records_end = records.data() + records.size();
    while (true) {
        const u64* const before = reader.Cursor();
        if (const PassSegment* const segment = segments.At(before)) {
            out.open_runs.clear();
            for (const VertexRun& run : segment->runs) {
                if (!served_run(run)) {
                    out.open_runs.push_back(run);
                }
            }
            if (!out.open_runs.empty()) {
                for (const VC::BufferRange& range : segment->ranges) {
                    if (InVertexRuns(out.open_runs, range.address)) {
                        add(range);
                    }
                }
            }
            out.draws += segment->draws;
            reader = VC::RecordReader{segment->end,
                                      static_cast<size_t>(records_end - segment->end)};
            continue;
        }
        const VC::RecordHeader* header = reader.Next();
        if (header == nullptr) {
            out.end = before;
            return;
        }
        const auto op = VC::RecordOp(header);
        if (!keeps_pass(op)) {
            out.end = before;
            return;
        }
        if (op == VC::Op::Draw || op == VC::Op::DrawIndexed) {
            ++out.draws;
        }
        ForEachVertexRange(header, indices, add);
    }
}

struct VertexStageSource {
    u64 pool;
    u64 offset;
    u64 size;
    u64 address;
    u32 span{};
};

struct VertexStageSpan {
    u64 pool;
    u64 begin;
    u64 end;
};

inline u64 CoalesceVertexStageSources(std::span<VertexStageSource> sources,
                                      const VertexStageLimits& limits,
                                      std::vector<VertexStageSpan>& spans) {
    spans.clear();
    std::ranges::sort(sources, [](const VertexStageSource& a, const VertexStageSource& b) {
        return a.pool != b.pool ? a.pool < b.pool : a.offset < b.offset;
    });
    u64 source_bytes = 0;
    for (const VertexStageSource& source : sources) {
        source_bytes += source.size;
    }
    u64 gap_bytes = 0;
    u64 covered = 0;
    for (VertexStageSource& source : sources) {
        const u64 end = source.offset + source.size;
        if (!spans.empty()) {
            VertexStageSpan& open = spans.back();
            const u64 gap = source.offset > open.end ? source.offset - open.end : 0;
            const u64 merged_end = (std::max)(open.end, end);
            if (open.pool == source.pool && gap <= limits.max_gap_bytes &&
                merged_end - open.begin <= limits.max_span_bytes &&
                gap_bytes + gap <= source_bytes) {
                gap_bytes += gap;
                covered += merged_end - open.end;
                open.end = merged_end;
                source.span = static_cast<u32>(spans.size() - 1);
                continue;
            }
        }
        source.span = static_cast<u32>(spans.size());
        spans.push_back({source.pool, source.offset, end});
        covered += source.size;
    }
    return covered;
}

struct VertexStageTask {
    u32 source;
    u32 destination;
    u32 count;
    u32 unused;
};
static_assert(sizeof(VertexStageTask) == 16);

inline constexpr u32 VERTEX_STAGE_TASK_UNITS = 4096;

inline void AppendVertexStageTasks(u64 source_offset, u64 destination_offset, u64 size,
                                   std::vector<VertexStageTask>& tasks) {
    const u64 head = source_offset % 16;
    u64 source_unit = source_offset / 16;
    u64 destination_unit = (destination_offset - head) / 16;
    u64 units = (head + size + 15) / 16;
    while (units != 0) {
        const u64 count = (std::min<u64>)(units, VERTEX_STAGE_TASK_UNITS);
        tasks.push_back({static_cast<u32>(source_unit), static_cast<u32>(destination_unit),
                         static_cast<u32>(count), 0});
        source_unit += count;
        destination_unit += count;
        units -= count;
    }
}

}
