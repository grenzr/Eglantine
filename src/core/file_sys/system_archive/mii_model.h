// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "common/common_types.h"
#include "core/file_sys/vfs/vfs_types.h"

namespace FileSys::SystemArchive {

inline constexpr u64 Switch1MiiModelId = 0x0100000000000802ULL;
inline constexpr u64 Switch2MiiModelId = 0x0400000000000802ULL;
inline constexpr u64 Switch2MiiResourceId = 0x0400000000000849ULL;

[[nodiscard]] constexpr bool IsSwitch2MiiModelId(u64 title_id) {
    return title_id == Switch2MiiModelId || title_id == Switch2MiiResourceId;
}

VirtualDir MiiModel();

VirtualDir AdaptSwitch1MiiModelForSwitch2(const VirtualDir& sw1_root);

}
