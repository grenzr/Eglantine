// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2016 The University of North Carolina at Chapel Hill
// SPDX-License-Identifier: Apache-2.0

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

#include <boost/container/static_vector.hpp>

#include "common/alignment.h"
#include "common/common_types.h"
#include "common/swap.h"
#include <ranges>
#include "video_core/textures/astc.h"
#include "video_core/textures/xspe_texfmt.h"
#include "video_core/textures/workers.h"

class InputBitStream {
public:
    constexpr explicit InputBitStream(std::span<const u8> data, size_t start_offset = 0)
        : cur_byte{data.data()}, total_bits{data.size()}, next_bit{start_offset % 8} {}

    constexpr size_t GetBitsRead() const {
        return bits_read;
    }

    constexpr bool ReadBit() {
        if (bits_read >= total_bits * 8) {
            return 0;
        }
        const bool bit = ((*cur_byte >> next_bit) & 1) != 0;
        ++next_bit;
        while (next_bit >= 8) {
            next_bit -= 8;
            ++cur_byte;
        }
        ++bits_read;
        return bit;
    }

    constexpr u32 ReadBits(std::size_t nBits) {
        u32 ret = 0;
        for (std::size_t i = 0; i < nBits; ++i) {
            ret |= (ReadBit() & 1) << i;
        }
        return ret;
    }

    template <std::size_t nBits>
    constexpr u32 ReadBits() {
        u32 ret = 0;
        for (std::size_t i = 0; i < nBits; ++i) {
            ret |= (ReadBit() & 1) << i;
        }
        return ret;
    }

private:
    const u8* cur_byte;
    size_t total_bits = 0;
    size_t next_bit = 0;
    size_t bits_read = 0;
};

enum class IntegerEncoding { JustBits, Quint, Trit };

struct IntegerEncodedValue {
    constexpr IntegerEncodedValue() = default;

    constexpr IntegerEncodedValue(IntegerEncoding encoding_, u32 num_bits_)
        : encoding{encoding_}, num_bits{num_bits_} {}

    constexpr bool MatchesEncoding(const IntegerEncodedValue& other) const {
        return encoding == other.encoding && num_bits == other.num_bits;
    }

    u32 GetBitLength(u32 num_vals) const {
        u32 total_bits = num_bits * num_vals;
        if (encoding == IntegerEncoding::Trit) {
            total_bits += (num_vals * 8 + 4) / 5;
        } else if (encoding == IntegerEncoding::Quint) {
            total_bits += (num_vals * 7 + 2) / 3;
        }
        return total_bits;
    }

    IntegerEncoding encoding{};
    u32 num_bits = 0;
    u32 bit_value = 0;
    union {
        u32 quint_value = 0;
        u32 trit_value;
    };
};

static constexpr IntegerEncodedValue CreateEncoding(u32 mav_value) {
    while (mav_value > 0) {
        u32 check = mav_value + 1;

        if (!(check & (check - 1))) {
            return IntegerEncodedValue(IntegerEncoding::JustBits, std::popcount(mav_value));
        }

        if ((check % 3 == 0) && !((check / 3) & ((check / 3) - 1))) {
            return IntegerEncodedValue(IntegerEncoding::Trit, std::popcount(check / 3 - 1));
        }

        if ((check % 5 == 0) && !((check / 5) & ((check / 5) - 1))) {
            return IntegerEncodedValue(IntegerEncoding::Quint, std::popcount(check / 5 - 1));
        }

        mav_value--;
    }
    return IntegerEncodedValue(IntegerEncoding::JustBits, 0);
}

static constexpr std::array<IntegerEncodedValue, 256> MakeEncodedValues() {
    std::array<IntegerEncodedValue, 256> encodings{};
    for (std::size_t i = 0; i < encodings.size(); ++i) {
        encodings[i] = CreateEncoding(static_cast<u32>(i));
    }
    return encodings;
}

static constexpr std::array<IntegerEncodedValue, 256> ASTC_ENCODINGS_VALUES = MakeEncodedValues();

