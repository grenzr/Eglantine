// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef _MSC_VER
#define PFS_THREAD_LOCAL __declspec(thread)
#else
#define PFS_THREAD_LOCAL _Thread_local
#endif

static PFS_THREAD_LOCAL const uint8_t* pfs_table;
static PFS_THREAD_LOCAL size_t pfs_table_size;

static inline uint64_t pfs_read(uint32_t ea, uint32_t n) {
    uint64_t value = 0;
    uint32_t i;
    for (i = 0; i < n; i++) {
        const uint64_t at = (uint64_t)ea + i;
        value = value << 8 | (at < pfs_table_size ? pfs_table[at] : 0);
    }
    return value;
}

static inline uint8_t xspe_pfs_host_mem_read8(uint32_t ea) {
    return (uint8_t)pfs_read(ea, 1);
}

static inline uint32_t xspe_pfs_host_mem_read32(uint32_t ea) {
    return (uint32_t)pfs_read(ea, 4);
}

static inline uint64_t xspe_pfs_host_mem_read64(uint32_t ea) {
    return pfs_read(ea, 8);
}

void xspe_pfs_bind(const uint8_t* table, size_t size) {
    pfs_table = table;
    pfs_table_size = size;
}
