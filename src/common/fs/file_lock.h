// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Lichii Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// Adapted from https://github.com/zortos293/Lichii/blob/main/src/common/fs/file_lock.h

#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>

#include "common/polyfill_thread.h"

namespace Common::FS {

class FileLock {
public:
    explicit FileLock(const std::filesystem::path& path, std::chrono::milliseconds wait = {},
                      std::stop_token stop = {});
    ~FileLock();

    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;

    [[nodiscard]] bool Held() const noexcept {
        return held;
    }

    [[nodiscard]] bool Busy() const noexcept {
        return busy;
    }

private:
    std::intptr_t handle{-1};
    bool held{};
    bool busy{};
};

}
