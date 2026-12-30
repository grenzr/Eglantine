// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define AES_MEM_SCHEDULE_ENC 32
#define AES_MEM_SCHEDULE_DRK 272
#define AES_MEM_CMAC_TAG 32
#define AES_MEM_CMAC_DATA 1024
#define AES_MEM_SIZE 4096

static uint8_t aes_mem[AES_MEM_SIZE];

static inline uint8_t xspe_aes_host_mem_read8(uint32_t ea) {
    return ea < AES_MEM_SIZE ? aes_mem[ea] : 0;
}

static inline void xspe_aes_host_mem_write8(uint32_t ea, uint8_t value) {
    if (ea < AES_MEM_SIZE) {
        aes_mem[ea] = value;
    }
}

static inline void xspe_aes_host_mem_get(void* dst, uint32_t ea, uint32_t n) {
    memset(dst, 0, n);
    if (ea < AES_MEM_SIZE) {
        memcpy(dst, aes_mem + ea, n <= AES_MEM_SIZE - ea ? n : AES_MEM_SIZE - ea);
    }
}

uint8_t xspe_aes_schedule(uint32_t words);
uint8_t xspe_aes_cmac(uint32_t ea, uint32_t size);

void xspe_aes_run_schedule(const uint8_t* key, uint32_t words, uint8_t* enc, uint8_t* dec) {
    memcpy(aes_mem, key, 4 * (size_t)words);
    xspe_aes_schedule(words);
    memcpy(enc, aes_mem + AES_MEM_SCHEDULE_ENC, 240);
    memcpy(dec, aes_mem + AES_MEM_SCHEDULE_DRK, 240);
    memset(aes_mem, 0, sizeof(aes_mem));
}

int xspe_aes_run_cmac(const uint8_t* key, const uint8_t* data, size_t size, uint8_t* tag) {
    if (size > AES_MEM_SIZE - AES_MEM_CMAC_DATA) {
        return 0;
    }
    memcpy(aes_mem, key, 16);
    memcpy(aes_mem + AES_MEM_CMAC_DATA, data, size);
    xspe_aes_cmac(AES_MEM_CMAC_DATA, (uint32_t)size);
    memcpy(tag, aes_mem + AES_MEM_CMAC_TAG, 16);
    memset(aes_mem, 0, sizeof(aes_mem));
    return 1;
}