namespace Tegra::Texture::ASTC {
struct TexelWeightParams {
    u32 m_Width = 0;
    u32 m_Height = 0;
    bool m_bDualPlane = false;
    u32 m_MaxWeight = 0;
    bool m_bError = false;
    bool m_bVoidExtentLDR = false;
    bool m_bVoidExtentHDR = false;

    u32 GetPackedBitSize() const {
        u32 nIdxs = m_Height * m_Width;
        if (m_bDualPlane) {
            nIdxs *= 2;
        }

        return ASTC_ENCODINGS_VALUES[m_MaxWeight].GetBitLength(nIdxs);
    }

    u32 GetNumWeightValues() const {
        u32 ret = m_Width * m_Height;
        if (m_bDualPlane) {
            ret *= 2;
        }
        return ret;
    }
};

static TexelWeightParams DecodeBlockInfo(InputBitStream& strm) {
    TexelWeightParams params;

    u16 modeBits = static_cast<u16>(strm.ReadBits<11>());

    if ((modeBits & 0x01FF) == 0x1FC) {
        if (modeBits & 0x200) {
            params.m_bVoidExtentHDR = true;
        } else {
            params.m_bVoidExtentLDR = true;
        }

        if (!(modeBits & 0x400) || !strm.ReadBit()) {
            params.m_bError = true;
        }

        return params;
    }

    if ((modeBits & 0xF) == 0) {
        params.m_bError = true;
        return params;
    }

    if ((modeBits & 0x3) == 0 && (modeBits & 0x1C0) == 0x1C0) {
        params.m_bError = true;
        return params;
    }

    u32 layout = 0;

    if ((modeBits & 0x1) || (modeBits & 0x2)) {
        if (modeBits & 0x8) {
            if (modeBits & 0x4) {
                if (modeBits & 0x100) {
                    layout = 4;
                } else {
                    layout = 3;
                }
            } else {
                layout = 2;
            }
        } else {
            if (modeBits & 0x4) {
                layout = 1;
            } else {
                layout = 0;
            }
        }
    } else {
        if (modeBits & 0x100) {
            if (modeBits & 0x80) {
                assert((modeBits & 0x40) == 0U);
                if (modeBits & 0x20) {
                    layout = 8;
                } else {
                    layout = 7;
                }
            } else {
                layout = 9;
            }
        } else {
            if (modeBits & 0x80) {
                layout = 6;
            } else {
                layout = 5;
            }
        }
    }

    assert(layout < 10);

    u32 R = !!(modeBits & 0x10);
    if (layout < 5) {
        R |= (modeBits & 0x3) << 1;
    } else {
        R |= (modeBits & 0xC) >> 1;
    }
    assert(2 <= R && R <= 7);

    switch (layout) {
    case 0: {
        u32 A = (modeBits >> 5) & 0x3;
        u32 B = (modeBits >> 7) & 0x3;
        params.m_Width = B + 4;
        params.m_Height = A + 2;
        break;
    }

    case 1: {
        u32 A = (modeBits >> 5) & 0x3;
        u32 B = (modeBits >> 7) & 0x3;
        params.m_Width = B + 8;
        params.m_Height = A + 2;
        break;
    }

    case 2: {
        u32 A = (modeBits >> 5) & 0x3;
        u32 B = (modeBits >> 7) & 0x3;
        params.m_Width = A + 2;
        params.m_Height = B + 8;
        break;
    }

    case 3: {
        u32 A = (modeBits >> 5) & 0x3;
        u32 B = (modeBits >> 7) & 0x1;
        params.m_Width = A + 2;
        params.m_Height = B + 6;
        break;
    }

    case 4: {
        u32 A = (modeBits >> 5) & 0x3;
        u32 B = (modeBits >> 7) & 0x1;
        params.m_Width = B + 2;
        params.m_Height = A + 2;
        break;
    }

    case 5: {
        u32 A = (modeBits >> 5) & 0x3;
        params.m_Width = 12;
        params.m_Height = A + 2;
        break;
    }

    case 6: {
        u32 A = (modeBits >> 5) & 0x3;
        params.m_Width = A + 2;
        params.m_Height = 12;
        break;
    }

    case 7: {
        params.m_Width = 6;
        params.m_Height = 10;
        break;
    }

    case 8: {
        params.m_Width = 10;
        params.m_Height = 6;
        break;
    }

    case 9: {
        u32 A = (modeBits >> 5) & 0x3;
        u32 B = (modeBits >> 9) & 0x3;
        params.m_Width = A + 6;
        params.m_Height = B + 6;
        break;
    }

    default:
        assert(false && "Don't know this layout...");
        params.m_bError = true;
        break;
    }

    bool D = (layout != 9) && (modeBits & 0x400);
    bool H = (layout != 9) && (modeBits & 0x200);

    if (H) {
        const u32 maxWeights[6] = {9, 11, 15, 19, 23, 31};
        params.m_MaxWeight = maxWeights[R - 2];
    } else {
        const u32 maxWeights[6] = {1, 2, 3, 4, 5, 7};
        params.m_MaxWeight = maxWeights[R - 2];
    }

    params.m_bDualPlane = D;

    return params;
}

static constexpr bool ValidVoidExtent(u32 low_s, u32 high_s, u32 low_t, u32 high_t) {
    return (low_s & high_s & low_t & high_t) == 0x1fff || (low_s < high_s && low_t < high_t);
}

void Decompress(std::span<const uint8_t> data, uint32_t width, uint32_t height, uint32_t depth,
                uint32_t block_width, uint32_t block_height, std::span<uint8_t> output, bool srgb,
                bool parallel) {
    const u32 rows = Common::DivideUp(height, block_height);
    const u32 cols = Common::DivideUp(width, block_width);

    const auto decode_row = [=](u32 z, u32 y_index) {
        const u32 depth_offset = z * height * width * 4;
        const u32 y = y_index * block_height;
        for (u32 x_index = 0; x_index < cols; ++x_index) {
            const u32 block_index = (z * rows * cols) + (y_index * cols) + x_index;
            const u32 x = x_index * block_width;

            const std::span<const u8, 16> block_data{data.subspan(block_index * 16, 16)};

            std::array<u32, 4> words;
            std::memcpy(words.data(), block_data.data(), sizeof(words));

            const u32 decoded_width = (std::min)(block_width, width - x);
            const u32 decoded_height = (std::min)(block_height, height - y);

            const std::span<u8> out_row = output.subspan(depth_offset + (y * width + x) * 4);
            if ((words[0] | words[1] | words[2] | words[3]) == 0) {
                for (u32 h = 0; h < decoded_height; ++h) {
                    std::memset(out_row.data() + h * width * 4, 0, decoded_width * 4);
                }
                continue;
            }
            xspe_astc_block(words[0], words[1], words[2], words[3], block_width, block_height,
                            srgb);

            for (u32 h = 0; h < decoded_height; ++h) {
                std::memcpy(out_row.data() + h * width * 4, xspe_tx_out + h * block_width,
                            decoded_width * 4);
            }
        }
    };

    constexpr u64 INLINE_TEXELS = 72 * 72;
    const u64 texels = static_cast<u64>(rows) * cols * block_width * block_height;
    if (!parallel || (depth == 1 && texels <= INLINE_TEXELS)) {
        for (u32 z = 0; z < depth; ++z) {
            for (u32 y = 0; y < rows; ++y) {
                decode_row(z, y);
            }
        }
        return;
    }

    Common::ThreadWorker& workers{GetThreadWorkers()};
    for (u32 z = 0; z < depth; ++z) {
        for (u32 y = 0; y < rows; ++y) {
            workers.QueueWork([decode_row, z, y] { decode_row(z, y); });
        }
        workers.WaitForRequests();
    }
}

struct BlockModeInfo {
    bool error;
    bool void_extent;
    bool void_extent_hdr;
    bool dual_plane;
    bool too_many_weights;
    u16 weight_bits;
    u8 grid_width;
    u8 grid_height;
};

static std::array<BlockModeInfo, 2048> MakeBlockModeInfos() {
    std::array<BlockModeInfo, 2048> infos{};
    for (u32 mode = 0; mode < infos.size(); ++mode) {
        const std::array<u8, 16> block{static_cast<u8>(mode), static_cast<u8>((mode >> 8) | 0x8)};
        InputBitStream strm(block);
        const TexelWeightParams params = DecodeBlockInfo(strm);
        BlockModeInfo& info = infos[mode];
        info.void_extent = params.m_bVoidExtentLDR || params.m_bVoidExtentHDR;
        info.void_extent_hdr = params.m_bVoidExtentHDR;
        info.error = params.m_bError && !info.void_extent;
        info.dual_plane = params.m_bDualPlane;
        const bool weights = !info.error && !info.void_extent;
        info.too_many_weights = weights && params.GetNumWeightValues() > 64;
        info.weight_bits = weights ? static_cast<u16>(params.GetPackedBitSize()) : u16{0};
        info.grid_width = weights ? static_cast<u8>(params.m_Width) : u8{0};
        info.grid_height = weights ? static_cast<u8>(params.m_Height) : u8{0};
    }
    return infos;
}

static const std::array<BlockModeInfo, 2048>& BlockModeInfos() {
    static const std::array<BlockModeInfo, 2048> mode_infos = MakeBlockModeInfos();
    return mode_infos;
}

static u32 PartitionModes(std::span<const u8> block, u32 low, u32 partitions, u32 weight_bits,
                          u32& extra_bits, u32* endpoint_values = nullptr) {
    const auto values_of = [](u32 mode) { return ((mode >> 2) + 1) * 2; };
    extra_bits = 0;
    if (endpoint_values != nullptr) {
        *endpoint_values = 0;
    }
    if (partitions == 1) {
        const u32 mode = (low >> 13) & 0xF;
        if (endpoint_values != nullptr) {
            *endpoint_values = values_of(mode);
        }
        return 1U << mode;
    }
    const u32 base_cem = (low >> 23) & 0x3F;
    const u32 base_mode = base_cem & 3;
    if (base_mode == 0) {
        if (endpoint_values != nullptr) {
            *endpoint_values = partitions * values_of(base_cem >> 2);
        }
        return 1U << (base_cem >> 2);
    }
    extra_bits = partitions == 2 ? 2 : partitions == 3 ? 5 : 8;
    const u32 extra_offset = 128 - weight_bits - extra_bits;
    u32 extra = 0;
    for (u32 bit = 0; bit < extra_bits; ++bit) {
        const u32 position = extra_offset + bit;
        extra |= ((block[position / 8] >> (position % 8)) & 1U) << bit;
    }
    u32 cem = ((extra << 6) | base_cem) >> 2;
    const u32 classes = cem;
    cem >>= partitions;
    u32 modes = 0;
    for (u32 i = 0; i < partitions; ++i) {
        const u32 mode = ((base_mode - (((classes >> i) & 1) != 0 ? 0 : 1)) << 2) |
                         ((cem >> (2 * i)) & 3);
        modes |= 1U << mode;
        if (endpoint_values != nullptr) {
            *endpoint_values += values_of(mode);
        }
    }
    return modes;
}

namespace {

constexpr u8 CLASSIFY_FALLBACK = 0xFF;
constexpr u32 CLASSIFY_TABLE_SIZE = 1U << 17;
using ClassifyTable = std::array<u8, CLASSIFY_TABLE_SIZE>;

ClassifyTable BuildClassifyTable(u32 block_width, u32 block_height) {
    constexpr u32 ColourModes = 0xFFC0;
    constexpr u32 AlphaModes = (1U << 4) | (1U << 5) | (1U << 10) | (1U << 12) | (1U << 13);
    constexpr u32 HdrModes = (1U << 2) | (1U << 3) | (1U << 7) | (1U << 11) | (1U << 14) | (1U << 15);
    constexpr u32 Everything = static_cast<u32>(Channels::Rgba);
    ClassifyTable table;
    table.fill(CLASSIFY_FALLBACK);
    const std::array<BlockModeInfo, 2048>& mode_infos = BlockModeInfos();
    for (u32 low = 0; low < CLASSIFY_TABLE_SIZE; ++low) {
        if ((low & 0x1800U) != 0) {
            continue;
        }
        const BlockModeInfo& info = mode_infos[low & 0x7FF];
        if (info.error || info.void_extent || info.dual_plane) {
            continue;
        }
        if (info.too_many_weights || info.grid_width > block_width ||
            info.grid_height > block_height || info.weight_bits < 24 || info.weight_bits > 96) {
            table[low] = Everything;
            continue;
        }
        const u32 mode = (low >> 13) & 0xFU;
        const u32 modes = 1U << mode;
        const u32 endpoint_values = ((mode >> 2) + 1) * 2;
        const u32 colour_bits = 128 - 17 - info.weight_bits;
        if ((modes & HdrModes) != 0 || endpoint_values > 18 || 17 + info.weight_bits > 128 ||
            colour_bits < (13 * endpoint_values + 4) / 5) {
            table[low] = Everything;
            continue;
        }
        u8 mask = 0;
        if ((modes & ColourModes) != 0) {
            mask |= static_cast<u8>(Channels::Rgb);
        }
        if ((modes & AlphaModes) != 0) {
            mask |= static_cast<u8>(Channels::LuminanceAlpha);
        }
        table[low] = mask;
    }
    return table;
}

const ClassifyTable& ClassifyTableFor(u32 block_width, u32 block_height) {
    struct Entry {
        u32 key;
        std::unique_ptr<ClassifyTable> table;
    };
    static std::mutex mutex;
    static std::vector<Entry> entries;
    const u32 key = (block_width << 8) | block_height;
    std::lock_guard lock{mutex};
    for (const Entry& entry : entries) {
        if (entry.key == key) {
            return *entry.table;
        }
    }
    auto table = std::make_unique<ClassifyTable>(BuildClassifyTable(block_width, block_height));
    const ClassifyTable& result = *table;
    entries.push_back({key, std::move(table)});
    return result;
}

}

bool IsOpaque(std::span<const uint8_t> data) {
    constexpr u32 AlphaModes = (1U << 4) | (1U << 5) | (1U << 10) | (1U << 12) | (1U << 13) |
                               (1U << 14) | (1U << 15);
    const std::array<BlockModeInfo, 2048>& mode_infos = BlockModeInfos();
    for (size_t offset = 0; offset + 16 <= data.size(); offset += 16) {
        const std::span<const u8> block = data.subspan(offset, 16);
        u32 low;
        std::memcpy(&low, block.data(), sizeof(low));
        const BlockModeInfo& info = mode_infos[low & 0x7FF];
        if (info.error) {
            continue;
        }
        if (info.void_extent) {
            if ((low & 0xC00) != 0xC00) {
                continue;
            }
            const u32 alpha = block[14] | (u32{block[15]} << 8);
            if (alpha != (info.void_extent_hdr ? 0x3C00U : 0xFFFFU)) {
                return false;
            }
            continue;
        }
        const u32 partitions = ((low >> 11) & 3) + 1;
        if (partitions == 4 && info.dual_plane) {
            continue;
        }
        const u32 weight_bits = info.weight_bits;
        if (partitions > 1 && ((low >> 23) & 3) != 0 && (weight_bits < 24 || weight_bits > 96)) {
            continue;
        }
        u32 extra_bits;
        if ((PartitionModes(block, low, partitions, weight_bits, extra_bits) & AlphaModes) != 0) {
            return false;
        }
    }
    return true;
}

Channels ClassifyChannels(std::span<const uint8_t> data, uint32_t block_width,
                          uint32_t block_height, bool* empty) {
    constexpr u32 ColourModes = 0xFFC0;
    constexpr u32 AlphaModes = (1U << 4) | (1U << 5) | (1U << 10) | (1U << 12) | (1U << 13);
    constexpr u32 HdrModes =
        (1U << 2) | (1U << 3) | (1U << 7) | (1U << 11) | (1U << 14) | (1U << 15);
    constexpr u32 Colour = static_cast<u32>(Channels::Rgb);
    constexpr u32 Alpha = static_cast<u32>(Channels::LuminanceAlpha);
    constexpr u32 Everything = static_cast<u32>(Channels::Rgba);
    const std::array<BlockModeInfo, 2048>& mode_infos = BlockModeInfos();
    const ClassifyTable& table = ClassifyTableFor(block_width, block_height);
    if (empty != nullptr) {
        *empty = false;
    }
    u32 found = 0;
    bool any_block = false;
    for (size_t offset = 0; offset + 16 <= data.size(); offset += 16) {
        const std::span<const u8> block = data.subspan(offset, 16);
        u32 low;
        std::memcpy(&low, block.data(), sizeof(low));
        const u8 fast = table[low & (CLASSIFY_TABLE_SIZE - 1)];
        if (fast != CLASSIFY_FALLBACK) {
            any_block = true;
            found |= fast;
            if (found == Everything) {
                return Channels::Rgba;
            }
            continue;
        }
        const BlockModeInfo& info = mode_infos[low & 0x7FF];
        if (info.error) {
            u64 high;
            u32 middle;
            std::memcpy(&middle, block.data() + 4, sizeof(middle));
            std::memcpy(&high, block.data() + 8, sizeof(high));
            if ((low | middle | high) == 0) {
                continue;
            }
            return Channels::Rgba;
        }
        any_block = true;
        if (info.void_extent) {
            if ((low & 0xC00) != 0xC00 || info.void_extent_hdr) {
                return Channels::Rgba;
            }
            u64_le header;
            std::memcpy(&header, block.data(), sizeof(header));
            const u64 coordinates = static_cast<u64>(header) >> 12;
            constexpr u64 mask = 0x1fff;
            if (!ValidVoidExtent(coordinates & mask, (coordinates >> 13) & mask,
                                 (coordinates >> 26) & mask, (coordinates >> 39) & mask)) {
                return Channels::Rgba;
            }
            std::array<u16, 4> rgba;
            std::memcpy(rgba.data(), block.data() + 8, sizeof(rgba));
            if (rgba[0] != rgba[1] || rgba[1] != rgba[2]) {
                found |= Colour;
            }
            if (rgba[3] != 0xFFFF) {
                found |= Alpha;
            }
        } else {
            const u32 partitions = ((low >> 11) & 3) + 1;
            const u32 weight_bits = info.weight_bits;
            if (info.too_many_weights || info.grid_width > block_width ||
                info.grid_height > block_height || (partitions == 4 && info.dual_plane) ||
                weight_bits < 24 || weight_bits > 96) {
                return Channels::Rgba;
            }
            u32 extra_bits;
            u32 endpoint_values;
            const u32 modes =
                PartitionModes(block, low, partitions, weight_bits, extra_bits, &endpoint_values);
            const u32 header_bits = partitions == 1 ? 17 : 29;
            const u32 selector_bits = info.dual_plane ? 2 : 0;
            if ((modes & HdrModes) != 0 || endpoint_values > 18 ||
                header_bits + extra_bits + selector_bits + weight_bits > 128) {
                return Channels::Rgba;
            }
            const u32 colour_bits = 128 - header_bits - extra_bits - selector_bits - weight_bits;
            if (colour_bits < (13 * endpoint_values + 4) / 5) {
                return Channels::Rgba;
            }
            if ((modes & ColourModes) != 0) {
                found |= Colour;
            }
            if ((modes & AlphaModes) != 0) {
                found |= Alpha;
            }
            if (info.dual_plane && (found & Colour) == 0) {
                const u32 position = 128 - weight_bits - extra_bits - selector_bits;
                u32 selector = 0;
                for (u32 bit = 0; bit < 2; ++bit) {
                    selector |= ((block[(position + bit) / 8] >> ((position + bit) % 8)) & 1U)
                                << bit;
                }
                if (selector != 3) {
                    found |= Colour;
                }
            }
        }
        if (found == Everything) {
            return Channels::Rgba;
        }
    }
    if (empty != nullptr) {
        *empty = !any_block;
    }
    return static_cast<Channels>(found);
}

}
