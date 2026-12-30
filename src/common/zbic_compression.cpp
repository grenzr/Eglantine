// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <mutex>

#include "common/zbic_compression.h"

extern "C" int xspe_codecs_zbic_run(u8* dst, size_t dst_size, const u8* src, size_t src_size,
                                    int zstd);

namespace Common::Compression {

namespace {

int Run(std::span<u8> dst, std::span<const u8> src, bool zstd) {
    if (dst.empty() || src.empty()) {
        return -1;
    }
    static std::mutex decoder_mutex;
    const std::scoped_lock lock{decoder_mutex};
    return xspe_codecs_zbic_run(dst.data(), dst.size(), src.data(), src.size(), zstd ? 1 : 0);
}

}

int DecompressDataZBIC(std::span<u8> dst, std::span<const u8> src) {
    return Run(dst, src, false);
}

int DecompressDataZSTDWithXspe(std::span<u8> dst, std::span<const u8> src) {
    return Run(dst, src, true);
}

}
