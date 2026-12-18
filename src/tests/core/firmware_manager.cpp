// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __ANDROID__

#include <chrono>
#include <filesystem>
#include <fstream>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

#include "common/fs/path_util.h"
#include "common/scope_exit.h"
#include "frontend_common/firmware_manager.h"

TEST_CASE("Firmware key copy errors return the frontend failure status", "[firmware]") {
    namespace fs = std::filesystem;
    constexpr auto keys_path = Common::FS::EdenPath::KeysDir;
    const auto previous = Common::FS::GetEdenPath(keys_path);
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = fs::temp_directory_path() / ("eglantine-key-copy-" + std::to_string(stamp));
    const auto source = directory / "source" / "prod.keys";
    const auto destination = directory / "destination";
    REQUIRE(fs::create_directories(source.parent_path()));
    SCOPE_EXIT {
        std::error_code error;
        if (fs::is_directory(previous, error)) {
            Common::FS::SetEdenPath(keys_path, previous);
        } else {
            Common::FS::SetAppDirectory({});
        }
        fs::remove_all(directory, error);
    };
    REQUIRE(fs::create_directories(destination / source.filename()));
    std::ofstream{source}.put('\n');
    REQUIRE(fs::is_regular_file(source));
    Common::FS::SetEdenPath(keys_path, destination);
    REQUIRE(Common::FS::GetEdenPath(keys_path) == destination);

    REQUIRE(FirmwareManager::InstallKeys(source.string(), ".keys") ==
            FirmwareManager::ErrorFailedCopy);
    REQUIRE(fs::is_directory(destination / source.filename()));
}

#endif
