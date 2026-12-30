// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <openssl/evp.h>
#include <zstd.h>

#include "common/hex_util.h"
#include "common/zbic_compression.h"
#include "core/crypto/aes_util.h"
#include "core/crypto/key_manager.h"
#include "core/crypto/sha_util.h"
#include "core/crypto/xspe_crypto.h"

namespace {

using namespace Core::Crypto;

constexpr std::string_view Sp800Plaintext =
    "6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51"
    "30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710";

std::vector<u8> Hex(std::string_view text) {
    return Common::HexStringToVector(text, false);
}

std::vector<u8> Random(std::size_t size, u32 seed) {
    std::mt19937 engine{seed};
    std::vector<u8> out(size);
    for (auto& byte : out) {
        byte = static_cast<u8>(engine());
    }
    return out;
}

std::vector<u8> Reference(const EVP_CIPHER* cipher, const u8* key, const u8* iv,
                          const std::vector<u8>& input, bool encrypt) {
    const std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> ctx{EVP_CIPHER_CTX_new(),
                                                                             &EVP_CIPHER_CTX_free};
    REQUIRE(EVP_CipherInit_ex(ctx.get(), cipher, nullptr, key, iv, encrypt ? 1 : 0) == 1);
    EVP_CIPHER_CTX_set_padding(ctx.get(), 0);
    std::vector<u8> output(input.size());
    int written = 0;
    REQUIRE(EVP_CipherUpdate(ctx.get(), output.data(), &written, input.data(),
                             static_cast<int>(input.size())) == 1);
    REQUIRE(static_cast<std::size_t>(written) == input.size());
    return output;
}

template <std::size_t N>
std::array<u8, N> Fixed(std::string_view text) {
    const auto bytes = Hex(text);
    REQUIRE(bytes.size() == N);
    std::array<u8, N> out{};
    std::copy(bytes.begin(), bytes.end(), out.begin());
    return out;
}

}

TEST_CASE("AES matches the FIPS-197 example vectors", "[crypto]") {
    const auto plaintext = Fixed<16>("00112233445566778899aabbccddeeff");
    const auto check = [&](const auto& key, std::string_view expected) {
        AESCipher<std::remove_cvref_t<decltype(key)>> cipher(key, Mode::ECB);
        std::array<u8, 16> out{};
        cipher.Transcode(plaintext.data(), plaintext.size(), out.data(), Op::Encrypt);
        CHECK(out == Fixed<16>(expected));
        cipher.Transcode(out.data(), out.size(), out.data(), Op::Decrypt);
        CHECK(out == plaintext);
    };
    check(Fixed<16>("000102030405060708090a0b0c0d0e0f"), "69c4e0d86a7b0430d8cdb78070b4c55a");
    check(Fixed<32>("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"),
          "8ea2b7ca516745bfeafc49904b496089");
}

TEST_CASE("AES key expansion matches FIPS-197 appendix A", "[crypto]") {
    const auto key = Fixed<16>("2b7e151628aed2a6abf7158809cf4f3c");
    Xspe::AesSchedule schedule;
    Xspe::ExpandAesKey(key, schedule);
    REQUIRE(schedule.rounds == 10);
    std::array<u8, 16> last{};
    std::copy_n(schedule.encrypt.begin() + 160, last.size(), last.begin());
    CHECK(last == Fixed<16>("d014f9a8c9ee2589e13f0cc8b6630ca6"));
    std::copy_n(schedule.decrypt.begin(), last.size(), last.begin());
    CHECK(last == Fixed<16>("d014f9a8c9ee2589e13f0cc8b6630ca6"));
}

TEST_CASE("AES-CTR matches SP 800-38A F.5.1", "[crypto]") {
    AESCipher<Key128> cipher(Fixed<16>("2b7e151628aed2a6abf7158809cf4f3c"), Mode::CTR);
    cipher.SetIV(Hex("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff"));
    const auto plaintext = Hex(Sp800Plaintext);
    const auto expected = Hex("874d6191b620e3261bef6864990db6ce9806f66b7970fdff8617187bb9fffdff"
                              "5ae4df3edbd5d35e5b4f09020db03eab1e031dda2fbe03d1792170a0f3009cee");
    for (const std::size_t size : {std::size_t{64}, std::size_t{37}, std::size_t{5}}) {
        std::vector<u8> out(size);
        cipher.Transcode(plaintext.data(), size, out.data(), Op::Encrypt);
        CHECK(std::equal(out.begin(), out.end(), expected.begin()));
    }
}

