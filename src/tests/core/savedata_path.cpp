// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <chrono>
#include <filesystem>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>

#include "core/file_sys/fs_save_data_types.h"
#include "core/file_sys/savedata_factory.h"
#include "core/file_sys/vfs/vfs_real.h"

namespace {

namespace fs = std::filesystem;

constexpr u64 ApplicationId = 0x0400000000012000;
constexpr u64 ProgramId = ApplicationId + 1;
constexpr u128 UserId{0x1122334455667788, 0x99AABBCCDDEEFF00};

struct SaveRoot {
    fs::path path = fs::temp_directory_path() /
                    ("savedata-path-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    FileSys::RealVfsFilesystem filesystem;

    SaveRoot() {
        fs::create_directories(path);
    }
    ~SaveRoot() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }

    std::string Find(u64 title_id) {
        return FileSys::SaveDataFactory::GetFullPath(
            title_id, filesystem.OpenDirectory(path.string(), FileSys::OpenMode::ReadWrite),
            FileSys::SaveDataSpaceId::User, FileSys::SaveDataType::Account, 0, UserId, 0);
    }

    static std::string Expected(u64 title_id) {
        return fmt::format("/user/save/{:016X}/{:016X}{:016X}/{:016X}", 0, UserId[1], UserId[0],
                           title_id);
    }

    void AddFolder(u64 title_id) {
        fs::create_directories(path / Expected(title_id).substr(1));
    }

    void AddSave(u64 title_id) {
        AddFolder(title_id);
        fs::create_directories(path / Expected(title_id).substr(1) / "slot");
    }
};

}

TEST_CASE("A program without a save uses the save of its application", "[savedata]") {
    SaveRoot root;
    CHECK(root.Find(ProgramId) == SaveRoot::Expected(ProgramId));

    root.AddFolder(ApplicationId);
    CHECK(root.Find(ProgramId) == SaveRoot::Expected(ProgramId));

    root.AddSave(ApplicationId);
    CHECK(root.Find(ProgramId) == SaveRoot::Expected(ApplicationId));

    root.AddFolder(ProgramId);
    CHECK(root.Find(ProgramId) == SaveRoot::Expected(ApplicationId));
    CHECK(root.Find(ApplicationId) == SaveRoot::Expected(ApplicationId));
}

TEST_CASE("A program keeps the save it already has", "[savedata]") {
    SaveRoot root;
    root.AddSave(ApplicationId);
    root.AddSave(ProgramId);
    CHECK(root.Find(ProgramId) == SaveRoot::Expected(ProgramId));
    CHECK(root.Find(ApplicationId) == SaveRoot::Expected(ApplicationId));
}

TEST_CASE("Cache and temporary saves use the program id when the title id is zero",
          "[savedata]") {
    SaveRoot root;
    auto dir = root.filesystem.OpenDirectory(root.path.string(), FileSys::OpenMode::ReadWrite);
    const auto cache = FileSys::SaveDataFactory::GetFullPath(
        ProgramId, dir, FileSys::SaveDataSpaceId::User, FileSys::SaveDataType::Cache, 0, UserId, 0);
    const auto temporary = FileSys::SaveDataFactory::GetFullPath(
        ProgramId, dir, FileSys::SaveDataSpaceId::User, FileSys::SaveDataType::Temporary, 0,
        UserId, 0);
    CHECK(cache == fmt::format("/user/save/cache/{:016X}", ProgramId));
    CHECK(temporary == fmt::format("/user/{:016X}/{:016X}{:016X}/{:016X}", 0, UserId[1],
                                   UserId[0], ProgramId));
}
