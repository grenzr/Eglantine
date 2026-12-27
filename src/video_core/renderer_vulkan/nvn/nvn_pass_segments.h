// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <iterator>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "common/common_types.h"
#include "video_core/nvn/record.h"

namespace Vulkan::Nvn {

struct IndexStageFilter {
    bool enabled{};
    bool uint8_indices{};
};

[[nodiscard]] constexpr u32 VertexStageIndexSize(u32 type) noexcept {
    return type <= 2 ? 1u << type : 0u;
}

[[nodiscard]] constexpr bool VertexStageBindsIndices(const VideoCommon::Nvn::DrawIndexedPayload& p,
                                                     bool uint8_indices) noexcept {
    return p.indirect == 0 && p.count_address == 0 && p.count != 0 && p.index_address != 0 &&
           p.mode != 2 && p.mode != 7 && p.mode != 8 && VertexStageIndexSize(p.index_type) != 0 &&
           (p.index_type != 0 || uint8_indices);
}

template <typename Add>
void ForEachVertexRange(const VideoCommon::Nvn::RecordHeader* header,
                        const IndexStageFilter& indices, Add&& add) {
    namespace VC = VideoCommon::Nvn;
    const auto op = VC::RecordOp(header);
    if (op == VC::Op::DrawIndexed) {
        if (indices.enabled && VC::RecordPayloadSize(header) >= sizeof(VC::DrawIndexedPayload)) {
            const auto* draw = VC::RecordPayload<VC::DrawIndexedPayload>(header);
            if (VertexStageBindsIndices(*draw, indices.uint8_indices)) {
                add(VC::BufferRange{draw->index_address,
                                    u64{draw->count} * VertexStageIndexSize(draw->index_type)});
            }
        }
    } else if (op == VC::Op::BindVertexBuffers &&
               VC::RecordPayloadSize(header) >= sizeof(VC::BindVertexBuffersPayload)) {
        const auto* payload = VC::RecordPayload<VC::BindVertexBuffersPayload>(header);
        const size_t available =
            (VC::RecordPayloadSize(header) - sizeof(VC::BindVertexBuffersPayload)) /
            sizeof(VC::BufferRange);
        const size_t count = (std::min<size_t>)(payload->count, available);
        const auto* ranges = VC::TrailingArray<VC::BufferRange>(payload);
        for (size_t i = 0; i < count; ++i) {
            add(ranges[i]);
        }
    }
}

inline constexpr u64 MAX_VERTEX_RANGE_BYTES = u64{1} << 20;

struct VertexRun {
    u64 address{};
    u64 size{};
    u32 ranges{};
};

inline void MergeVertexRuns(std::span<const VideoCommon::Nvn::BufferRange> ranges,
                            std::vector<VideoCommon::Nvn::BufferRange>& sorted,
                            std::vector<VertexRun>& runs) {
    constexpr u64 PAGE = 4096;
    runs.clear();
    sorted.clear();
    for (const VideoCommon::Nvn::BufferRange& range : ranges) {
        if (range.address != 0 && range.size != 0 && range.size <= MAX_VERTEX_RANGE_BYTES &&
            range.address <= ~u64{0} - range.size) {
            sorted.push_back(range);
        }
    }
    std::ranges::sort(sorted, {}, &VideoCommon::Nvn::BufferRange::address);
    for (const VideoCommon::Nvn::BufferRange& range : sorted) {
        const u64 end = range.address + range.size;
        if (!runs.empty()) {
            VertexRun& run = runs.back();
            const u64 run_end = run.address + run.size;
            if (range.address / PAGE <= (run_end - 1) / PAGE + 1) {
                run.size = (std::max)(run_end, end) - run.address;
                ++run.ranges;
                continue;
            }
        }
        runs.push_back({range.address, range.size, 1});
    }
}

[[nodiscard]] inline bool InVertexRuns(std::span<const VertexRun> runs, u64 address) {
    const auto next = std::ranges::upper_bound(runs, address, {}, &VertexRun::address);
    if (next == runs.begin()) {
        return false;
    }
    const VertexRun& run = *std::prev(next);
    return address - run.address < run.size;
}

struct PassSegment {
    const u64* begin{};
    const u64* end{};
    u32 draws{};
    std::vector<VideoCommon::Nvn::BufferRange> ranges;
    std::vector<VertexRun> runs;
    std::atomic<const PassSegment*> next{};
};

class PassSegmentCursor {
public:
    PassSegmentCursor() = default;
    explicit PassSegmentCursor(const std::atomic<const PassSegment*>* first) : link{first} {}

    [[nodiscard]] const PassSegment* At(const u64* record) {
        while (link != nullptr) {
            const PassSegment* const segment = link->load(std::memory_order_acquire);
            if (segment == nullptr || segment->begin > record) {
                return nullptr;
            }
            if (segment->begin == record) {
                return segment;
            }
            link = &segment->next;
        }
        return nullptr;
    }

private:
    const std::atomic<const PassSegment*>* link{};
};

class PassSegments {
public:
    static constexpr u32 MAX_DRAWS = 128;
    static constexpr size_t MIN_WORDS = 4096;