TEST_CASE("AES-XTS matches IEEE 1619 vector 2", "[crypto]") {
    AESCipher<Key256> cipher(
        Fixed<32>("1111111111111111111111111111111122222222222222222222222222222222"), Mode::XTS);
    cipher.SetIV(Hex("33333333330000000000000000000000"));
    const std::vector<u8> plaintext(32, 0x44);
    std::vector<u8> out(32);
    cipher.Transcode(plaintext.data(), plaintext.size(), out.data(), Op::Encrypt);
    CHECK(out == Hex("c454185e6a16936e39334038acef838bfb186fff7480adc4289382ecd6d394f0"));
    cipher.Transcode(out.data(), out.size(), out.data(), Op::Decrypt);
    CHECK(out == plaintext);
}

TEST_CASE("Every xspe AES kernel tier the CPU runs agrees with OpenSSL", "[crypto]") {
    const auto key = Random(32, 1);
    const auto tweak_key = Random(16, 2);
    for (std::size_t tier = 0; tier < Xspe::AesTierCount(); ++tier) {
        if (!Xspe::AesTierSupported(tier)) {
            continue;
        }
        for (const std::size_t key_size : {std::size_t{16}, std::size_t{32}}) {
            Xspe::AesSchedule schedule;
            Xspe::ExpandAesKey({key.data(), key_size}, schedule);
            const bool small = key_size == 16;
            for (const std::size_t blocks : {1u, 2u, 3u, 7u, 8u, 9u, 15u, 16u, 17u, 31u, 32u, 33u,
                                             63u, 64u, 65u, 1024u, 4099u}) {
                INFO("tier " << tier << " key " << key_size << " blocks " << blocks);
                const auto input = Random(blocks * 16, static_cast<u32>(blocks));
                auto iv = Fixed<16>("00000000000000fffffffffffffffffd");

                auto chain = iv;
                auto data = input;
                Xspe::RunAesKernel(tier, Xspe::AesKernel::Ctr, schedule, chain.data(), data.data(),
                                   blocks / 2);
                Xspe::RunAesKernel(tier, Xspe::AesKernel::Ctr, schedule, chain.data(),
                                   data.data() + blocks / 2 * 16, blocks - blocks / 2);
                CHECK(data == Reference(small ? EVP_aes_128_ctr() : EVP_aes_256_ctr(), key.data(),
                                        iv.data(), input, true));

                chain = iv;
                data = input;
                Xspe::RunAesKernel(tier, Xspe::AesKernel::CbcDecrypt, schedule, chain.data(),
                                   data.data(), blocks);
                CHECK(data == Reference(small ? EVP_aes_128_cbc() : EVP_aes_256_cbc(), key.data(),
                                        iv.data(), input, false));

                if (!small) {
                    continue;
                }
                std::array<u8, 32> xts_key{};
                std::copy_n(key.begin(), 16, xts_key.begin());
                std::copy_n(tweak_key.begin(), 16, xts_key.begin() + 16);
                const auto encrypted_tweak = Reference(EVP_aes_128_ecb(), tweak_key.data(), nullptr,
                                                       {iv.begin(), iv.end()}, true);
                for (const bool encrypt : {true, false}) {
                    std::array<u8, 16> tweak{};
                    std::copy(encrypted_tweak.begin(), encrypted_tweak.end(), tweak.begin());
                    data = input;
                    Xspe::RunAesKernel(tier,
                                       encrypt ? Xspe::AesKernel::XtsEncrypt
                                               : Xspe::AesKernel::XtsDecrypt,
                                       schedule, tweak.data(), data.data(), blocks);
                    CHECK(data == Reference(EVP_aes_128_xts(), xts_key.data(), iv.data(), input,
                                            encrypt));
                }
            }
        }
    }
}

TEST_CASE("AESCipher keeps the IV between calls and pads an ECB tail", "[crypto]") {
    const auto key = Fixed<16>("2b7e151628aed2a6abf7158809cf4f3c");
    const auto iv = Random(16, 3);
    const auto input = Random(8192 + 5, 4);

    AESCipher<Key128> ctr(key, Mode::CTR);
    ctr.SetIV(iv);
    std::vector<u8> out(input.size());
    ctr.Transcode(input.data(), input.size(), out.data(), Op::Decrypt);
    CHECK(out == Reference(EVP_aes_128_ctr(), key.data(), iv.data(), input, true));
    ctr.Transcode(out.data(), out.size(), out.data(), Op::Decrypt);
    CHECK(out == input);

    AESCipher<Key128> ecb(key, Mode::ECB);
    for (const bool encrypt : {true, false}) {
        auto padded = input;
        padded.resize(8192 + 16, 0);
        auto expected = Reference(EVP_aes_128_ecb(), key.data(), nullptr, padded, encrypt);
        expected.resize(input.size());
        out = input;
        ecb.Transcode(out.data(), out.size(), out.data(), encrypt ? Op::Encrypt : Op::Decrypt);
        CHECK(out == expected);
    }
}

