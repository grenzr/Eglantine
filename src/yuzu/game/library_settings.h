// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <tuple>

#include "common/fs/path_util.h"
#include "qt_common/config/uisettings.h"

namespace UISettings {

[[nodiscard]] inline auto LibrarySettings() {
    using Common::FS::EdenPath;
    using Common::FS::GetEdenPath;
    return std::tuple{
        values.show_add_ons.GetValue(), values.show_size.GetValue(), values.show_types.GetValue(),
        values.show_play_time.GetValue(), values.show_path.GetValue(), values.cache_game_list.GetValue(),
        values.folder_icon_size.GetValue(), values.row_1_text_id.GetValue(), values.row_2_text_id.GetValue(),
        values.language.GetValue(), Settings::values.language_index.GetValue(),
        GetEdenPath(EdenPath::NANDDir), GetEdenPath(EdenPath::SDMCDir), GetEdenPath(EdenPath::LoadDir),
    };
}

}
