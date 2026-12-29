// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <openssl/evp.h>
#include <zstd.h>

#include "common/zstd_compression.h"
#include "core/file_sys/nup_container.h"
#include "core/file_sys/vfs/vfs_vector.h"
#include "core/file_sys/zstd_seek.h"

namespace {

namespace fs = std::filesystem;
using FileSys::NupContainer;

struct TempDir {
    fs::path path = fs::temp_directory_path() /
                    ("nup-read-test-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TempDir() {
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void Put(std::vector<u8>& bytes, std::size_t offset, u64 value, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
        bytes[offset + i] = static_cast<u8>(value >> (8 * i));
    }
}

std::vector<u8> Content(std::size_t size, u64 seed) {
    std::vector<u8> out(size);
    std::mt19937_64 rng{seed};
    std::size_t pos = 0;
    while (pos < size) {
        const u64 r = rng();
        const std::size_t length = std::min<std::size_t>(8 + (r & 127), size - pos);
        if (pos > 1024 && (r >> 8) % 3 != 0) {
            const std::size_t back = 1 + (r >> 16) % std::min<std::size_t>(pos, 256 * 1024);
            for (std::size_t i = 0; i < length; ++i) {
                out[pos + i] = out[pos - back + i];
            }
        } else {
            for (std::size_t i = 0; i < length; ++i) {
                const u64 x = rng();
                out[pos + i] = static_cast<u8>(x & (x >> 8));
            }
        }
        pos += length;
    }
    return out;
}

std::vector<u8> Zstd(std::span<const u8> data) {
    return Common::Compression::CompressDataZSTD(data.data(), data.size(), 3);
}

struct Member {
    std::vector<u8> extent;
    u64 size;
    u8 codec;
    std::string name{};
    std::array<u8, 32> sha256{};
};

Member ZstdMember(const std::vector<u8>& content) {
    return {Zstd(content), content.size(), 1};
}

std::vector<u8> BuildNup(const std::vector<Member>& members) {
    constexpr std::size_t TocOffset = 0x80;
    const std::size_t files_at = 0x30 + 0x40 + 0x18;
    const std::size_t children_at = files_at + members.size() * 0x50;
    const std::size_t pool_at = children_at + members.size() * 4;
    std::string pool;
    for (const auto& member : members) {
        pool += member.name;
    }
    const std::size_t toc_size = pool_at + pool.size();
    const std::size_t blob_offset = (TocOffset + toc_size + 15) & ~std::size_t{15};
    std::vector<u8> bytes(blob_offset);
    std::vector<u64> extent_offsets;
    for (const auto& member : members) {
        bytes.resize((bytes.size() + 15) & ~std::size_t{15});
        extent_offsets.push_back(bytes.size());
        bytes.insert(bytes.end(), member.extent.begin(), member.extent.end());
    }

    std::copy(NupContainer::HeaderMagic.begin(), NupContainer::HeaderMagic.end(), bytes.begin());
    Put(bytes, 0x04, 0x80, 2);
    Put(bytes, 0x08, TocOffset, 8);
    Put(bytes, 0x10, toc_size, 8);
    Put(bytes, 0x38, blob_offset, 8);
    Put(bytes, 0x40, bytes.size(), 8);
    Put(bytes, 0x48, 1, 4);
    const std::size_t toc = TocOffset;
    Put(bytes, toc + 0x00, 0x01434F54, 4);
    Put(bytes, toc + 0x04, 1, 4);
    Put(bytes, toc + 0x08, 1, 8);
    Put(bytes, toc + 0x10, members.size(), 8);
    Put(bytes, toc + 0x18, pool_at, 8);
    Put(bytes, toc + 0x20, pool.size(), 8);
    std::copy(pool.begin(), pool.end(), bytes.begin() + toc + pool_at);
    Put(bytes, toc + 0x30 + 0x0C, 0xFFFFFFFF, 4);
    Put(bytes, toc + 0x30 + 0x40 + 0x0C, members.size(), 4);
    std::size_t name_offset = 0;
    for (std::size_t i = 0; i < members.size(); ++i) {
        const std::size_t record = toc + files_at + i * 0x50;
        Put(bytes, record + 0x00, name_offset, 4);
        Put(bytes, record + 0x04, members[i].name.size(), 4);
        name_offset += members[i].name.size();
        Put(bytes, record + 0x08, members[i].size, 8);
        Put(bytes, record + 0x10, extent_offsets[i], 8);
        Put(bytes, record + 0x18, members[i].extent.size(), 8);
        std::copy(members[i].sha256.begin(), members[i].sha256.end(),
                  bytes.begin() + static_cast<std::ptrdiff_t>(record + 0x20));
        bytes[record + 0x40] = members[i].codec;
        Put(bytes, toc + children_at + i * 4, 1 + i, 4);
    }
    unsigned int length{};
    EVP_Digest(bytes.data() + toc, toc_size, bytes.data() + 0x18, &length, EVP_sha256(), nullptr);
    return bytes;
}

FileSys::VirtualFile Backing(std::vector<u8> bytes) {
    return std::make_shared<FileSys::VectorVfsFile>(std::move(bytes));
}

class FailingFile final : public FileSys::VectorVfsFile {
public:
    using VectorVfsFile::VectorVfsFile;

