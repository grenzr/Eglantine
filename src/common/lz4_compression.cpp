// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "common/lz4_compression.h"

extern "C" int xspe_codecs_lz4_run(u8* dst, size_t dst_size, const u8* src, size_t src_size);

namespace Common::Compression {

int DecompressDataLZ4(void* dst, size_t dst_size, const void* src, size_t src_size) {
    if (src_size == 0) {
        return -1;
    }
    return xspe_codecs_lz4_run(static_cast<u8*>(dst), dst_size, static_cast<const u8*>(src),
                               src_size);
}

}
