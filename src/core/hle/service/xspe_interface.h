// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <span>

#include "common/common_types.h"

namespace Service::Xspe {

struct Command {
    u32 id;
    const char* name;
};

struct Interface {
    const char* name;
    std::span<const Command> commands;
};

}