    std::size_t Read(u8* data, std::size_t length, std::size_t offset) const override {
        if (failures != 0) {
            --failures;
            return 0;
        }
        return VectorVfsFile::Read(data, length, offset);
    }

    mutable std::atomic<int> failures{0};
};

class GatedFile final : public FileSys::VectorVfsFile {
public:
    using VectorVfsFile::VectorVfsFile;

    std::size_t Read(u8* data, std::size_t length, std::size_t offset) const override {
        for (u64 end = limit; offset + length > end; end = limit) {
            limit.wait(end);
        }
        total += length;
        return VectorVfsFile::Read(data, length, offset);
    }

    void Open(u64 end) {
        limit = end;
        limit.notify_all();
    }

    std::atomic<u64> limit{~u64{}};
    mutable std::atomic<u64> total{};
};

[[maybe_unused]] bool ReadMatches(const FileSys::VirtualFile& file, const std::vector<u8>& content,
                 std::size_t offset, std::size_t length) {
    std::vector<u8> buffer(length);
    const std::size_t expected =
        std::min(length, content.size() - std::min(offset, content.size()));
    return file->Read(buffer.data(), length, offset) == expected &&
           std::equal(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(expected),
                      content.begin() + static_cast<std::ptrdiff_t>(offset));
}

[[maybe_unused]] std::size_t DirectoryBytes(const fs::path& dir) {
    std::size_t total = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        std::ifstream stream{entry.path(), std::ios::binary | std::ios::ate};
        total += static_cast<std::size_t>(stream.tellg());
    }
    return total;
}

std::vector<u8> Stream(std::span<const u8> data, int level, int window_log, std::size_t piece) {
    ZSTD_CCtx* const context = ZSTD_createCCtx();
    ZSTD_CCtx_setParameter(context, ZSTD_c_compressionLevel, level);
    if (window_log != 0) {
        ZSTD_CCtx_setParameter(context, ZSTD_c_windowLog, window_log);
    }
    ZSTD_CCtx_setPledgedSrcSize(context, data.size());
    std::vector<u8> out(ZSTD_compressBound(data.size()) + 1024 + data.size() / 64);
    ZSTD_outBuffer output{out.data(), out.size(), 0};
    std::size_t at = 0;
    std::size_t left = 1;
    while (left != 0) {
        const std::size_t length = std::min(piece, data.size() - at);
        ZSTD_inBuffer input{data.data() + at, length, 0};
        const bool end = at + length == data.size();
        left = ZSTD_compressStream2(context, &output, &input, end ? ZSTD_e_end : ZSTD_e_continue);
        REQUIRE(!ZSTD_isError(left));
        at += input.pos;
        left = end ? left : 1;
    }
    ZSTD_freeCCtx(context);
    out.resize(output.pos);
    return out;
}

std::vector<u8> Mixed(std::size_t size, u64 seed) {
    std::mt19937_64 rng{seed};
    std::vector<u8> out;
    while (out.size() < size) {
        const std::size_t length = 1 + rng() % (300 * 1024);
        switch (rng() % 5) {
        case 0:
            out.insert(out.end(), length, static_cast<u8>(rng()));
            break;
        case 1: {
            const auto part = Content(length, rng());
            out.insert(out.end(), part.begin(), part.end());
            break;
        }
        case 2:
            for (std::size_t i = 0; i < length / 8; ++i) {
                const std::string text = std::to_string(rng() % 5000) + " entry\n";
                out.insert(out.end(), text.begin(), text.end());
            }
            break;
        default:
            for (std::size_t i = 0; i < length; ++i) {
                out.push_back(static_cast<u8>(rng() >> 24));
            }
        }
    }
    out.resize(size);
    return out;
}

FileSys::ZstdSeekReader::ReadFn MemoryReader(const std::vector<u8>& data) {
    return [&data](u64 position, std::span<u8> out) {
        if (position + out.size() > data.size()) {
            return false;
        }
        std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(position), out.size(), out.begin());
        return true;
    };
}

