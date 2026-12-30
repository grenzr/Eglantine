// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/file_sys/partition_filesystem.h"
#include "core/file_sys/vfs/vfs_vector.h"
#include "core/loader/loader.h"

namespace {
void Put(std::vector<u8>& out, u64 value, std::size_t bytes) {
    for (std::size_t i = 0; i < bytes; i++) {
        out.push_back(static_cast<u8>(value >> (8 * i)));
    }
}

std::vector<u8> Partition(std::string_view magic, std::size_t entry_bytes) {
    constexpr std::string_view Names{"a\0bc\0", 5};
    std::vector<u8> out(magic.begin(), magic.end());
    Put(out, 2, 4);
    Put(out, Names.size(), 4);
    Put(out, 0, 4);
    for (const auto [offset, size, name] : {std::array<u64, 3>{0, 3, 0}, {3, 2, 2}}) {
        const std::size_t end = out.size() + entry_bytes;
        Put(out, offset, 8);
        Put(out, size, 8);
        Put(out, name, 4);
        out.resize(end);
    }
    out.insert(out.end(), Names.begin(), Names.end());
    constexpr std::string_view Data{"onetw"};
    out.insert(out.end(), Data.begin(), Data.end());
    return out;
}
}

TEST_CASE("PartitionFilesystem reads PFS0 and HFS0 tables", "[vfs]") {
    for (const auto& [magic, entry_bytes] :
         {std::pair<std::string_view, std::size_t>{"PFS0", 0x18}, {"HFS0", 0x40}}) {
        const auto file = std::make_shared<FileSys::VectorVfsFile>(Partition(magic, entry_bytes));
        const FileSys::PartitionFilesystem pfs{file};
        REQUIRE(pfs.GetStatus() == Loader::ResultStatus::Success);
        CHECK(pfs.GetName() == magic);
        const auto files = pfs.GetFiles();
        REQUIRE(files.size() == 2);
        CHECK(files[0]->GetName() == "a");
        CHECK(files[0]->ReadAllBytes() == std::vector<u8>{'o', 'n', 'e'});
        CHECK(files[1]->GetName() == "bc");
        CHECK(files[1]->ReadAllBytes() == std::vector<u8>{'t', 'w'});
    }
}

TEST_CASE("PartitionFilesystem refuses bad tables", "[vfs]") {
    auto truncated = Partition("PFS0", 0x18);
    truncated.resize(0x20);
    CHECK(FileSys::PartitionFilesystem{std::make_shared<FileSys::VectorVfsFile>(truncated)}
              .GetStatus() == Loader::ResultStatus::ErrorIncorrectPFSFileSize);
    CHECK(FileSys::PartitionFilesystem{
              std::make_shared<FileSys::VectorVfsFile>(Partition("XXXX", 0x18))}
              .GetStatus() == Loader::ResultStatus::ErrorBadPFSHeader);
}
