// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstring>

#include "video_core/nvn/gpu_contents.h"

namespace VideoCommon::Nvn {

namespace {

struct PageRun {
    u32 first;
    u32 count;
};
static_assert(sizeof(PageRun) == 8);

}

std::vector<u8> EncodeChangedPages(std::span<const u8> gpu, std::span<const u8> guest) {
    std::vector<PageRun> runs;
    u64 bytes = 0;
    for (u64 offset = 0; offset < gpu.size(); offset += GPU_CONTENT_PAGE) {
        const u64 size = std::min<u64>(GPU_CONTENT_PAGE, gpu.size() - offset);
        if (offset + size <= guest.size() &&
            std::memcmp(gpu.data() + offset, guest.data() + offset, size) == 0) {
            continue;
        }
        const u32 page = static_cast<u32>(offset / GPU_CONTENT_PAGE);
        if (!runs.empty() && runs.back().first + runs.back().count == page) {
            ++runs.back().count;
        } else {
            runs.push_back({page, 1});
        }
        bytes += size;
    }
    if (runs.empty()) {
        return {};
    }
    const u64 count = runs.size();
    const u64 table = runs.size() * sizeof(PageRun);
    std::vector<u8> out(static_cast<size_t>(sizeof(count) + table + bytes));
    std::memcpy(out.data(), &count, sizeof(count));
    std::memcpy(out.data() + sizeof(count), runs.data(), table);
    u64 cursor = sizeof(count) + table;
    for (const PageRun& run : runs) {
        const u64 begin = u64{run.first} * GPU_CONTENT_PAGE;
        const u64 size = std::min<u64>(u64{run.count} * GPU_CONTENT_PAGE, gpu.size() - begin);
        std::memcpy(out.data() + cursor, gpu.data() + begin, size);
        cursor += size;
    }
    return out;
}

bool DecodeChangedPages(std::span<const u8> payload, u64 range, std::vector<GpuContentRun>& runs) {
    runs.clear();
    u64 count = 0;
    if (payload.size() < sizeof(count)) {
        return false;
    }
    std::memcpy(&count, payload.data(), sizeof(count));
    if (count == 0 || count > (payload.size() - sizeof(count)) / sizeof(PageRun)) {
        return false;
    }
    u64 cursor = sizeof(count) + count * sizeof(PageRun);
    u64 last_end = 0;
    for (u64 i = 0; i < count; ++i) {
        PageRun run;
        std::memcpy(&run, payload.data() + sizeof(count) + i * sizeof(PageRun), sizeof(run));
        const u64 begin = u64{run.first} * GPU_CONTENT_PAGE;
        if (run.count == 0 || begin < last_end || begin >= range) {
            return false;
        }
        const u64 size = std::min<u64>(u64{run.count} * GPU_CONTENT_PAGE, range - begin);
        if (size > payload.size() - cursor) {
            return false;
        }
        runs.push_back(
            {begin, payload.subspan(static_cast<size_t>(cursor), static_cast<size_t>(size))});
        cursor += size;
        last_end = begin + size;
    }
    return cursor == payload.size();
}

}
