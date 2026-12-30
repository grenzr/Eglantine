// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#ifndef _WIN32
#include <unistd.h>
#endif

#include <catch2/catch_test_macros.hpp>

#include "common/host_memory.h"

namespace Tests {

inline void RequireFastmem(const Common::HostMemory& memory) {
    REQUIRE(memory.BackingBasePointer() != nullptr);
#ifndef _WIN32
    if (sysconf(_SC_PAGESIZE) > 4096) {
        REQUIRE(memory.VirtualBasePointer() == nullptr);
        SKIP("Fastmem requires 4 KiB host pages");
    }
#endif
    REQUIRE(memory.VirtualBasePointer() != nullptr);
}

}