    PassSegments(std::span<const std::vector<u64>> lists_, IndexStageFilter indices_)
        : indices{indices_} {
        for (const std::vector<u64>& words : lists_) {
            lists.emplace_back().words = words;
        }
    }

    template <typename KeepsPass>
    void Run(KeepsPass&& keeps_pass) {
        State expected = State::Queued;
        if (!state.compare_exchange_strong(expected, State::Running)) {
            return;
        }
        for (List& list : lists) {
            if (!ScanList(list, keeps_pass)) {
                break;
            }
        }
        state.store(State::Done);
        state.notify_all();
    }

    void Stop() {
        cancelled.store(true, std::memory_order_relaxed);
        State seen = State::Queued;
        if (state.compare_exchange_strong(seen, State::Done)) {
            return;
        }
        while (seen == State::Running) {
            state.wait(seen);
            seen = state.load();
        }
    }

    [[nodiscard]] PassSegmentCursor CursorOf(size_t list, std::span<const u64> records) const {
        if (list >= lists.size() || lists[list].words.data() != records.data()) {
            return {};
        }
        return PassSegmentCursor{&lists[list].first};
    }

private:
    enum class State : u32 {
        Queued,
        Running,
        Done,
    };
    struct List {
        std::span<const u64> words;
        std::atomic<const PassSegment*> first{};
        std::deque<PassSegment> segments;
    };

    class Repeats {
    public:
        void Clear() {
            ++segment;
        }
        [[nodiscard]] bool Seen(const VideoCommon::Nvn::BufferRange& range) {
            Entry& entry = entries[(range.address >> 4) * 0x9E3779B97F4A7C15ull >> 55];
            if (entry.segment == segment && entry.address == range.address &&
                entry.size == range.size) {
                return true;
            }
            entry = {range.address, range.size, segment};
            return false;
        }

    private:
        struct Entry {
            u64 address{};
            u64 size{};
            u64 segment{};
        };
        std::array<Entry, 512> entries{};
        u64 segment{1};
    };

    [[nodiscard]] static bool Ends(VideoCommon::Nvn::Op op) {
        using VideoCommon::Nvn::Op;
        return op == Op::SetRenderTargets || op == Op::Barrier || op == Op::SetRenderCondition ||
               op == Op::CallList;
    }

    template <typename KeepsPass>
    bool ScanList(List& list, KeepsPass&& keeps_pass) {
        namespace VC = VideoCommon::Nvn;
        VC::RecordReader reader{list.words.data(), list.words.size()};
        std::atomic<const PassSegment*>* link = &list.first;
        const u64* begin = list.words.data();
        u32 draws = 0;
        bool first_draw = true;
        std::vector<VC::BufferRange> ranges;
        repeats.Clear();
        const auto publish = [&](const u64* end, const u64* next_begin) {
            if (end != begin) {
                PassSegment& segment = list.segments.emplace_back();
                segment.begin = begin;
                segment.end = end;
                segment.draws = draws;
                segment.ranges = ranges;
                MergeVertexRuns(ranges, sorted, segment.runs);
                link->store(&segment, std::memory_order_release);
                link = &segment.next;
            }
            begin = next_begin;
            draws = 0;
            ranges.clear();
            repeats.Clear();
            return !cancelled.load(std::memory_order_relaxed);
        };
        while (true) {
            const u64* const before = reader.Cursor();
            const VC::RecordHeader* const header = reader.Next();
            if (header == nullptr) {
                return publish(before, before);
            }
            const auto op = VC::RecordOp(header);
            if (Ends(op) || !keeps_pass(op)) {
                if (!publish(before, reader.Cursor())) {
                    return false;
                }
                first_draw = true;
                continue;
            }
            ForEachVertexRange(header, indices, [&](const VC::BufferRange& range) {
                if (!repeats.Seen(range)) {
                    ranges.push_back(range);
                }
            });
            if (op == VC::Op::Draw || op == VC::Op::DrawIndexed) {
                ++draws;
                if (std::exchange(first_draw, false) || draws == MAX_DRAWS) {
                    if (!publish(reader.Cursor(), reader.Cursor())) {
                        return false;
                    }
                }
            }
        }
    }

    std::deque<List> lists;
    IndexStageFilter indices;
    Repeats repeats;
    std::vector<VideoCommon::Nvn::BufferRange> sorted;
    std::atomic<State> state{State::Queued};
    std::atomic<bool> cancelled{};
};

class PassSegmentsHold {
public:
    PassSegmentsHold() = default;
    explicit PassSegmentsHold(std::shared_ptr<PassSegments> segments_)
        : segments{std::move(segments_)} {}
    PassSegmentsHold(PassSegmentsHold&&) noexcept = default;
    PassSegmentsHold& operator=(PassSegmentsHold&& other) noexcept {
        Release();
        segments = std::move(other.segments);
        return *this;
    }
    ~PassSegmentsHold() {
        Release();
    }

    void Release() {
        if (segments) {
            segments->Stop();
            segments.reset();
        }
    }

    [[nodiscard]] const PassSegments* Get() const {
        return segments.get();
    }

private:
    std::shared_ptr<PassSegments> segments;
};

}
