// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdlib>
#include <cstring>

#include "common/switches.h"

namespace Common {

inline bool EnvGate(const char* name) {
    const char* value = Common::Switch::Find(name);
    return value == nullptr || std::strcmp(value, "0") != 0;
}

}
