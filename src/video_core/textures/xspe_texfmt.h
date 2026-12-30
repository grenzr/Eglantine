// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/common_types.h"

extern "C" {

void ctil_engine_trap(const char* engine, const char* what, const char* where);

u8 xspe_astc_block(u32 w0, u32 w1, u32 w2, u32 w3, u32 block_width, u32 block_height, u32 srgb);
u8 xspe_bc1_block(u32 w0, u32 w1);
u8 xspe_bc2_block(u32 w0, u32 w1, u32 w2, u32 w3);
u8 xspe_bc3_block(u32 w0, u32 w1, u32 w2, u32 w3);
u8 xspe_bc4_unorm_block(u32 w0, u32 w1);
u8 xspe_bc4_snorm_block(u32 w0, u32 w1);
u8 xspe_bc5_unorm_block(u32 w0, u32 w1, u32 w2, u32 w3);
u8 xspe_bc5_snorm_block(u32 w0, u32 w1, u32 w2, u32 w3);
u8 xspe_bc6h_block(u32 w0, u32 w1, u32 w2, u32 w3, u32 is_signed);
u8 xspe_bc7_block(u32 w0, u32 w1, u32 w2, u32 w3);

extern thread_local constinit u32 xspe_tx_out[144];
extern thread_local constinit u64 xspe_tx_wide[16];

}
