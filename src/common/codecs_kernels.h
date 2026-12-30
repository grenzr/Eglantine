// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>
#include <string.h>

#define CODEC_KERNEL_SLOTS 8
#define CODEC_NO_KERNEL 0xFFFFFFFFu

#if defined(CODEC_KERNEL_X86) && defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
#include <cpuid.h>
#define CODEC_KERNEL_ABI __attribute__((sysv_abi))
#define CODEC_KERNELS 1
#elif defined(CODEC_KERNEL_A64) && defined(__aarch64__) && !defined(_WIN32)
#define CODEC_KERNEL_ABI
#define CODEC_KERNELS 1
#endif

#ifdef CODEC_KERNELS

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <sys/mman.h>
#endif

typedef void(CODEC_KERNEL_ABI* codec_kernel)(const uint8_t* src, uint8_t* dst, const uint8_t* aux,
                                           const uint8_t* table, uint64_t* state);

static codec_kernel codec_kernel_code[CODEC_KERNEL_SLOTS];
static const uint8_t* codec_kernel_source[CODEC_KERNEL_SLOTS];
static uint32_t codec_kernel_count;

#ifdef _WIN32
static SRWLOCK codec_kernel_lock = SRWLOCK_INIT;
#define CODEC_LOCK() AcquireSRWLockExclusive(&codec_kernel_lock)
#define CODEC_UNLOCK() ReleaseSRWLockExclusive(&codec_kernel_lock)
#else
static pthread_mutex_t codec_kernel_lock = PTHREAD_MUTEX_INITIALIZER;
#define CODEC_LOCK() pthread_mutex_lock(&codec_kernel_lock)
#define CODEC_UNLOCK() pthread_mutex_unlock(&codec_kernel_lock)
#endif

static inline void* codec_executable(const uint8_t* code, uint32_t size) {
#ifdef _WIN32
    DWORD old;
    void* page = VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!page) {
        return NULL;
    }
    memcpy(page, code, size);
    if (!VirtualProtect(page, size, PAGE_EXECUTE_READ, &old) ||
        !FlushInstructionCache(GetCurrentProcess(), page, size)) {
        VirtualFree(page, 0, MEM_RELEASE);
        return NULL;
    }
    return page;
#else
    void* page = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED) {
        return NULL;
    }
    memcpy(page, code, size);
    if (mprotect(page, size, PROT_READ | PROT_EXEC) != 0) {
        munmap(page, size);
        return NULL;
    }
    __builtin___clear_cache((char*)page, (char*)page + size);
    return page;
#endif
}

static inline uint32_t xspe_codecs_host_code_commit_kern(const uint8_t* code, uint32_t size) {
    uint32_t slot = 0;
    void* page;
    CODEC_LOCK();
    while (slot < codec_kernel_count && codec_kernel_source[slot] != code) {
        slot++;
    }
    if (slot == codec_kernel_count && slot < CODEC_KERNEL_SLOTS) {
        page = codec_executable(code, size);
        memcpy(&codec_kernel_code[slot], &page, sizeof(page));
        codec_kernel_source[slot] = code;
        codec_kernel_count++;
    }
    if (slot == CODEC_KERNEL_SLOTS || !codec_kernel_code[slot]) {
        slot = CODEC_NO_KERNEL;
    }
    CODEC_UNLOCK();
    return slot;
}

static inline uint32_t xspe_codecs_host_code_run_spans(uint32_t entry, uint32_t src, uint32_t src_size,
                                                     uint32_t dst, uint32_t dst_size, uint32_t aux,
                                                     uint32_t aux_size, const uint8_t* table,
                                                     uint64_t* state) {
    const uint8_t* from;
    const uint8_t* extra = NULL;
    uint8_t* to;
    if (entry >= CODEC_KERNEL_SLOTS || src_size == 0 || dst_size == 0) {
        return 0;
    }
    from = codec_readable(src, src_size);
    to = codec_writable(dst, dst_size);
    if (aux_size != 0) {
        extra = codec_readable(aux, aux_size);
        if (!extra) {
            return 0;
        }
    }
    if (!from || !to) {
        return 0;
    }
    codec_kernel_code[entry](from, to, extra, table, state);
    return 1;
}

#else

static inline uint32_t xspe_codecs_host_code_commit_kern(const uint8_t* code, uint32_t size) {
    (void)code;
    (void)size;
    return CODEC_NO_KERNEL;
}

static inline uint32_t xspe_codecs_host_code_run_spans(uint32_t entry, uint32_t src, uint32_t src_size,
                                                     uint32_t dst, uint32_t dst_size, uint32_t aux,
                                                     uint32_t aux_size, const uint8_t* table,
                                                     uint64_t* state) {
    (void)entry;
    (void)src;
    (void)src_size;
    (void)dst;
    (void)dst_size;
    (void)aux;
    (void)aux_size;
    (void)table;
    (void)state;
    return 0;
}

#endif

static inline uint32_t xspe_codecs_host_code_epoch_kern(void) {
    return 0;
}

#if defined(CODEC_KERNELS) && defined(__x86_64__)

static inline uint32_t xspe_codecs_host_cpuid_ok(void) {
    return 1;
}

static inline uint32_t xspe_codecs_host_cpuid(uint32_t leaf, uint32_t sub, uint32_t reg) {
    uint32_t registers[4] = {0, 0, 0, 0};
    __cpuid_count(leaf, sub, registers[0], registers[1], registers[2], registers[3]);
    return registers[reg & 3];
}

static inline uint64_t xspe_codecs_host_xgetbv0(void) {
    uint32_t low;
    uint32_t high;
    __asm__ volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
    return (uint64_t)high << 32 | low;
}

#else

static inline uint32_t xspe_codecs_host_cpuid_ok(void) {
    return 0;
}

static inline uint32_t xspe_codecs_host_cpuid(uint32_t leaf, uint32_t sub, uint32_t reg) {
    (void)leaf;
    (void)sub;
    (void)reg;
    return 0;
}

static inline uint64_t xspe_codecs_host_xgetbv0(void) {
    return 0;
}

#endif
