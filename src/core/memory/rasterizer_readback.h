// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <utility>

#include "common/common_types.h"
#include "video_core/rasterizer_download_area.h"

namespace Core::Memory {

template <typename Disarm, typename Download>
void ReadRasterizerCachedArea(VideoCore::RasterizerDownloadArea& area, DAddr address, size_t size,
                              Disarm&& disarm, Download&& download) {
    std::forward<Disarm>(disarm)();
    if (area.start_address <= address && address + size <= area.end_address) {
        return;
    }
    area = std::forward<Download>(download)(address, size);
}

}
