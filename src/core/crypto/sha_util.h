// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <span>

#include "common/common_types.h"

struct evp_md_ctx_st;

namespace Core::Crypto {

template <std::size_t Words>
class Sha {
public:
    static_assert(Words == 5 || Words == 8);
    using Digest = std::array<u8, Words * 4>;

    Sha();
    ~Sha();
    Sha(const Sha&) = delete;
    Sha& operator=(const Sha&) = delete;

    void Reset();
    void Update(const void* data, std::size_t size);
    Digest Final();

    static Digest Hash(const void* data, std::size_t size) {
        Sha sha;
        sha.Update(data, size);
        return sha.Final();
    }

    static Digest Hash(std::span<const u8> data) {
        return Hash(data.data(), data.size());
    }

private:
    std::array<u32, Words> state{};
    std::array<u8, 64> buffer{};
    u64 length{};
    evp_md_ctx_st* fallback{};
};

using Sha1 = Sha<5>;
using Sha256 = Sha<8>;

}