bool SeekReadsMatch(FileSys::ZstdSeekReader& reader, const std::vector<u8>& content, u64 seed,
                    int count) {
    std::mt19937_64 rng{seed};
    std::vector<u8> buffer;
    for (int i = 0; i < count; ++i) {
        const std::size_t offset = rng() % content.size();
        const std::size_t length =
            std::min<std::size_t>(1 + rng() % (i % 8 == 0 ? 700000 : 5000), content.size() - offset);
        buffer.assign(length, 0);
        const auto read = reader.Read(offset, buffer);
        if (!read || *read != length ||
            !std::equal(buffer.begin(), buffer.end(),
                        content.begin() + static_cast<std::ptrdiff_t>(offset))) {
            return false;
        }
    }
    return true;
}

}

TEST_CASE("A zstd stream is read at random positions without unpacking it", "[nup][nup-read]") {
    using FileSys::ZstdSeekReader;
    const std::array levels{-5, 1, 3, 9, 19};
    const std::array windows{0, 17, 21, 0, 18};
    for (std::size_t round = 0; round < 20; ++round) {
        const auto content = Mixed(1 + (round * 977777) % 5000000, round + 1);
        const auto stored = Stream(content, levels[round % 5], windows[(round / 5 + round) % 5],
                                   round % 2 == 0 ? content.size() : 100000 + round * 7919);
        INFO("round " << round);
        ZstdSeekReader reader{MemoryReader(stored), stored.size(), content.size(),
                              round % 3 == 0 ? std::size_t{1} << 20 : std::size_t{64} << 20};
        REQUIRE(reader.BuildIndex({}, 1 + round % 4, false) == ZstdSeekReader::State::Ready);
        REQUIRE(reader.IndexedBytes() == content.size());
        REQUIRE(SeekReadsMatch(reader, content, round, 60));
        std::vector<u8> all(content.size() + 10);
        REQUIRE(reader.Read(0, all) == content.size());
        all.resize(content.size());
        REQUIRE(all == content);

        const auto index = reader.SaveIndex();
        ZstdSeekReader loaded{MemoryReader(stored), stored.size(), content.size()};
        REQUIRE(loaded.LoadIndex(index));
        REQUIRE(SeekReadsMatch(loaded, content, round + 100, 30));
        ZstdSeekReader other{MemoryReader(stored), stored.size(), content.size() + 1};
        REQUIRE(!other.LoadIndex(index));
        auto damaged = index;
        damaged[damaged.size() / 2] ^= 0x10;
        ZstdSeekReader refused{MemoryReader(stored), stored.size(), content.size()};
        REQUIRE(!refused.LoadIndex(damaged));
    }
}

