// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdlib>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <system_error>

#include <catch2/catch_session.hpp>

#include "common/fs/path_util.h"
#include "common/switches.h"
#include "tests/temp_path.h"

namespace {

class TestProfile {
public:
    bool Create() {
        std::error_code error;
        const auto temp = std::filesystem::temp_directory_path(error);
        if (error) return false;
        const auto parent = std::filesystem::canonical(temp, error);
        if (error) return false;
        for (size_t attempt = 0; attempt < 128; ++attempt) {
            const auto candidate = Tests::UniqueTempPath("eglantine-tests-shader");
            error.clear();
            if (!std::filesystem::create_directory(candidate, error)) {
                if (error && error != std::errc::file_exists) return false;
                continue;
            }
            const auto resolved = std::filesystem::canonical(candidate, error);
            if (error || resolved.parent_path() != parent ||
                std::filesystem::is_symlink(std::filesystem::symlink_status(candidate, error)) || error) {
                return false;
            }
            path = candidate;
            owned = resolved;
            std::random_device random;
            token = std::to_string(random()) + "-" + std::to_string(random());
            marker = path / (".test-owner-" + token);
            {
                std::ofstream file(marker, std::ios::binary | std::ios::out | std::ios::trunc);
                file << token;
                file.flush();
                if (!file.good()) return false;
            }
            return MoveEdenPaths() && ClearCacheOverride();
        }
        return false;
    }

    ~TestProfile() {
        if (path.empty()) return;
        std::error_code error;
        const auto resolved = std::filesystem::canonical(path, error);
        if (error || resolved != owned ||
            std::filesystem::is_symlink(std::filesystem::symlink_status(path, error)) || error) {
            return;
        }
        const auto marker_status = std::filesystem::symlink_status(marker, error);
        if (error || !std::filesystem::is_regular_file(marker_status)) return;
        std::ifstream file(marker, std::ios::binary);
        if (!file.is_open()) return;
        std::string contents(token.size(), '\0');
        file.read(contents.data(), static_cast<std::streamsize>(contents.size()));
        if (file.gcount() != static_cast<std::streamsize>(contents.size()) ||
            contents != token || file.peek() != std::char_traits<char>::eof()) return;
        file.close();
        std::filesystem::remove_all(path, error);
    }

private:
    bool MoveEdenPaths() const {
        using Common::FS::EdenPath;
        const auto user = path / "user";
        for (int i = 0; i <= static_cast<int>(EdenPath::StreamlineDir); ++i) {
            const auto directory = user / std::to_string(i);
            std::error_code error;
            std::filesystem::create_directories(directory, error);
            if (error) return false;
            Common::FS::SetEdenPath(static_cast<EdenPath>(i), directory);
            if (Common::FS::GetEdenPath(static_cast<EdenPath>(i)) != directory) return false;
        }
        Common::FS::SetEdenPath(EdenPath::SaveDir,
                                Common::FS::GetEdenPath(EdenPath::NANDDir));
        Common::FS::SetEdenPath(EdenPath::ShaderDir, path);
        return Common::FS::GetEdenPath(EdenPath::ShaderDir) == path;
    }

    static bool ClearCacheOverride() {
#ifdef _WIN32
        return _putenv_s("EDEN_NX2_NVN_CACHE_DIR", "") == 0;
#else
        return unsetenv("EDEN_NX2_NVN_CACHE_DIR") == 0;
#endif
    }

    std::filesystem::path path;
    std::filesystem::path owned;
    std::filesystem::path marker;
    std::string token;
};

}

int main(int argc, char* argv[]) {
    try {
        if (!Common::Switch::TakeArguments(argc, argv)) {
            return 1;
        }
        TestProfile profile;
        if (!profile.Create()) {
            std::cerr << "Cannot create isolated test profile\n";
            return 1;
        }
        return Catch::Session().run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "Cannot initialize isolated test profile: " << e.what() << '\n';
        return 1;
    }
}
