// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>

#include "common/common_funcs.h"
#include "video_core/texture_cache/image_base.h"
#include "video_core/texture_cache/types.h"

namespace VideoCommon {

template <typename ImageViews>
[[nodiscard]] bool PreparesImage(const ImageViews& image_views, ImageViewId id) noexcept {
    return id && id != NULL_IMAGE_VIEW_ID && !image_views[id].IsBuffer();
}

[[nodiscard]] inline bool SamplingChangesImage(const ImageBase& image) noexcept {
    return True(image.flags & (ImageFlagBits::CpuModified | ImageFlagBits::SparseTilesUnmapped)) ||
           (!image.aliased_images.empty() && image.newest_alias_tick > image.modification_tick);
}

template <typename Views, typename ImageViews, typename Images>
[[nodiscard]] bool SampledViewsChange(const Views& views, const ImageViews& image_views,
                                      const Images& images) noexcept {
    return std::ranges::any_of(views, [&](const auto& view) {
        return PreparesImage(image_views, view.id) &&
               SamplingChangesImage(images[image_views[view.id].image_id]);
    });
}

}