TEST_CASE("Damaged zstd data is refused by random access", "[nup][nup-read]") {
    using FileSys::ZstdSeekReader;
    const auto content = Mixed(1500000, 77);
    const auto stored = Stream(content, 3, 0, content.size());
    std::mt19937_64 rng{5};
    for (int round = 0; round < 200; ++round) {
        auto damaged = stored;
        for (int i = 0; i < 4; ++i) {
            damaged[rng() % damaged.size()] = static_cast<u8>(rng());
        }
        if (round % 10 == 0) {
            damaged.resize(rng() % damaged.size());
        }
        ZstdSeekReader reader{MemoryReader(damaged), damaged.size(), content.size()};
        const auto state = reader.BuildIndex({}, 2, false);
        std::vector<u8> all(content.size());
        const auto read = reader.Read(0, all);
        REQUIRE((state == ZstdSeekReader::State::Ready || !read));
    }
}

TEST_CASE("Reads of a zstd stream wait for the index and end when cancelled", "[nup][nup-read]") {
    using FileSys::ZstdSeekReader;
    const auto content = Mixed(3000000, 9);
    const auto stored = Stream(content, 3, 0, content.size());
    ZstdSeekReader reader{MemoryReader(stored), stored.size(), content.size()};
    std::vector<u8> tail(1000);
    std::optional<std::size_t> read;
    std::thread waiting{[&] { read = reader.Read(content.size() - 1000, tail); }};
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
    REQUIRE(reader.BuildIndex({}, 2, false) == ZstdSeekReader::State::Ready);
    waiting.join();
    REQUIRE(read == std::size_t{1000});
    REQUIRE(std::equal(tail.begin(), tail.end(), content.end() - 1000));

    ZstdSeekReader stopped{MemoryReader(stored), stored.size(), content.size()};
    std::optional<std::size_t> none{1};
    std::thread cancelled{[&] { none = stopped.Read(0, tail); }};
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
    stopped.Cancel();
    cancelled.join();
    REQUIRE(!none);
}

