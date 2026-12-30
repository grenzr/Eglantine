// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdlib>

#include "common/logging.h"

extern "C" void ctil_engine_trap(const char* engine, const char* what, const char* where);

extern "C" void ctil_engine_trap(const char* engine, const char* what, const char* where) {
    LOG_CRITICAL(Common, "{} trapped: {} at {}", engine, what, where);
    std::abort();
}
