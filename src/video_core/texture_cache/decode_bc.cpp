// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <cstring>
#include <span>

#include "common/common_types.h"
#include "common/logging.h"
#include "video_core/texture_cache/decode_bc.h"
#include "video_core/textures/xspe_texfmt.h"

namespace VideoCommon {

namespace {
constexpr u32 BLOCK_SIZE = 4;

using VideoCore::Surface::PixelFormat;

constexpr u32 BlockSize(PixelFormat pixel_format) {
    switch (pixel_format) {
    case PixelFormat::BC1_RGBA_SRGB:
    case PixelFormat::BC1_RGBA_UNORM:
    case PixelFormat::BC4_SNORM:
    case PixelFormat::BC4_UNORM:
        return 8;
    default:
        return 16;
    }
}

u8 Unorm8(u16 value) {
    return static_cast<u8>((u32{value} * 255 + 32767) / 65535);
}

u8 Snorm8(u16 value) {
    const s32 scaled = static_cast<s16>(value) * 127;
    return static_cast<u8>((scaled + (scaled < 0 ? -16383 : 16383)) / 32767);
}

void DecodeBlock(PixelFormat pixel_format, const std::array<u32, 4>& w, u8* block) {
    switch (pixel_format) {
    case PixelFormat::BC1_RGBA_UNORM:
        xspe_bc1_block(w[0], w[1]);
        break;
    case PixelFormat::BC2_UNORM:
        xspe_bc2_block(w[0], w[1], w[2], w[3]);
        break;
    case PixelFormat::BC3_UNORM:
        xspe_bc3_block(w[0], w[1], w[2], w[3]);
        break;
    case PixelFormat::BC4_UNORM:
    case PixelFormat::BC4_SNORM: {
        const bool is_signed = pixel_format == PixelFormat::BC4_SNORM;
        is_signed ? xspe_bc4_snorm_block(w[0], w[1]) : xspe_bc4_unorm_block(w[0], w[1]);
        for (u32 i = 0; i < 16; ++i) {
            const u16 value = static_cast<u16>(xspe_tx_out[i]);
            block[i] = is_signed ? Snorm8(value) : Unorm8(value);
        }
        return;
    }
    case PixelFormat::BC5_UNORM:
    case PixelFormat::BC5_SNORM: {
        const bool is_signed = pixel_format == PixelFormat::BC5_SNORM;
        is_signed ? xspe_bc5_snorm_block(w[0], w[1], w[2], w[3])
                  : xspe_bc5_unorm_block(w[0], w[1], w[2], w[3]);
        for (u32 i = 0; i < 32; ++i) {
            const u16 value = static_cast<u16>(xspe_tx_out[i / 2] >> ((i % 2) * 16));
            block[i] = is_signed ? Snorm8(value) : Unorm8(value);
        }
        return;
    }
    case PixelFormat::BC6H_UFLOAT:
    case PixelFormat::BC6H_SFLOAT:
        xspe_bc6h_block(w[0], w[1], w[2], w[3], pixel_format == PixelFormat::BC6H_SFLOAT);
        std::memcpy(block, xspe_tx_wide, sizeof(xspe_tx_wide));
        return;
    default:
        xspe_bc7_block(w[0], w[1], w[2], w[3]);
        break;
    }
    std::memcpy(block, xspe_tx_out, 16 * sizeof(u32));
}

void DecompressBlocks(std::span<const u8> input, std::span<u8> output, BufferImageCopy& copy,
                      PixelFormat pixel_format) {
    const u32 out_bpp = ConvertedBytesPerBlock(pixel_format);
    const u32 block_size = BlockSize(pixel_format);
    const u32 width = copy.image_extent.width;
    const u32 height = copy.image_extent.height * copy.image_subresource.num_layers;
    const u32 depth = copy.image_extent.depth;
    const u32 block_width = (std::min)(width, BLOCK_SIZE);
    const u32 block_height = (std::min)(height, BLOCK_SIZE);
    const u32 pitch = width * out_bpp;
    size_t input_offset = 0;
    size_t output_offset = 0;
    for (u32 slice = 0; slice < depth; ++slice) {
        for (u32 y = 0; y < height; y += block_height) {
            size_t src_offset = input_offset;
            size_t dst_offset = output_offset;
            for (u32 x = 0; x < width; x += block_width) {
                std::array<u32, 4> words{};
                std::memcpy(words.data(), input.data() + src_offset, block_size);
                std::array<u8, 16 * 8> block;
                DecodeBlock(pixel_format, words, block.data());
                const u32 columns = (std::min)(BLOCK_SIZE, width - x);
                const u32 rows = (std::min)(BLOCK_SIZE, height - y);
                for (u32 row = 0; row < rows; ++row) {
                    std::memcpy(output.data() + dst_offset + row * pitch,
                                block.data() + row * BLOCK_SIZE * out_bpp, columns * out_bpp);
                }
                src_offset += block_size;
                dst_offset += block_width * out_bpp;
            }
            input_offset += copy.buffer_row_length * block_size / block_width;
            output_offset += block_height * pitch;
        }
    }
}
}

u32 ConvertedBytesPerBlock(VideoCore::Surface::PixelFormat pixel_format) {
    switch (pixel_format) {
    case PixelFormat::BC4_SNORM:
    case PixelFormat::BC4_UNORM:
        return 1;
    case PixelFormat::BC5_SNORM:
    case PixelFormat::BC5_UNORM:
    case PixelFormat::EAC_R11_UNORM:
    case PixelFormat::EAC_R11_SNORM:
        return 2;
    case PixelFormat::BC6H_SFLOAT:
    case PixelFormat::BC6H_UFLOAT:
        return 8;
    default:
        return 4;
    }
}

void DecompressBCn(std::span<const u8> input, std::span<u8> output, BufferImageCopy& copy,
                   VideoCore::Surface::PixelFormat pixel_format) {
    switch (pixel_format) {
    case PixelFormat::BC1_RGBA_UNORM:
    case PixelFormat::BC1_RGBA_SRGB:
        return DecompressBlocks(input, output, copy, PixelFormat::BC1_RGBA_UNORM);
    case PixelFormat::BC2_UNORM:
    case PixelFormat::BC2_SRGB:
        return DecompressBlocks(input, output, copy, PixelFormat::BC2_UNORM);
    case PixelFormat::BC3_UNORM:
    case PixelFormat::BC3_SRGB:
        return DecompressBlocks(input, output, copy, PixelFormat::BC3_UNORM);
    case PixelFormat::BC7_SRGB:
    case PixelFormat::BC7_UNORM:
        return DecompressBlocks(input, output, copy, PixelFormat::BC7_UNORM);
    case PixelFormat::BC4_SNORM:
    case PixelFormat::BC4_UNORM:
    case PixelFormat::BC5_SNORM:
    case PixelFormat::BC5_UNORM:
    case PixelFormat::BC6H_SFLOAT:
    case PixelFormat::BC6H_UFLOAT:
        return DecompressBlocks(input, output, copy, pixel_format);
    default:
        LOG_WARNING(HW_GPU, "Unimplemented BCn decompression {}", pixel_format);
    }
}

}
