// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/common_types.h"
#include "common/range_sets.inc"
#include "common/slot_vector.h"

namespace VideoCommon {

template <class Image>
struct PendingImageDownload {
    bool is_swizzle;
    size_t async_buffer_id;
    Common::SlotId object_id;
    std::shared_ptr<Image> retired_image{};
    DAddr target_address{};
    u64 target_size{};
    std::optional<Common::RangeSet<DAddr>> written_ranges{};

    Image& GetImage(Common::SlotVector<Image>& images) const {
        return retired_image ? *retired_image : images[object_id];
    }

    [[nodiscard]] bool Overlaps(DAddr address, size_t size) const noexcept {
        if (target_size == 0 || size == 0) {
            return false;
        }
        const DAddr end = address + size;
        const DAddr target_end = target_address + target_size;
        return address < target_end && target_address < end;
    }

    void SetTarget(DAddr address, u64 size, bool scattered) noexcept {
        target_address = scattered ? 0 : address;
        target_size = scattered ? (std::numeric_limits<u64>::max)() : size;
    }

    void RecordWrite(DAddr address, size_t size) {
        if (!written_ranges) {
            written_ranges.emplace();
        }
        written_ranges->Add(address, size);
    }
};

template <class Image>
void RecordPendingImageDownloadWrites(std::vector<PendingImageDownload<Image>>& downloads,
                                      DAddr address, size_t size) {
    for (PendingImageDownload<Image>& download : downloads) {
        if (download.Overlaps(address, size)) {
            download.RecordWrite(address, size);
        }
    }
}

template <class Image, class Downloads>
size_t DeduplicatePendingImageDownloads(Downloads& downloads, Common::SlotVector<Image>& images) {
    std::unordered_map<const Image*, size_t> first;
    for (size_t index = 0; index < downloads.size(); ++index) {
        auto& download = downloads[index];
        if (!download.is_swizzle) {
            continue;
        }
        const auto [it, inserted] = first.try_emplace(&download.GetImage(images), index);
        if (!inserted) {
            downloads[it->second].written_ranges = std::move(download.written_ranges);
        }
    }
    std::unordered_set<const Image*> seen;
    const size_t previous_size = downloads.size();
    const auto end = std::remove_if(downloads.begin(), downloads.end(), [&](const auto& download) {
        return download.is_swizzle && !seen.insert(&download.GetImage(images)).second;
    });
    downloads.erase(end, downloads.end());
    return previous_size - downloads.size();
}

template <class Image, class Downloads, class Batches>
bool RetainPendingImageDownloads(Common::SlotId id, Image& image, Downloads& pending,
                                 Batches& submitted) {
    std::shared_ptr<Image> retained;
    const auto retain = [&](auto& downloads) {
        for (auto& download : downloads) {
            if (!download.is_swizzle || download.object_id != id || download.retired_image) continue;
            if (!retained) retained = std::make_shared<Image>(std::move(image));
            download.retired_image = retained;
        }
    };
    retain(pending);
    for (auto& downloads : submitted) retain(downloads);
    return retained != nullptr;
}

}
