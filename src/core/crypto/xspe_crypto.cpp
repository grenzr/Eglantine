// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstring>
#include <mutex>

#include "common/assert.h"
#include "core/crypto/xspe_crypto.h"

#if defined(__GNUC__) || defined(__clang__)
#if defined(XSPE_CRYPTO_KERNELS_X86) && defined(__x86_64__)
#define XSPE_KERNELS 1
#define XSPE_KERNEL_ABI __attribute__((sysv_abi))
#include <cpuid.h>
#elif defined(XSPE_CRYPTO_KERNELS_A64) && defined(__aarch64__) && !defined(_WIN32)
#define XSPE_KERNELS 1
#define XSPE_KERNEL_ABI
#ifdef __linux__
#include <sys/auxv.h>
#endif
#endif
#endif

#ifdef XSPE_KERNELS
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "core/crypto/xspe_kernels.h"
#endif

extern "C" void xspe_aes_run_schedule(const u8* key, u32 words, u8* enc, u8* dec);
extern "C" int xspe_aes_run_cmac(const u8* key, const u8* data, std::size_t size, u8* tag);

namespace Core::Crypto::Xspe {
namespace {

std::mutex engine_mutex;

void Wipe(void* data, std::size_t size) {
    volatile u8* bytes = static_cast<u8*>(data);
    for (std::size_t i = 0; i < size; ++i) {
        bytes[i] = 0;
    }
}

#ifdef XSPE_KERNELS

using Kernel = void(XSPE_KERNEL_ABI*)(u8* data, u32 count, const u8* input, u8* chain);

struct CpuFeatures {
    u32 aes{};
    u32 sha{};
};

CpuFeatures DetectFeatures() {
    CpuFeatures features{};
#ifdef __x86_64__
    __builtin_cpu_init();
    const auto set = [](u32& mask, u32 bit, bool present) {
        if (present) {
            mask |= 1U << bit;
        }
    };
    set(features.aes, 0, __builtin_cpu_supports("aes"));
    set(features.aes, 1, __builtin_cpu_supports("avx"));
    set(features.aes, 2, __builtin_cpu_supports("avx2"));
    set(features.aes, 3, __builtin_cpu_supports("vaes"));
    set(features.aes, 4, __builtin_cpu_supports("avx512f"));
    set(features.aes, 5, __builtin_cpu_supports("avx512bw"));
    set(features.aes, 6, __builtin_cpu_supports("avx512vl"));
    set(features.aes, 7, __builtin_cpu_supports("vpclmulqdq"));
    unsigned a = 0, b = 0, c = 0, d = 0;
    set(features.sha, 0, __get_cpuid_count(7, 0, &a, &b, &c, &d) && (b & (1U << 29)) != 0);
    set(features.sha, 1, __builtin_cpu_supports("ssse3"));
#elif defined(__linux__)
    const unsigned long hwcap = getauxval(AT_HWCAP);
    features.aes = static_cast<u32>((hwcap >> 3) & 1U);
    features.sha = static_cast<u32>(((hwcap >> 5) & 1U) | (((hwcap >> 6) & 1U) << 1));
#elif defined(__APPLE__)
    features.aes = 1;
    features.sha = 3;
#endif
    return features;
}

const CpuFeatures& Features() {
    static const CpuFeatures features = DetectFeatures();
    return features;
}

const u8* MapCode(const unsigned char* code, std::size_t size) {
    constexpr std::size_t EntryPadding = 64;
    const auto mapping_size = size + EntryPadding;
#ifdef _WIN32
    void* const page = VirtualAlloc(nullptr, mapping_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (page == nullptr) {
        return nullptr;
    }
    auto* const entry = static_cast<u8*>(page) + EntryPadding;
    std::memcpy(entry, code, size);
    DWORD old{};
    if (!VirtualProtect(page, mapping_size, PAGE_EXECUTE_READ, &old) ||
        !FlushInstructionCache(GetCurrentProcess(), entry, size)) {
        VirtualFree(page, 0, MEM_RELEASE);
        return nullptr;
    }
#else
    void* const page = mmap(nullptr, mapping_size, PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED) {
        return nullptr;
    }
    auto* const entry = static_cast<u8*>(page) + EntryPadding;
    std::memcpy(entry, code, size);
    if (mprotect(page, mapping_size, PROT_READ | PROT_EXEC) != 0) {
        munmap(page, mapping_size);
        return nullptr;
    }
    __builtin___clear_cache(static_cast<char*>(page), static_cast<char*>(page) + mapping_size);
#endif
    return entry;
}

Kernel AsKernel(const u8* code) {
    Kernel kernel{};
    std::memcpy(&kernel, &code, sizeof(kernel));
    return kernel;
}

const u8* AesPool() {
    static const u8* const pool = MapCode(Kernels::kAesPool, sizeof(Kernels::kAesPool));
    return pool;
}

const u8* Sha256Code() {
    static const u8* const code =
        (Features().sha & Kernels::kSha256Features) == Kernels::kSha256Features
            ? MapCode(Kernels::kSha256Code, sizeof(Kernels::kSha256Code))
            : nullptr;
    return code;
}

const u8* Sha1Code() {
    static const u8* const code =
        (Features().sha & Kernels::kSha1Features) == Kernels::kSha1Features
            ? MapCode(Kernels::kSha1Code, sizeof(Kernels::kSha1Code))
            : nullptr;
    return code;
}

void Compress(const u8* code, u32* state, const u8* data, std::size_t blocks) {
    ASSERT(code != nullptr);
    constexpr std::size_t MaxBlocks = 1U << 20;
    const Kernel kernel = AsKernel(code);
    std::array<u8, 16> aux{};
    while (blocks != 0) {
        const std::size_t run = (std::min)(blocks, MaxBlocks);
        kernel(const_cast<u8*>(data), static_cast<u32>(run * 4), reinterpret_cast<const u8*>(state),
               aux.data());
        data += run * 64;
        blocks -= run;
    }
}

#endif

}

AesSchedule::~AesSchedule() {
    Wipe(encrypt.data(), encrypt.size());
    Wipe(decrypt.data(), decrypt.size());
}

void ExpandAesKey(std::span<const u8> key, AesSchedule& schedule) {
    ASSERT(key.size() == 16 || key.size() == 32);
    const u32 words = static_cast<u32>(key.size() / 4);
    const std::scoped_lock lock{engine_mutex};
    xspe_aes_run_schedule(key.data(), words, schedule.encrypt.data(), schedule.decrypt.data());
    schedule.rounds = words + 6;
}

std::array<u8, 16> AesCmac(std::span<const u8, 16> key, std::span<const u8> data) {
    std::array<u8, 16> tag{};
    const std::scoped_lock lock{engine_mutex};
    const int done = xspe_aes_run_cmac(key.data(), data.data(), data.size(), tag.data());
    ASSERT(done != 0);
    return tag;
}

#ifdef XSPE_KERNELS

std::size_t AesTierCount() {
    return Kernels::kAesTierCount;
}

bool AesTierSupported(std::size_t tier) {
    return tier < Kernels::kAesTierCount &&
           (Features().aes & Kernels::kAesTierFeatures[tier]) == Kernels::kAesTierFeatures[tier] &&
           AesPool() != nullptr;
}

std::optional<std::size_t> BestAesTier() {
    static const std::optional<std::size_t> best = []() -> std::optional<std::size_t> {
        for (std::size_t tier = 0; tier < Kernels::kAesTierCount; ++tier) {
            if (AesTierSupported(tier)) {
                return tier;
            }
        }
        return std::nullopt;
    }();
    return best;
}

void RunAesKernel(std::size_t tier, AesKernel kind, const AesSchedule& schedule, u8* chain, u8* data,
                  std::size_t blocks) {
    ASSERT(AesTierSupported(tier) && (schedule.rounds == 10 || schedule.rounds == 14));
    constexpr std::size_t MaxBlocks = 1U << 24;
    const std::size_t entry = tier * 12 + static_cast<std::size_t>(kind) * 3 +
                              (schedule.rounds - 10) / 2;
    const Kernel kernel = AsKernel(AesPool() + Kernels::kAesEntry[entry]);
    const bool inverse = kind == AesKernel::CbcDecrypt || kind == AesKernel::XtsDecrypt;
    const u8* const keys = inverse ? schedule.decrypt.data() : schedule.encrypt.data();
    while (blocks != 0) {
        const std::size_t run = (std::min)(blocks, MaxBlocks);
        kernel(data, static_cast<u32>(run), keys, chain);
        data += run * 16;
        blocks -= run;
    }
}

bool HasSha256() {
    return Sha256Code() != nullptr;
}

bool HasSha1() {
    return Sha1Code() != nullptr;
}

void CompressSha256(std::array<u32, 8>& state, const u8* data, std::size_t blocks) {
    Compress(Sha256Code(), state.data(), data, blocks);
}

void CompressSha1(std::array<u32, 5>& state, const u8* data, std::size_t blocks) {
    Compress(Sha1Code(), state.data(), data, blocks);
}

#else

std::size_t AesTierCount() {
    return 0;
}

bool AesTierSupported(std::size_t) {
    return false;
}

std::optional<std::size_t> BestAesTier() {
    return std::nullopt;
}

void RunAesKernel(std::size_t, AesKernel, const AesSchedule&, u8*, u8*, std::size_t) {
    UNREACHABLE();
}

bool HasSha256() {
    return false;
}

bool HasSha1() {
    return false;
}

void CompressSha256(std::array<u32, 8>&, const u8*, std::size_t) {
    UNREACHABLE();
}

void CompressSha1(std::array<u32, 5>&, const u8*, std::size_t) {
    UNREACHABLE();
}

#endif

}
