// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define CODEC_DST 0x10000000u
#define CODEC_LITERALS 0x60000000u
#define CODEC_SRC 0x80000000u
#define CODEC_LIMIT 0x40000000u

#if defined(_MSC_VER) && !defined(__clang__)
#define CODEC_THREAD_LOCAL __declspec(thread)
#else
#define CODEC_THREAD_LOCAL _Thread_local
#endif

static CODEC_THREAD_LOCAL const uint8_t* codec_src;
static CODEC_THREAD_LOCAL uint32_t codec_src_size;
static CODEC_THREAD_LOCAL uint8_t* codec_dst;
static CODEC_THREAD_LOCAL uint32_t codec_dst_size;
static CODEC_THREAD_LOCAL int codec_fault;
static uint8_t codec_literals[0x20040];

static inline uint8_t* codec_writable(uint32_t ea, uint32_t n) {
    if (ea >= CODEC_LITERALS && (uint64_t)(ea - CODEC_LITERALS) + n <= sizeof(codec_literals)) {
        return codec_literals + (ea - CODEC_LITERALS);
    }
    if (ea >= CODEC_DST && (uint64_t)(ea - CODEC_DST) + n <= codec_dst_size) {
        return codec_dst + (ea - CODEC_DST);
    }
    return NULL;
}

static inline const uint8_t* codec_readable(uint32_t ea, uint32_t n) {
    if (ea >= CODEC_SRC && (uint64_t)(ea - CODEC_SRC) + n <= codec_src_size) {
        return codec_src + (ea - CODEC_SRC);
    }
    return codec_writable(ea, n);
}

static inline uint64_t codec_read_slow(uint32_t ea, uint32_t n) {
    uint64_t value = 0;
    uint32_t i;
    for (i = 0; i < n; i++) {
        const uint8_t* byte = codec_readable(ea + i, 1);
        value = value << 8 | (byte ? *byte : 0);
    }
    return value;
}

static inline void codec_write_fault(void) {
    codec_fault = 1;
}

#if defined(_MSC_VER) && !defined(__clang__)
#define CODEC_SWAP16 _byteswap_ushort
#define CODEC_SWAP32 _byteswap_ulong
#define CODEC_SWAP64 _byteswap_uint64
#else
#define CODEC_SWAP16 __builtin_bswap16
#define CODEC_SWAP32 __builtin_bswap32
#define CODEC_SWAP64 __builtin_bswap64
#endif

static inline uint8_t xspe_codecs_host_mem_read8(uint32_t ea) {
    const uint8_t* p = codec_readable(ea, 1);
    return p ? *p : 0;
}

static inline void xspe_codecs_host_mem_write8(uint32_t ea, uint8_t value) {
    uint8_t* p = codec_writable(ea, 1);
    if (p) {
        *p = value;
    } else {
        codec_write_fault();
    }
}

#define CODEC_ACCESS(bits)                                                                          \
    static inline uint##bits##_t xspe_codecs_host_mem_read##bits(uint32_t ea) {                      \
        const uint8_t* p = codec_readable(ea, bits / 8);                                            \
        uint##bits##_t value;                                                                      \
        if (!p) {                                                                                  \
            return (uint##bits##_t)codec_read_slow(ea, bits / 8);                                   \
        }                                                                                          \
        memcpy(&value, p, sizeof(value));                                                          \
        return CODEC_SWAP##bits(value);                                                             \
    }                                                                                              \
    static inline void xspe_codecs_host_mem_write##bits(uint32_t ea, uint##bits##_t value) {         \
        uint8_t* p = codec_writable(ea, bits / 8);                                                  \
        if (!p) {                                                                                  \
            codec_write_fault();                                                                    \
            return;                                                                                \
        }                                                                                          \
        value = CODEC_SWAP##bits(value);                                                            \
        memcpy(p, &value, sizeof(value));                                                          \
    }

CODEC_ACCESS(16)
CODEC_ACCESS(32)
CODEC_ACCESS(64)

#include "common/codecs_kernels.h"

static inline void xspe_codecs_host_mem_move(uint32_t dst, uint32_t src, uint32_t size) {
    uint8_t* to = codec_writable(dst, size);
    const uint8_t* from = codec_readable(src, size);
    if (!to || !from) {
        codec_fault = 1;
        return;
    }
    memmove(to, from, size);
}

static inline uint8_t xspe_codecs_host_wmem_read8(uint64_t ea) {
    (void)ea;
    codec_fault = 1;
    return 0;
}

static inline void xspe_codecs_host_wmem_write8(uint64_t ea, uint8_t value) {
    (void)ea;
    (void)value;
    codec_fault = 1;
}

static inline uint16_t xspe_codecs_host_wmem_read16(uint64_t ea) {
    (void)ea;
    codec_fault = 1;
    return 0;
}

static inline void xspe_codecs_host_wmem_write16(uint64_t ea, uint16_t value) {
    (void)ea;
    (void)value;
    codec_fault = 1;
}

static inline uint32_t xspe_codecs_host_wmem_read32(uint64_t ea) {
    (void)ea;
    codec_fault = 1;
    return 0;
}

static inline void xspe_codecs_host_wmem_write32(uint64_t ea, uint32_t value) {
    (void)ea;
    (void)value;
    codec_fault = 1;
}

static inline uint64_t xspe_codecs_host_wmem_read64(uint64_t ea) {
    (void)ea;
    codec_fault = 1;
    return 0;
}

static inline void xspe_codecs_host_wmem_write64(uint64_t ea, uint64_t value) {
    (void)ea;
    (void)value;
    codec_fault = 1;
}

int32_t xspe_codecs_zbic(uint32_t src, uint32_t src_size, uint32_t dst, uint32_t dst_size);
int32_t xspe_codecs_unzstd(uint32_t src, uint32_t src_size, uint32_t dst, uint32_t dst_size);
int64_t xspe_codecs_lz4(uint32_t src, uint32_t src_size, uint32_t dst, uint32_t dst_size);

static inline int codec_bind(uint8_t* dst, size_t dst_size, const uint8_t* src, size_t src_size) {
    if (dst_size > CODEC_LIMIT || src_size > CODEC_LIMIT) {
        return 0;
    }
    codec_src = src;
    codec_src_size = (uint32_t)src_size;
    codec_dst = dst;
    codec_dst_size = (uint32_t)dst_size;
    codec_fault = 0;
    return 1;
}

int xspe_codecs_zbic_run(uint8_t* dst, size_t dst_size, const uint8_t* src, size_t src_size,
                         int zstd) {
    int32_t written;
    if (!codec_bind(dst, dst_size, src, src_size)) {
        return -1;
    }
    written = (zstd ? xspe_codecs_unzstd : xspe_codecs_zbic)(CODEC_SRC, codec_src_size, CODEC_DST,
                                                          codec_dst_size);
    return written < 0 || codec_fault ? -1 : written;
}

int xspe_codecs_lz4_run(uint8_t* dst, size_t dst_size, const uint8_t* src, size_t src_size) {
    int64_t written;
    if (!codec_bind(dst, dst_size, src, src_size)) {
        return -1;
    }
    written = (int64_t)xspe_codecs_lz4(CODEC_SRC, codec_src_size, CODEC_DST, codec_dst_size);
    return written < 0 || codec_fault ? -1 : (int)written;
}
