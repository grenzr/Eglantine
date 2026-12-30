// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "core/hle/result.h"

namespace FileSys {

#include "core/hle/results/errors.inc"
constexpr Result ResultDataCorrupted{ErrorModule::FS, 4000};

}
