// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <mutex>

namespace Service::FileSystem {

[[nodiscard]] inline std::unique_lock<std::mutex> LockFileServices() noexcept {
    static std::mutex mutex;
    return std::unique_lock{mutex};
}

}
