// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/file_sys/vfs/vfs_concat.h"
#include "core/file_sys/vfs/vfs_offset.h"
#include "core/file_sys/vfs/vfs_read_part.h"
#include "core/file_sys/vfs/vfs_real.h"
#include "core/file_sys/vfs/vfs_vector.h"

namespace {

namespace fs = std::filesystem;

struct TempFile {
    fs::path path = fs::temp_directory_path() /
                    ("vfs-real-read-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::vector<u8> content;

    explicit TempFile(std::size_t size) : content(size) {
        std::mt19937_64 rng{size};
        std::ranges::generate(content, [&] { return static_cast<u8>(rng()); });
        std::ofstream{path, std::ios::binary}.write(
            reinterpret_cast<const char*>(content.data()),
            static_cast<std::streamsize>(content.size()));
    }
    ~TempFile() {
        std::error_code ec;
        fs::remove(path, ec);
    }
};

class SerialFile final : public FileSys::VectorVfsFile {
public:
    using VectorVfsFile::VectorVfsFile;
    bool SupportsConcurrentReads() const override {
        return false;
    }
};

}

TEST_CASE("Large read-only files are read from several threads at once", "[vfs][vfs-real]") {
    const TempFile temp{(17U << 20) + 123};
    FileSys::RealVfsFilesystem filesystem;
    const auto file = filesystem.OpenFile(temp.path.string(), FileSys::OpenMode::Read);
    REQUIRE(file);
    REQUIRE(file->SupportsConcurrentReads());

    std::atomic<u32> wrong{};
    {
        std::vector<std::jthread> readers;
        for (u32 id = 0; id < 8; ++id) {
            readers.emplace_back([&, id] {
                std::mt19937_64 rng{id};
                std::vector<u8> out(1U << 20);
                for (u32 i = 0; i < 100; ++i) {
                    const std::size_t offset = rng() % temp.content.size();
                    const std::size_t length = 1 + rng() % out.size();
                    const std::size_t expected = std::min(length, temp.content.size() - offset);
                    if (file->Read(out.data(), length, offset) != expected ||
                        !std::equal(out.begin(), out.begin() + expected,
                                    temp.content.begin() + offset)) {
                        ++wrong;
                    }
                }
            });
        }
    }
    REQUIRE(wrong == 0);
}

TEST_CASE("Only files that allow it are read in parallel", "[vfs][vfs-real]") {
    const TempFile large{16U << 20};
    const TempFile small{4096};
    FileSys::RealVfsFilesystem filesystem;
    const auto writable = filesystem.OpenFile(small.path.string(), FileSys::OpenMode::ReadWrite);
    REQUIRE_FALSE(writable->SupportsConcurrentReads());
    {
        FileSys::RealVfsFilesystem other;
        REQUIRE_FALSE(other.OpenFile(large.path.string(), FileSys::OpenMode::ReadWrite)
                          ->SupportsConcurrentReads());
        REQUIRE_FALSE(other.OpenFile(small.path.string(), FileSys::OpenMode::Read)
                          ->SupportsConcurrentReads());
    }

    const auto file = filesystem.OpenFile(large.path.string(), FileSys::OpenMode::Read);
    const auto part = std::make_shared<FileSys::OffsetVfsFile>(file, 4096, 4096);
    const auto memory = std::make_shared<FileSys::VectorVfsFile>(std::vector<u8>(4096));
    const auto serial = std::make_shared<SerialFile>(std::vector<u8>(4096));
    REQUIRE(part->SupportsConcurrentReads());
    REQUIRE(FileSys::ConcatenatedVfsFile::MakeConcatenatedFile("a", {part, memory})
                ->SupportsConcurrentReads());
    REQUIRE_FALSE(FileSys::ConcatenatedVfsFile::MakeConcatenatedFile("b", {part, serial})
                      ->SupportsConcurrentReads());
}

TEST_CASE("Large reads are split only as far as the drive needs", "[vfs][vfs-real]") {
    using namespace std::chrono_literals;
    std::size_t part = FileSys::MinimumReadPart;
    REQUIRE(FileSys::NextReadPart(part, 6ms) == part);
    REQUIRE(FileSys::NextReadPart(part, 50ms) == part);
    for (u32 i = 0; i < 10; ++i) {
        part = FileSys::NextReadPart(part, 100us);
    }
    REQUIRE(part == FileSys::MaximumReadPart);
    REQUIRE(FileSys::NextReadPart(part, 20ms) == part / 2);
}
