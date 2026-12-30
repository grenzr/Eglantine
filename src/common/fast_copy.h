// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstring>

#include "common/common_types.h"

#if defined(_MSC_VER)
#define EGLANTINE_FAST_INLINE __forceinline
#else
#define EGLANTINE_FAST_INLINE __attribute__((always_inline)) inline
#endif

namespace Common {

namespace Detail {

template <size_t N>
EGLANTINE_FAST_INLINE void FixedCopyBytes(void* dst, const void* src) noexcept {
    std::memcpy(dst, src, N);
}

template <size_t N>
EGLANTINE_FAST_INLINE void FixedClearBytes(void* dst) noexcept {
    std::memset(dst, 0, N);
}

template <size_t N>
EGLANTINE_FAST_INLINE bool FixedEqualBytes(const void* left, const void* right) noexcept {
    return std::memcmp(left, right, N) == 0;
}

}

EGLANTINE_FAST_INLINE void CopyBytes(void* dst, const void* src, size_t size) noexcept {
    auto* const d = static_cast<u8*>(dst);
    const auto* const s = static_cast<const u8*>(src);
    if (size <= 16) {
        if (size >= 8) {
            Detail::FixedCopyBytes<8>(d, s);
            Detail::FixedCopyBytes<8>(d + size - 8, s + size - 8);
        } else if (size >= 4) {
            Detail::FixedCopyBytes<4>(d, s);
            Detail::FixedCopyBytes<4>(d + size - 4, s + size - 4);
        } else if (size >= 2) {
            Detail::FixedCopyBytes<2>(d, s);
            Detail::FixedCopyBytes<2>(d + size - 2, s + size - 2);
        } else if (size != 0) {
            *d = *s;
        }
    } else if (size <= 32) {
        Detail::FixedCopyBytes<16>(d, s);
        Detail::FixedCopyBytes<16>(d + size - 16, s + size - 16);
    } else if (size <= 64) {
        Detail::FixedCopyBytes<32>(d, s);
        Detail::FixedCopyBytes<32>(d + size - 32, s + size - 32);
    } else if (size <= 128) {
        Detail::FixedCopyBytes<64>(d, s);
        Detail::FixedCopyBytes<64>(d + size - 64, s + size - 64);
    } else if (size <= 256) {
        Detail::FixedCopyBytes<128>(d, s);
        Detail::FixedCopyBytes<128>(d + size - 128, s + size - 128);
    } else {
        std::memcpy(dst, src, size);
    }
}

EGLANTINE_FAST_INLINE void ClearBytes(void* dst, size_t size) noexcept {
    auto* const d = static_cast<u8*>(dst);
    if (size <= 16) {
        if (size >= 8) {
            Detail::FixedClearBytes<8>(d);
            Detail::FixedClearBytes<8>(d + size - 8);
        } else if (size >= 4) {
            Detail::FixedClearBytes<4>(d);
            Detail::FixedClearBytes<4>(d + size - 4);
        } else if (size >= 2) {
            Detail::FixedClearBytes<2>(d);
            Detail::FixedClearBytes<2>(d + size - 2);
        } else if (size != 0) {
            *d = 0;
        }
    } else if (size <= 32) {
        Detail::FixedClearBytes<16>(d);
        Detail::FixedClearBytes<16>(d + size - 16);
    } else if (size <= 64) {
        Detail::FixedClearBytes<32>(d);
        Detail::FixedClearBytes<32>(d + size - 32);
    } else if (size <= 128) {
        Detail::FixedClearBytes<64>(d);
        Detail::FixedClearBytes<64>(d + size - 64);
    } else if (size <= 256) {
        Detail::FixedClearBytes<128>(d);
        Detail::FixedClearBytes<128>(d + size - 128);
    } else {
        std::memset(dst, 0, size);
    }
}

EGLANTINE_FAST_INLINE void FillBytes(void* dst, u8 value, size_t size) noexcept {
    if (value == 0) {
        ClearBytes(dst, size);
        return;
    }
    auto* const d = static_cast<u8*>(dst);
    if (size <= 16) {
        if (size >= 8) {
            const u64 word = u64{value} * 0x0101010101010101ULL;
            std::memcpy(d, &word, sizeof(word));
            std::memcpy(d + size - 8, &word, sizeof(word));
        } else if (size >= 4) {
            const u32 word = u32{value} * 0x01010101U;
            std::memcpy(d, &word, sizeof(word));
            std::memcpy(d + size - 4, &word, sizeof(word));
        } else if (size >= 2) {
            const u16 word = u16{value} * 0x0101U;
            std::memcpy(d, &word, sizeof(word));
            std::memcpy(d + size - 2, &word, sizeof(word));
        } else if (size != 0) {
            *d = value;
        }
    } else if (size <= 256) {
        size_t offset = 0;
        const u64 word = u64{value} * 0x0101010101010101ULL;
        while (offset + 8 <= size) {
            std::memcpy(d + offset, &word, sizeof(word));
            offset += 8;
        }
        if (offset < size) {
            std::memcpy(d + size - 8, &word, sizeof(word));
        }
    } else {
        std::memset(dst, value, size);
    }
}

EGLANTINE_FAST_INLINE bool EqualBytes(const void* left, const void* right, size_t size) noexcept {
    const auto* const l = static_cast<const u8*>(left);
    const auto* const r = static_cast<const u8*>(right);
    if (size <= 16) {
        if (size >= 8) {
            return Detail::FixedEqualBytes<8>(l, r) &&
                   Detail::FixedEqualBytes<8>(l + size - 8, r + size - 8);
        } else if (size >= 4) {
            return Detail::FixedEqualBytes<4>(l, r) &&
                   Detail::FixedEqualBytes<4>(l + size - 4, r + size - 4);
        } else if (size >= 2) {
            return Detail::FixedEqualBytes<2>(l, r) &&
                   Detail::FixedEqualBytes<2>(l + size - 2, r + size - 2);
        } else if (size != 0) {
            return *l == *r;
        }
        return true;
    }
    return std::memcmp(left, right, size) == 0;
}

}

#undef EGLANTINE_FAST_INLINE
