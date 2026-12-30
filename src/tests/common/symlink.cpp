// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <fstream>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "common/fs/symlink.h"
#include "tests/temp_path.h"

namespace {

namespace fs = std::filesystem;

void Write(const fs::path& path, const std::string& text) {
    std::ofstream{path, std::ios::binary} << text;
}

std::string Read(const fs::path& path) {
    std::ifstream file{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, {}};
}

bool CreateLink(const fs::path& target, const fs::path& link) {
#ifdef _WIN32
    return Common::FS::CreateJunction(target, link);
#else
    return Common::FS::CreateSymlink(target, link);
#endif
}

}

TEST_CASE("Directory links reach targets a shell would misread", "[common][symlink]") {
    const Tests::TempDir directory{"symlink"};
    const fs::path name = GENERATE(fs::path{"plain"}, fs::path{"with space"}, fs::path{"a & b"},
                                   fs::path{"%PATH%"}, fs::path{"(x) ^ 'y'"},
                                   fs::path{u8"\u30bb\u30fc\u30d6 \u00e9"});
    const fs::path target = directory.Path() / "targets" / name;
    const fs::path link = directory.Path() / name;
    fs::create_directories(target);
    Write(target / "save", "original");

    REQUIRE(CreateLink(target, link));
    CHECK(Common::FS::IsSymlink(link));
    CHECK_FALSE(Common::FS::IsSymlink(target));
    CHECK(fs::equivalent(link, target));
    CHECK(Read(link / "save") == "original");

    Write(link / "new", "through the link");
    CHECK(Read(target / "new") == "through the link");

    CHECK(fs::remove(link));
    CHECK_FALSE(fs::exists(link));
    CHECK(Read(target / "save") == "original");
}

TEST_CASE("Directory links never replace what is already there", "[common][symlink]") {
    const Tests::TempDir directory{"symlink"};
    const fs::path target = directory.Path() / "target";
    const fs::path existing = directory.Path() / "existing";
    fs::create_directories(target);
    fs::create_directories(existing);
    Write(existing / "save", "keep");

    CHECK_FALSE(CreateLink(target, existing));
    CHECK_FALSE(Common::FS::CreateSymlink(target, existing));
    CHECK_FALSE(Common::FS::IsSymlink(existing));
    CHECK(Read(existing / "save") == "keep");
}

TEST_CASE("Directory links fail without a parent folder", "[common][symlink]") {
    const Tests::TempDir directory{"symlink"};
    const fs::path link = directory.Path() / "missing" / "link";
    CHECK_FALSE(CreateLink(directory.Path(), link));
    CHECK_FALSE(fs::exists(link.parent_path()));
}

#ifdef _WIN32
TEST_CASE("Junctions refuse targets that are not on a local volume", "[common][symlink]") {
    const Tests::TempDir directory{"symlink"};
    const fs::path link = directory.Path() / "link";
    CHECK_FALSE(Common::FS::CreateJunction(L"\\\\server\\share\\folder", link));
    CHECK_FALSE(Common::FS::CreateJunction(L"\\\\?\\UNC\\server\\share\\folder", link));
    CHECK_FALSE(fs::exists(link));
}

TEST_CASE("Junctions accept verbatim local paths", "[common][symlink]") {
    const Tests::TempDir directory{"symlink"};
    const fs::path target = directory.Path() / "target";
    const fs::path link = directory.Path() / "link";
    fs::create_directories(target);
    REQUIRE(Common::FS::CreateJunction(fs::path{L"\\\\?\\"} += target, link));
    CHECK(fs::equivalent(link, target));
}
#endif