TEST_CASE("XTSTranscode uses the big-endian sector number as the tweak", "[crypto]") {
    const auto bytes = Random(32, 5);
    Key256 key{};
    std::copy(bytes.begin(), bytes.end(), key.begin());
    AESCipher<Key256> cipher(key, Mode::XTS);
    const auto input = Random(3 * 0x200, 6);
    std::vector<u8> out(input.size());
    cipher.XTSTranscode(input.data(), input.size(), out.data(), 0x0102, 0x200, Op::Decrypt);
    for (std::size_t sector = 0; sector < 3; ++sector) {
        std::array<u8, 16> iv{};
        iv[14] = 0x01;
        iv[15] = static_cast<u8>(0x02 + sector);
        const std::vector<u8> part(input.begin() + sector * 0x200,
                                   input.begin() + (sector + 1) * 0x200);
        const auto expected = Reference(EVP_aes_128_xts(), key.data(), iv.data(), part, false);
        CHECK(std::equal(expected.begin(), expected.end(), out.begin() + sector * 0x200));
    }
}

TEST_CASE("SHA-1 and SHA-256 match the FIPS 180-4 examples", "[crypto]") {
    constexpr std::string_view two_blocks =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    CHECK(Sha256::Hash("", 0) ==
          Fixed<32>("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK(Sha256::Hash("abc", 3) ==
          Fixed<32>("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK(Sha256::Hash(two_blocks.data(), two_blocks.size()) ==
          Fixed<32>("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    CHECK(Sha1::Hash("", 0) == Fixed<20>("da39a3ee5e6b4b0d3255bfef95601890afd80709"));
    CHECK(Sha1::Hash("abc", 3) == Fixed<20>("a9993e364706816aba3e25717850c26c9cd0d89d"));
    CHECK(Sha1::Hash(two_blocks.data(), two_blocks.size()) ==
          Fixed<20>("84983e441c3bd26ebaae4aa1f95129e5e54670f1"));

    const std::string million(1'000'000, 'a');
    Sha256 sha;
    std::size_t offset = 0;
    for (std::size_t step = 1; offset < million.size(); step = step % 977 + 1) {
        const std::size_t size = (std::min)(step, million.size() - offset);
        sha.Update(million.data() + offset, size);
        offset += size;
    }
    const auto expected =
        Fixed<32>("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    CHECK(sha.Final() == expected);
    sha.Update(million.data(), million.size());
    CHECK(sha.Final() == expected);
}

TEST_CASE("AES-CMAC matches RFC 4493", "[crypto]") {
    const auto key = Fixed<16>("2b7e151628aed2a6abf7158809cf4f3c");
    const auto message = Hex(Sp800Plaintext);
    const auto mac = [&](std::size_t size) {
        return Xspe::AesCmac(key, {message.data(), size});
    };
    CHECK(mac(0) == Fixed<16>("bb1d6929e95937287fa37d129b756746"));
    CHECK(mac(16) == Fixed<16>("070a16b46b4d4144f79bdd9dd04a287c"));
    CHECK(mac(40) == Fixed<16>("dfa66747de9ae63030ca32611497c827"));
    CHECK(mac(64) == Fixed<16>("51f0bebf7e3b9d92fc49741779363cfe"));
}

TEST_CASE("xspe decodes zstd frames and survives damaged ones", "[crypto][zstd]") {
    for (const std::size_t size : {std::size_t{1}, std::size_t{1000}, std::size_t{1 << 20}}) {
        auto input = Random(size, 7);
        for (std::size_t i = 0; i < input.size(); ++i) {
            input[i] &= (i / 4096) % 2 != 0 ? 0xFF : 0x07;
        }
        std::vector<u8> packed(ZSTD_compressBound(size));
        const std::size_t length =
            ZSTD_compress(packed.data(), packed.size(), input.data(), input.size(), 19);
        REQUIRE_FALSE(ZSTD_isError(length));
        packed.resize(length);
        std::vector<u8> out(size);
        REQUIRE(Common::Compression::DecompressDataZSTDWithXspe(out, packed) ==
                static_cast<int>(size));
        CHECK(out == input);

        const std::size_t stride = length / 200 + 1;
        for (std::size_t at = 0; at < length; at += stride) {
            auto damaged = packed;
            damaged[at] ^= 0x5A;
            CHECK(Common::Compression::DecompressDataZSTDWithXspe(out, damaged) <=
                  static_cast<int>(size));
        }
    }
}
