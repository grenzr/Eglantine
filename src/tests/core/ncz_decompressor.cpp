// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <zstd.h>

#include "core/crypto/aes_util.h"
#include "core/crypto/key_manager.h"
#include "core/crypto/ncz_decompressor.h"
#include "core/file_sys/vfs/vfs_vector.h"

namespace {

constexpr std::size_t HeaderSize = 0x4000;
constexpr std::size_t Section = HeaderSize + 16;
constexpr std::size_t BlockHeader = Section + 0x40;
constexpr std::size_t BlockSize = 0x4000;
constexpr std::size_t Payload = BlockHeader + 0x18 + 2 * sizeof(u32);

void Put(std::vector<u8>& bytes, std::size_t offset, u64 value, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
        bytes[offset + i] = static_cast<u8>(value >> (8 * i));
    }
}

std::vector<u8> MakeBlockArchive() {
    std::vector<u8> bytes(Payload + 2 * BlockSize);
    std::copy_n("NCZSECTN", 8, bytes.begin() + HeaderSize);
    Put(bytes, HeaderSize + 8, 1, 8);
    Put(bytes, Section, HeaderSize, 8);
    Put(bytes, Section + 8, 2 * BlockSize, 8);
    std::copy_n("NCZBLOCK", 8, bytes.begin() + BlockHeader);
    bytes[BlockHeader + 11] = 14;
    Put(bytes, BlockHeader + 12, 2, 4);
    Put(bytes, BlockHeader + 16, 2 * BlockSize, 8);
    Put(bytes, BlockHeader + 0x18, BlockSize, 4);
    Put(bytes, BlockHeader + 0x1c, BlockSize, 4);
    std::fill_n(bytes.begin() + Payload, BlockSize, 0x35);
    std::fill_n(bytes.begin() + Payload + BlockSize, BlockSize, 0xa2);
    return bytes;
}

class ShortBlockFile : public FileSys::VectorVfsFile {
public:
    using VectorVfsFile::VectorVfsFile;

    std::size_t Read(u8* output, std::size_t length, std::size_t offset) const override {
        if (offset == Payload + BlockSize) {
            length = std::min<std::size_t>(length, 8);
        }
        return VectorVfsFile::Read(output, length, offset);
    }
};

}

TEST_CASE("NCZ validates block metadata before opening an archive", "[ncz]") {
    auto bytes = MakeBlockArchive();
    SECTION("Block exponent outside the supported range") {
        bytes[BlockHeader + 11] = 255;
    }
    SECTION("Block table extends past the end of the file") {
        bytes.resize(Payload - 1);
    }
    SECTION("Block payload extends past the end of the file") {
        bytes.pop_back();
    }
    SECTION("A section extent overflows signed arithmetic") {
        Put(bytes, Section, 0x7fff'ffff'ffff'ffffULL, 8);
    }
    const auto source = std::make_shared<FileSys::VectorVfsFile>(std::move(bytes));
    REQUIRE_FALSE(Core::Crypto::IsBlockCompressedNCZ(source));
    REQUIRE_FALSE(Core::Crypto::DecompressNCZ(source, "bad.ncz"));
}

TEST_CASE("NCZ reloads cached data after a short read overwrites the block buffer", "[ncz]") {
    const auto source = std::make_shared<ShortBlockFile>(MakeBlockArchive());
    const auto file = Core::Crypto::DecompressNCZ(source, "short.ncz");
    REQUIRE(file);
    const std::vector<u8> expected(8, 0x35);
    REQUIRE(file->ReadBytes(8, HeaderSize) == expected);
    REQUIRE(file->ReadBytes(8, HeaderSize + BlockSize).empty());
    REQUIRE(file->ReadBytes(8, HeaderSize) == expected);
}

TEST_CASE("NCZ decodes compressed blocks and encrypts CTR sections again", "[ncz]") {
    auto bytes = MakeBlockArchive();
    const Core::Crypto::Key128 key{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    Put(bytes, Section + 16, 3, 8);
    std::copy(key.begin(), key.end(), bytes.begin() + Section + 32);

    const std::vector<u8> first(BlockSize, 0x35);
    const std::vector<u8> second(BlockSize, 0xa2);
    std::size_t at = Payload;
    for (std::size_t block = 0; block < 2; ++block) {
        const auto& plain = block == 0 ? first : second;
        std::vector<u8> packed(ZSTD_compressBound(BlockSize));
        const std::size_t length =
            ZSTD_compress(packed.data(), packed.size(), plain.data(), plain.size(), 3);
        REQUIRE_FALSE(ZSTD_isError(length));
        Put(bytes, BlockHeader + 0x18 + block * 4, length, 4);
        std::copy_n(packed.begin(), length, bytes.begin() + at);
        at += length;
    }
    bytes.resize(at);

    const auto file = Core::Crypto::DecompressNCZ(
        std::make_shared<FileSys::VectorVfsFile>(std::move(bytes)), "packed.ncz");
    REQUIRE(file);
    auto read = file->ReadBytes(2 * BlockSize, HeaderSize);
    REQUIRE(read.size() == 2 * BlockSize);

    Core::Crypto::AESCipher<Core::Crypto::Key128> cipher(key, Core::Crypto::Mode::CTR);
    Core::Crypto::Key128 counter{};
    counter[14] = static_cast<u8>((HeaderSize >> 4) >> 8);
    counter[15] = static_cast<u8>(HeaderSize >> 4);
    cipher.SetIV(counter);
    cipher.Transcode(read.data(), read.size(), read.data(), Core::Crypto::Op::Decrypt);
    CHECK(std::equal(first.begin(), first.end(), read.begin()));
    CHECK(std::equal(second.begin(), second.end(), read.begin() + BlockSize));
}
