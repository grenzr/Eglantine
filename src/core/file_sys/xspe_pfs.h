// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>

#include "common/common_types.h"

extern "C" {
void xspe_pfs_bind(const u8* table, size_t size);
u8 xspe_pfs_entry_bytes(u32 table);
u32 xspe_pfs_table_bytes(u32 table);
u32 xspe_pfs_count(u32 table);
u64 xspe_pfs_file_offset(u32 table, u32 index);
u64 xspe_pfs_file_size(u32 table, u32 index);
u32 xspe_pfs_file_name(u32 table, u32 index);
u32 xspe_pfs_name_length(u32 table, u32 index);
}
