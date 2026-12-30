// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdlib>
#include <filesystem>

#include <catch2/catch_test_macros.hpp>

#include "common/fs/path_util.h"
#include "common/switches.h"

TEST_CASE("The test process isolates its default shader cache", "[test-cache-isolation]") {
    const auto shader = Common::FS::GetEdenPath(Common::FS::EdenPath::ShaderDir);
    REQUIRE(std::filesystem::is_directory(shader));
    CHECK(std::filesystem::canonical(shader).parent_path() ==
          std::filesystem::canonical(std::filesystem::temp_directory_path()));
    CHECK(shader.filename().string().starts_with("eglantine-tests-shader-"));
    CHECK(Common::Switch::Get("EDEN_NX2_NVN_CACHE_DIR") == nullptr);
}

TEST_CASE("The test process stays out of the user profile", "[test-cache-isolation]") {
    using Common::FS::EdenPath;
    const auto root = Common::FS::GetEdenPath(EdenPath::ShaderDir);
    for (int i = 0; i <= static_cast<int>(EdenPath::StreamlineDir); ++i) {
        const auto path = Common::FS::GetEdenPath(static_cast<EdenPath>(i));
        const auto relative = path.lexically_relative(root);
        INFO(path.string());
        CHECK_FALSE(relative.empty());
        CHECK(*relative.begin() != "..");
    }
}