TEST_CASE("The end of a large zstd stream is found without visiting every block",
          "[nup][nup-read]") {
    using FileSys::ZstdSeekReader;
    constexpr u64 HeaderBytes = 13;
    constexpr u64 BlockBytes = 128 * 1024;
    constexpr u64 Stride = BlockBytes + 3;
    constexpr u64 Blocks = 8192;
    constexpr u64 Size = Blocks * BlockBytes;
    constexpr u64 Extent = HeaderBytes + Blocks * Stride;
    const auto content = [](u64 offset) {
        return static_cast<u8>((offset * 0x9E3779B97F4A7C15ULL) >> 56);
    };
    std::array<u8, HeaderBytes> header{0x28, 0xb5, 0x2f, 0xfd, 0xe0};
    for (u32 i = 0; i < 8; ++i) {
        header[5 + i] = static_cast<u8>(Size >> (8 * i));
    }
    std::atomic<u64> bytes_read{0};
    const auto read = [&](u64 position, std::span<u8> out) {
        if (position + out.size() > Extent) {
            return false;
        }
        bytes_read += out.size();
        for (auto& byte : out) {
            const u64 at = position++;
            if (at < HeaderBytes) {
                byte = header[at];
                continue;
            }
            const u64 block = (at - HeaderBytes) / Stride;
            const u64 inside = (at - HeaderBytes) % Stride;
            const u64 word = (BlockBytes << 3) | (block + 1 == Blocks ? 1 : 0);
            byte = inside < 3 ? static_cast<u8>(word >> (8 * inside))
                              : content(block * BlockBytes + inside - 3);
        }
        return true;
    };
    const auto matches = [&](ZstdSeekReader& reader, u64 offset, std::size_t length) {
        std::vector<u8> out(length);
        const auto count = reader.Read(offset, out);
        if (count != length) {
            return false;
        }
        for (std::size_t i = 0; i < length; ++i) {
            if (out[i] != content(offset + i)) {
                return false;
            }
        }
        return true;
    };

    ZstdSeekReader reader{read, Extent, Size};
    std::atomic<bool> tail_matches{false};
    std::jthread waiting{[&] { tail_matches = matches(reader, Size - 5000, 5000); }};
    std::this_thread::sleep_for(std::chrono::milliseconds{200});
    REQUIRE(reader.BuildIndex({}, 2) == ZstdSeekReader::State::Ready);
    waiting.join();
    CHECK(tail_matches);
    CHECK(reader.GetStats().blocks == Blocks);
    CHECK(bytes_read < Blocks * 1024);
    CHECK(matches(reader, 0, 100'000));
    CHECK(matches(reader, Size / 2 - 1000, 2'000'000));

    ZstdSeekReader loaded{read, Extent, Size};
    REQUIRE(loaded.LoadIndex(reader.SaveIndex()));
    CHECK(matches(loaded, Size / 3, 500'000));
}

TEST_CASE("Blocks that cross the usual borders of a large zstd stream are read correctly",
          "[nup][nup-read]") {
    using FileSys::ZstdSeekReader;
    constexpr u64 HeaderBytes = 13;
    constexpr u64 BlockBytes = 128 * 1024;
    constexpr u32 Chunks = 8192;
    constexpr u64 Size = Chunks * BlockBytes;
    struct Part {
        u64 position;
        u64 output;
        u32 size;
    };
    std::vector<Part> parts;
    std::vector<u32> crossed;
    u64 extent = HeaderBytes;
    u64 output = 0;
    const auto add = [&](std::initializer_list<u32> sizes) {
        for (const u32 size : sizes) {
            parts.push_back({extent, output, size});
            extent += 3 + size;
            output += size;
        }
    };
    for (u32 chunk = 0; chunk < Chunks;) {
        const u32 pairs = chunk % 97 != 50 ? 0 : chunk % 2 == 0 ? 1 : 2;
        for (u32 i = 0; i < pairs; ++i) {
            crossed.push_back(chunk);
            add({122880, 16384, 114688, 8192});
            chunk += 2;
        }
        add({122880, 8192});
        ++chunk;
    }
    REQUIRE(output == Size);
    std::array<u8, HeaderBytes> header{0x28, 0xb5, 0x2f, 0xfd, 0xe0};
    for (u32 i = 0; i < 8; ++i) {
        header[5 + i] = static_cast<u8>(Size >> (8 * i));
    }
    const auto content = [](u64 offset) {
        return static_cast<u8>((offset * 0x9E3779B97F4A7C15ULL) >> 56);
    };
    const auto read = [&](u64 position, std::span<u8> out) {
        if (position + out.size() > extent) {
            return false;
        }
        auto part = std::ranges::upper_bound(parts, position, {}, &Part::position);
        part -= part != parts.begin() ? 1 : 0;
        for (auto& byte : out) {
            const u64 at = position++;
            if (at < HeaderBytes) {
                byte = header[at];
                continue;
            }
            while (at >= part->position + 3 + part->size) {
                ++part;
            }
            const u64 inside = at - part->position;
            const u64 word = (part->size << 3) | (part + 1 == parts.end() ? 1 : 0);
            byte = inside < 3 ? static_cast<u8>(word >> (8 * inside))
                              : content(part->output + inside - 3);
        }
        return true;
    };
    const auto matches = [&](ZstdSeekReader& reader, u64 offset, std::size_t length) {
        std::vector<u8> out(length);
        if (reader.Read(offset, out) != length) {
            return false;
        }
        for (std::size_t i = 0; i < length; ++i) {
            if (out[i] != content(offset + i)) {
                return false;
            }
        }
        return true;
    };

    ZstdSeekReader reader{read, extent, Size};
    std::atomic<bool> tail_matches{false};
    std::jthread waiting{[&] { tail_matches = matches(reader, Size - 5000, 5000); }};
    std::this_thread::sleep_for(std::chrono::milliseconds{200});
    REQUIRE(reader.BuildIndex({}, 2) == ZstdSeekReader::State::Ready);
    waiting.join();
    CHECK(tail_matches);
    REQUIRE(reader.GetStats().blocks < Chunks + Chunks / 2);

    const auto index = reader.SaveIndex();
    ZstdSeekReader forward{read, extent, Size};
    ZstdSeekReader backward{read, extent, Size};
    ZstdSeekReader merged{read, extent, Size};
    REQUIRE(forward.LoadIndex(index));
    REQUIRE(backward.LoadIndex(index));
    REQUIRE(merged.LoadIndex(index));
    bool all_match = true;
    for (const u32 chunk : crossed) {
        for (u32 i = 0; i < 3; ++i) {
            all_match &= matches(forward, (chunk + i) * BlockBytes + 100, 3000);
        }
        all_match &= matches(merged, (chunk - 1) * BlockBytes + 500, 4 * BlockBytes);
    }
    for (auto chunk = crossed.rbegin(); chunk != crossed.rend(); ++chunk) {
        for (u32 i = 3; i-- > 0;) {
            all_match &= matches(backward, (*chunk + i) * BlockBytes + 121000, 3000);
        }
    }
    CHECK(all_match);
}

TEST_CASE("NUP unpacks a zstd member when reading it in place fails", "[nup][nup-read]") {
    const std::vector<u8> content = Mixed(12000000, 22);
    const Member member{Stream(content, 3, 21, content.size()), content.size(), 1, "Model.bin"};
    const auto backing = std::make_shared<FailingFile>(BuildNup({member}));
    TempDir t;
    NupContainer nup{backing, std::size_t{4} << 20, t.path};
    nup.KeepUnpackedFiles();
    REQUIRE(nup.GetStatus() == Loader::ResultStatus::Success);
    const auto file = nup.GetRomFSDir(0)->GetFile("Model.bin");
    REQUIRE(ReadMatches(file, content, 11000000, 1000));
    const auto has_index = [&] {
        return std::ranges::any_of(fs::directory_iterator{t.path}, [](const auto& entry) {
            return entry.path().extension() == ".index";
        });
    };
    for (u32 i = 0; i < 500 && !has_index(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    REQUIRE(has_index());
    backing->failures = 1;
    REQUIRE(ReadMatches(file, content, 7000000, 500000));
    REQUIRE(backing->failures == 0);
    backing->failures = 2;
    REQUIRE(ReadMatches(file, content, 3000000, 500000));
    REQUIRE(backing->failures == 0);
    REQUIRE(ReadMatches(file, content, 11000000, 700000));
    REQUIRE_FALSE(has_index());
}

TEST_CASE("NUP serves the start of a cached member while the rest is still being read",
          "[nup][nup-read]") {
    const std::vector<u8> content = Mixed(24000000, 23);
    const Member member{Stream(content, 3, 21, content.size()), content.size(), 1, "Model.bin"};
    const auto backing = std::make_shared<GatedFile>(BuildNup({member}));
    TempDir t;
    NupContainer nup{backing, std::size_t{64} << 20, t.path};
    REQUIRE(nup.GetStatus() == Loader::ResultStatus::Success);
    const auto file = nup.GetRomFSDir(0)->GetFile("Model.bin");
    backing->total = 0;
    backing->Open(member.extent.size() / 2);
    CHECK(ReadMatches(file, content, 3000000, 20000));
    std::atomic<u32> matched{};
    {
        std::vector<std::jthread> readers;
        for (std::size_t i = 0; i < 4; ++i) {
            readers.emplace_back([&, i] {
                matched += ReadMatches(file, content, content.size() - 100000 * (i + 1), 5000);
            });
        }
        CHECK(ReadMatches(file, content, 2500000, 700000));
        CHECK(matched == 0);
        backing->Open(~u64{});
    }
    CHECK(matched == 4);
    CHECK(ReadMatches(file, content, 0, content.size()));
    CHECK(backing->total == member.extent.size());
    CHECK(fs::is_empty(t.path));
}

TEST_CASE("NUP reads a cached member again after a failed read", "[nup][nup-read]") {
    const std::vector<u8> content = Mixed(8000000, 24);
    const Member member{Stream(content, 3, 21, content.size()), content.size(), 1, "Model.bin"};
    const auto backing = std::make_shared<FailingFile>(BuildNup({member}));
    TempDir t;
    NupContainer nup{backing, std::size_t{64} << 20, t.path};
    REQUIRE(nup.GetStatus() == Loader::ResultStatus::Success);
    const auto file = nup.GetRomFSDir(0)->GetFile("Model.bin");
    backing->failures = 1;
    std::vector<u8> out(1000);
    CHECK(file->Read(out.data(), out.size(), 7000000) == 0);
    CHECK(ReadMatches(file, content, 7000000, 1000));
    CHECK(ReadMatches(file, content, 0, content.size()));
}

TEST_CASE("NUP reads a large zstd member in place and keeps only its index", "[nup][nup-read]") {
    std::vector<u8> content = Mixed(12000000, 21);
    Member member{Stream(content, 3, 21, content.size()), content.size(), 1, "Model.bin"};
    EVP_Digest(content.data(), content.size(), member.sha256.data(), nullptr, EVP_sha256(),
               nullptr);
    const auto bytes = BuildNup({member});
    TempDir t;
    const auto count = [&](std::string_view suffix) {
        return std::ranges::count_if(fs::directory_iterator{t.path}, [&](const auto& entry) {
            return entry.path().filename().string().ends_with(suffix);
        });
    };
    for (int run = 0; run < 2; ++run) {
        NupContainer nup{Backing(bytes), std::size_t{4} << 20, t.path};
        nup.KeepUnpackedFiles();
        REQUIRE(nup.GetStatus() == Loader::ResultStatus::Success);
        const auto file = nup.GetRomFSDir(0)->GetFile("Model.bin");
        REQUIRE(ReadMatches(file, content, 11000000, 700000));
        REQUIRE(ReadMatches(file, content, 5, 100000));
        REQUIRE(ReadMatches(file, content, content.size() - 10, 100));
        REQUIRE(count(".unpacked") == 0);
    }
    REQUIRE(count(".index") == 1);
    REQUIRE(count(".tmp") == 0);
    REQUIRE(DirectoryBytes(t.path) < 100000);
}

TEST_CASE("NUP unpacks only the start of a member when only its start is read",
          "[nup][nup-read]") {
    const auto content = Content(6000000, 41);
    const auto extent = Stream(content, 3, 0, content.size());
    for (const std::size_t cap : {std::size_t{4} << 20, std::size_t{64} << 20}) {
        auto damaged = extent;
        std::fill(damaged.end() - static_cast<std::ptrdiff_t>(damaged.size() / 2), damaged.end(),
                  u8{0xFF});
        const std::vector<Member> members{{damaged, content.size(), 1, "Header.pak"},
                                          {extent, content.size(), 1, "Whole.pak"}};
        TempDir t;
        NupContainer nup{Backing(BuildNup(members)), cap, t.path};
        const auto header = nup.GetRomFSDir(0)->GetFile("Header.pak");
        REQUIRE(ReadMatches(header, content, 0, 128 * 1024));
        REQUIRE(ReadMatches(header, content, 1000, 200000));
        REQUIRE(ReadMatches(header, content, 1024 * 1024 - 10, 10));
        REQUIRE(ReadMatches(header, content, 3, 7));
        REQUIRE(fs::is_empty(t.path));
        const auto whole = nup.GetRomFSDir(0)->GetFile("Whole.pak");
        for (const std::size_t offset : {0, 1024 * 1024 - 5, 5000000, 0, 131072, 5999990}) {
            REQUIRE(ReadMatches(whole, content, offset, 131072));
        }
    }
}

TEST_CASE("NUP unpacks a densely compressed member while it is being read", "[nup][nup-read]") {
    const auto content = Content(48 * 1024 * 1024, 31);
    Member member{Stream(content, 1, 0, content.size()), content.size(), 1, "Model.bin"};
    EVP_Digest(content.data(), content.size(), member.sha256.data(), nullptr, EVP_sha256(),
               nullptr);
    REQUIRE(member.extent.size() > (std::size_t{18} << 20));
    const auto bytes = BuildNup({member});
    TempDir t;
    {
        NupContainer nup{Backing(bytes), std::size_t{4} << 20, t.path};
        nup.KeepUnpackedFiles();
        const auto file = nup.GetRomFSDir(0)->GetFile("Model.bin");
        REQUIRE(ReadMatches(file, content, 100, 5000));
        std::vector<std::thread> readers;
        std::atomic<int> good{0};
        for (std::size_t i = 0; i < 4; ++i) {
            readers.emplace_back([&, i] {
                good += ReadMatches(file, content, content.size() - 100000 * (i + 1), 90000);
            });
        }
        for (auto& reader : readers) {
            reader.join();
        }
        REQUIRE(good == 4);
    }
    REQUIRE(fs::exists(t.path));
    REQUIRE(DirectoryBytes(t.path) % content.size() == 0);
    {
        NupContainer nup{Backing(bytes), std::size_t{4} << 20, t.path};
        const auto file = nup.GetRomFSDir(0)->GetFile("Model.bin");
        nup.CancelReads();
        std::vector<u8> buffer(100);
        REQUIRE(file->Read(buffer.data(), buffer.size(), 40000000) == 0);
    }
}

TEST_CASE("NUP serves a sound sibling in place of a .zs member with no zstd header",
          "[nup][nup-read]") {
    const auto zstd_file = [](u64 seed) { return Zstd(Content(200 * 1024, seed)); };
    auto damaged = zstd_file(1);
    std::fill_n(damaged.begin(), 12288, u8{0});
    const auto stand_in = zstd_file(2);
    const auto other_prefix = zstd_file(3);
    const auto other_kind = zstd_file(4);
    auto lonely = zstd_file(5);
    std::fill_n(lonely.begin(), 12288, u8{0});
    const std::vector<u8> zeros(4096, 0);
    Member unreadable = ZstdMember(zstd_file(6));
    std::fill_n(unreadable.extent.begin(), 8, u8{0xA5});

    const auto named = [](Member member, std::string name) {
        member.name = std::move(name);
        return member;
    };
    const std::vector<Member> members{
        named(ZstdMember(damaged), "Rock_WaterTemple_Gate_M_01_Nrm.bntx.zs"),
        named(ZstdMember(stand_in), "Rock_WaterTemple_Gate_P_01_Nrm.bntx.zs"),
        named({other_prefix, other_prefix.size(), 0}, "Rock_WaterTemple_Wall_A_01_Nrm.bntx.zs"),
        named(ZstdMember(other_kind), "Rock_WaterTemple_Gate_M_01_Alb.bntx.zs"),
        named(ZstdMember(lonely), "Lonely_Mask.bntx.zs"),
        named(unreadable, "Broken_A_01_Nrm.bntx.zs"),
        named(ZstdMember(zeros), "Model.bfres"),
    };
    TempDir t;
    NupContainer nup{Backing(BuildNup(members)), std::size_t{64} << 20, t.path};
    REQUIRE(nup.GetStatus() == Loader::ResultStatus::Success);
    const auto dir = nup.GetRomFSDir(0);
    REQUIRE(dir != nullptr);
    REQUIRE(dir->GetFiles().size() == members.size());
    const auto read = [&](std::string_view name) {
        const auto file = dir->GetFile(name);
        REQUIRE(file != nullptr);
        REQUIRE(file->GetName() == name);
        return file->ReadAllBytes();
    };

    REQUIRE(read("Rock_WaterTemple_Gate_M_01_Nrm.bntx.zs") == stand_in);
    REQUIRE(read("Rock_WaterTemple_Gate_P_01_Nrm.bntx.zs") == stand_in);
    REQUIRE(read("Rock_WaterTemple_Wall_A_01_Nrm.bntx.zs") == other_prefix);
    REQUIRE(read("Rock_WaterTemple_Gate_M_01_Alb.bntx.zs") == other_kind);
    REQUIRE(read("Lonely_Mask.bntx.zs") == lonely);
    REQUIRE(read("Broken_A_01_Nrm.bntx.zs").empty());
    REQUIRE(read("Model.bfres") == zeros);

    const auto package = nup.GetPackageDir(0);
    REQUIRE(package != nullptr);
    REQUIRE(package->GetFile("Rock_WaterTemple_Gate_M_01_Nrm.bntx.zs")->ReadAllBytes() == damaged);
}
