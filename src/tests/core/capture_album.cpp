// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <system_error>

#include <catch2/catch_test_macros.hpp>

#include "common/fs/path_util.h"
#include "common/scope_exit.h"
#include "core/core.h"
#include "core/hle/service/caps/caps_manager.h"

TEST_CASE("The capture album skips invalid filenames and keeps valid screenshots", "[capture]") {
    namespace fs = std::filesystem;
    using namespace Service::Capture;
    constexpr auto album_path = Common::FS::EdenPath::ScreenshotsDir;
    const auto previous = Common::FS::GetEdenPath(album_path);
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = fs::temp_directory_path() / ("eglantine-capture-" + std::to_string(stamp));
    REQUIRE(fs::create_directory(directory));
    SCOPE_EXIT {
        std::error_code error;
        if (fs::is_directory(previous, error)) {
            Common::FS::SetEdenPath(album_path, previous);
        } else {
            Common::FS::SetAppDirectory({});
        }
        fs::remove_all(directory, error);
    };
    Common::FS::SetEdenPath(album_path, directory);
    REQUIRE(Common::FS::GetEdenPath(album_path) == directory);
    std::ofstream{directory / "0100000000001000_2026-12-02_19-30-55.png"}.put('\n');
    std::ofstream{directory / "0100000000001000_2026-999-02_19-30-55.png"}.put('\n');
    std::ofstream{directory / "README.txt"}.put('\n');

    Core::System system;
    AlbumManager album{system};
    REQUIRE(album.IsAlbumMounted(AlbumStorage::Sd).IsSuccess());
    std::array<AlbumEntry, 4> entries{};
    u64 count{};
    REQUIRE(album.GetAlbumFileList(entries, count, AlbumStorage::Sd, 0).IsSuccess());
    REQUIRE(count == 1);
    REQUIRE(entries[0].file_id.application_id == 0x0100000000001000ULL);
    REQUIRE(entries[0].file_id.date.month == 12);
    REQUIRE(entries[0].file_id.date.second == 55);
}
