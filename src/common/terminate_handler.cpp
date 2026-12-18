// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <thread>
#include <utility>

#include "common/exception_boundary.h"
#include "common/logging.h"
#include "common/terminate_handler.h"

namespace Common {
namespace {

[[noreturn]] void OnTerminate() {
    // A throw while logging comes back here: abort. Another thread terminating meanwhile waits
    // for the first one's abort, so its message isn't cut short.
    static std::atomic_flag entered{};
    thread_local bool reentered{};
    if (std::exchange(reentered, true)) {
        std::abort();
    }
    if (entered.test_and_set()) {
        while (true) {
            std::this_thread::sleep_for(std::chrono::seconds{1});
        }
    }
    if (const std::exception_ptr exception = std::current_exception()) {
        ReportUncaughtException(exception);
    } else {
        LOG_CRITICAL(Debug, "std::terminate called without an active exception");
    }
    Log::Stop();
    std::abort();
}

} // Anonymous namespace

void InstallTerminateHandler() {
    std::set_terminate(OnTerminate);
}

} // namespace Common
