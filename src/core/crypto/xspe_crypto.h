// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>

#include "common/common_types.h"

namespace Core::Crypto::Xspe {

struct AesSchedule {
    AesSchedule() = default;
    AesSchedule(const AesSchedule&) = delete;
    AesSchedule& operator=(const AesSchedule&) = delete;
    ~AesSchedule();

    alignas(16) std::array<u8, 240> encrypt{};
    alignas(16) std::array<u8, 240> decrypt{};
    u32 rounds{};
};

enum class AesKernel {
    Ctr,
    CbcDecrypt,
    XtsEncrypt,
    XtsDecrypt,
};

std::size_t AesTierCount();
bool AesTierSupported(std::size_t tier);
std::optional<std::size_t> BestAesTier();

void ExpandAesKey(std::span<const u8> key, AesSchedule& schedule);
void RunAesKernel(std::size_t tier, AesKernel kernel, const AesSchedule& schedule, u8* chain,
                  u8* data, std::size_t blocks);

std::array<u8, 16> AesCmac(std::span<const u8, 16> key, std::span<const u8> data);

bool HasSha256();
bool HasSha1();
void CompressSha256(std::array<u32, 8>& state, const u8* data, std::size_t blocks);
void CompressSha1(std::array<u32, 5>& state, const u8* data, std::size_t blocks);

}
