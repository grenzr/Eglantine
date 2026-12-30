// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstring>

#include <openssl/evp.h>

#include "common/assert.h"
#include "core/crypto/sha_util.h"
#include "core/crypto/xspe_crypto.h"

namespace Core::Crypto {
namespace {

template <std::size_t Words>
bool HasKernel() {
    if constexpr (Words == 8) {
        return Xspe::HasSha256();
    } else {
        return Xspe::HasSha1();
    }
}

template <std::size_t Words>
void Compress(std::array<u32, Words>& state, const u8* data, std::size_t blocks) {
    if constexpr (Words == 8) {
        Xspe::CompressSha256(state, data, blocks);
    } else {
        Xspe::CompressSha1(state, data, blocks);
    }
}

}

template <std::size_t Words>
Sha<Words>::Sha() {
    if (!HasKernel<Words>()) {
        fallback = EVP_MD_CTX_new();
        ASSERT(fallback != nullptr);
    }
    Reset();
}

template <std::size_t Words>
Sha<Words>::~Sha() {
    EVP_MD_CTX_free(fallback);
}

template <std::size_t Words>
void Sha<Words>::Reset() {
    length = 0;
    if (fallback != nullptr) {
        const int ok = EVP_DigestInit_ex(fallback, Words == 8 ? EVP_sha256() : EVP_sha1(), nullptr);
        ASSERT(ok == 1);
    } else if constexpr (Words == 8) {
        state = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    } else {
        state = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    }
}

template <std::size_t Words>
void Sha<Words>::Update(const void* data, std::size_t size) {
    if (size == 0) {
        return;
    }
    if (fallback != nullptr) {
        const int ok = EVP_DigestUpdate(fallback, data, size);
        ASSERT(ok == 1);
        return;
    }
    const u8* bytes = static_cast<const u8*>(data);
    const std::size_t filled = static_cast<std::size_t>(length % buffer.size());
    length += size;
    if (filled != 0) {
        const std::size_t take = (std::min)(size, buffer.size() - filled);
        std::memcpy(buffer.data() + filled, bytes, take);
        if (filled + take != buffer.size()) {
            return;
        }
        Compress<Words>(state, buffer.data(), 1);
        bytes += take;
        size -= take;
    }
    const std::size_t blocks = size / buffer.size();
    if (blocks != 0) {
        Compress<Words>(state, bytes, blocks);
        bytes += blocks * buffer.size();
        size -= blocks * buffer.size();
    }
    if (size != 0) {
        std::memcpy(buffer.data(), bytes, size);
    }
}

template <std::size_t Words>
typename Sha<Words>::Digest Sha<Words>::Final() {
    Digest digest{};
    if (fallback != nullptr) {
        unsigned int written = 0;
        const int ok = EVP_DigestFinal_ex(fallback, digest.data(), &written);
        ASSERT(ok == 1 && written == digest.size());
        Reset();
        return digest;
    }
    const u64 bits = length * 8;
    const std::size_t filled = static_cast<std::size_t>(length % buffer.size());
    std::array<u8, 128> tail{};
    std::memcpy(tail.data(), buffer.data(), filled);
    tail[filled] = 0x80;
    const std::size_t blocks = filled < 56 ? 1 : 2;
    for (std::size_t i = 0; i < 8; ++i) {
        tail[blocks * 64 - 1 - i] = static_cast<u8>(bits >> (8 * i));
    }
    Compress<Words>(state, tail.data(), blocks);
    for (std::size_t i = 0; i < Words; ++i) {
        for (std::size_t k = 0; k < 4; ++k) {
            digest[i * 4 + k] = static_cast<u8>(state[i] >> (24 - 8 * k));
        }
    }
    Reset();
    return digest;
}

template class Sha<5>;
template class Sha<8>;

}
