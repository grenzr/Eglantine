// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 the ScarletNX contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Adapted from https://github.com/zortos293/Lichii/commit/8bc49ed5121cc3c5593568e2e1128ade7051186d

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numbers>
#include <span>
#include <vector>

#include "common/swap.h"
#include "core/file_sys/system_archive/mii_model.h"
#include "core/file_sys/vfs/vfs_offset.h"
#include "core/file_sys/vfs/vfs_vector.h"

namespace FileSys::SystemArchive {
namespace {

constexpr std::size_t TextureDataOffset = 0x2430;
constexpr u32 BlankTextureBytes = 0x200;
constexpr u32 FaceTextureDim = 64;
constexpr u32 FaceTextureBytes = FaceTextureDim * FaceTextureDim * 4;
constexpr u32 ZlibOverhead = 11;
constexpr std::size_t ShapeDataOffset = 0x14de0;
constexpr u32 BlankShapeBytes = 0x20;
constexpr std::size_t ShapeCount = 857;

constexpr u32 HeadSegmentsU = 20;
constexpr u32 HeadSegmentsV = 14;
constexpr u32 HeadVertexCount = (HeadSegmentsU + 1) * (HeadSegmentsV + 1);
constexpr u32 HeadIndexCount = HeadSegmentsU * HeadSegmentsV * 6;
constexpr u32 HeadRawBytes = HeadVertexCount * 16 + HeadIndexCount * 2;
constexpr u32 HeadZlibBytes = HeadRawBytes + ZlibOverhead;
constexpr std::size_t HeadMeshOffset = ShapeDataOffset + 0x40;
constexpr std::size_t MaskMeshOffset = (HeadMeshOffset + HeadZlibBytes + 0x3f) & ~std::size_t{0x3f};

constexpr std::size_t FaceTextureStride = (FaceTextureBytes + ZlibOverhead + 0x3f) & ~std::size_t{0x3f};
constexpr std::size_t FaceTexturesOffset = (TextureDataOffset + BlankTextureBytes + ZlibOverhead + 0x3f) & ~std::size_t{0x3f};

constexpr std::array<u16, 11> TextureKindCounts{
    132, 62, 24, 2, 12, 12, 20, 2, 37, 6, 18,
};
static_assert(0x64 + 327 * 0x1c <= TextureDataOffset);
static_assert(0x6c + ShapeCount * 0x58 + 132 * 0x48 + 12 * 0x24 <= ShapeDataOffset);
static_assert(HeadRawBytes < 0x10000);
static_assert(FaceTextureBytes < 0x10000);

void Write32(std::span<u8> data, std::size_t offset, u32 value) {
    const u32_le encoded{value};
    std::memcpy(data.data() + offset, &encoded, sizeof(encoded));
}

void Write16(std::span<u8> data, std::size_t offset, u16 value) {
    const u16_le encoded{value};
    std::memcpy(data.data() + offset, &encoded, sizeof(encoded));
}

u16 FloatToHalf(float f) {
    u32 bits = 0;
    std::memcpy(&bits, &f, sizeof(bits));
    const u32 sign = (bits >> 16) & 0x8000U;
    const int exp = static_cast<int>((bits >> 23) & 0xffU) - 112;
    const u32 mant = (bits >> 13) & 0x3ffU;
    if (exp <= 0) {
        return static_cast<u16>(sign);
    }
    if (exp >= 31) {
        return static_cast<u16>(sign | 0x7bffU);
    }
    return static_cast<u16>(sign | (static_cast<u32>(exp) << 10) | mant);
}

void WriteHeader(std::span<u8> data, const char* magic, std::size_t kinds) {
    std::memcpy(data.data(), magic, 4);
    Write32(data, 4, 1);
    for (std::size_t kind = 0; kind < kinds; ++kind) {
        Write32(data, 0xc + kind * 4, 0x1000);
        Write32(data, 0xc + (kinds + kind) * 4, 0x1000);
    }
}

void WriteStoredZlib(std::span<u8> data, std::size_t offset, std::span<const u8> raw) {
    const u16 size = static_cast<u16>(raw.size());
    data[offset] = 0x78;
    data[offset + 1] = 0x01;
    data[offset + 2] = 0x01;
    Write16(data, offset + 3, size);
    Write16(data, offset + 5, static_cast<u16>(~size));
    std::memcpy(data.data() + offset + 7, raw.data(), raw.size());
    u32 s1 = 1;
    u32 s2 = 0;
    for (const u8 byte : raw) {
        s1 = (s1 + byte) % 65521U;
        s2 = (s2 + s1) % 65521U;
    }
    data[offset + 7 + size] = static_cast<u8>(s2 >> 8);
    data[offset + 8 + size] = static_cast<u8>(s2);
    data[offset + 9 + size] = static_cast<u8>(s1 >> 8);
    data[offset + 10 + size] = static_cast<u8>(s1);
}

void WriteBlankZlib(std::span<u8> data, std::size_t offset, u16 size) {
    data[offset] = 0x78;
    data[offset + 1] = 0x01;
    data[offset + 2] = 0x01;
    Write16(data, offset + 3, size);
    Write16(data, offset + 5, static_cast<u16>(~size));
    data[offset + 7 + size] = static_cast<u8>(size >> 8);
    data[offset + 8 + size] = static_cast<u8>(size);
    data[offset + 10 + size] = 1;
}

float Coverage(float d) {
    if (d <= -0.5f) {
        return 1.0f;
    }
    if (d >= 0.5f) {
        return 0.0f;
    }
    return 0.5f - d;
}

void Swizzle64x64Rgba8(std::span<u8> dst, std::span<const u8> src, bool native_tiling) {
    for (u32 y = 0; y < FaceTextureDim; ++y) {
        const u32 gob_y = y >> 3;
        const u32 ly = y & 7U;
        for (u32 x = 0; x < FaceTextureDim; ++x) {
            const u32 xb = x * 4U;
            const u32 gob_x = xb >> 6;
            const u32 lx = xb & 63U;
            u32 in_gob = (lx & 0x0fU) | ((ly & 1U) << 4) | ((lx & 0x10U) << 1) |
                         ((ly & 6U) << 5) | ((lx & 0x20U) << 3);
            if (native_tiling) {
                const u32 diff = ((in_gob >> 5) ^ (in_gob >> 6)) & 1U;
                in_gob ^= (diff << 5) ^ (diff << 6);
            }
            const std::size_t dst_off =
                (static_cast<std::size_t>(gob_x) << 12) + (static_cast<std::size_t>(gob_y) << 9) +
                in_gob;
            const std::size_t src_off = (static_cast<std::size_t>(y) * FaceTextureDim + x) * 4;
            std::memcpy(dst.data() + dst_off, src.data() + src_off, 4);
        }
    }
}

std::vector<u8> MakeTextures(bool native_tiling) {
    std::vector<u8> data(FaceTexturesOffset + 3 * FaceTextureStride);
    WriteHeader(data, "NFTR", TextureKindCounts.size());
    std::size_t entry = 0x64;
    for (const u16 count : TextureKindCounts) {
        for (u16 index = 0; index < count; ++index, entry += 0x1c) {
            Write32(data, entry, static_cast<u32>(TextureDataOffset));
            Write32(data, entry + 4, BlankTextureBytes);
            Write32(data, entry + 8, BlankTextureBytes + ZlibOverhead);
            Write32(data, entry + 0x10, 0x200);
            Write16(data, entry + 0x14, 8);
            Write16(data, entry + 0x16, 8);
            data[entry + 0x18] = 2;
            data[entry + 0x19] = 1;
            data[entry + 0x1a] = 0;
        }
    }
    WriteBlankZlib(data, TextureDataOffset, BlankTextureBytes);

    struct FacePartRange {
        std::size_t first;
        std::size_t count;
        std::size_t kind;
    };
    constexpr std::array<FacePartRange, 3> FaceParts{{
        {132, 62, 1},
        {132 + 62, 24, 2},
        {132 + 62 + 24 + 2 + 12 + 12 + 20 + 2, 37, 8},
    }};
    std::vector<u8> linear(FaceTextureBytes);
    std::vector<u8> swizzled(FaceTextureBytes);
    for (std::size_t part = 0; part < FaceParts.size(); ++part) {
        for (u32 y = 0; y < FaceTextureDim; ++y) {
            for (u32 x = 0; x < FaceTextureDim; ++x) {
                const float fx =
                    static_cast<float>(x) + 0.5f - static_cast<float>(FaceTextureDim) * 0.5f;
                const float fy =
                    static_cast<float>(y) + 0.5f - static_cast<float>(FaceTextureDim) * 0.5f;
                float r = 0.0f;
                float g = 0.0f;
                float a = 0.0f;
                if (part == 0) {
                    a = Coverage((std::sqrt(fx * fx / (9.0f * 9.0f) + fy * fy / (13.0f * 13.0f)) -
                                  1.0f) *
                                 10.5f);
                    const float hl = Coverage(std::sqrt((fx - 3.0f) * (fx - 3.0f) +
                                                        (fy + 6.0f) * (fy + 6.0f)) -
                                              2.6f);
                    g = hl * a;
                    r = a - g;
                } else if (part == 1) {
                    const float yc = -3.0f + 7.0f * (fx / 21.0f) * (fx / 21.0f);
                    a = Coverage(std::fabs(fy - yc) - 2.6f) * Coverage(std::fabs(fx) - 21.0f);
                    r = a;
                    g = a;
                } else {
                    const float yc = 5.0f - 8.0f * (fx / 17.0f) * (fx / 17.0f);
                    a = Coverage(std::fabs(fy - yc) - 1.9f) * Coverage(std::fabs(fx) - 17.0f);
                    r = a;
                }
                const auto dark = static_cast<u8>(std::clamp(std::lround(r * 255.0f), 0L, 255L));
                const std::size_t off = (static_cast<std::size_t>(y) * FaceTextureDim + x) * 4;
                linear[off + 0] = part == 0 ? 0 : dark;
                linear[off + 1] = static_cast<u8>(std::clamp(std::lround(g * 255.0f), 0L, 255L));
                linear[off + 2] = part == 2 ? 0 : dark;
                linear[off + 3] = static_cast<u8>(std::clamp(std::lround(a * 255.0f), 0L, 255L));
            }
        }
        Swizzle64x64Rgba8(swizzled, linear, native_tiling);
        const std::size_t data_at = FaceTexturesOffset + part * FaceTextureStride;
        WriteStoredZlib(data, data_at, swizzled);
        const u32 stored_size = FaceTextureBytes + ZlibOverhead;
        for (std::size_t i = 0; i < FaceParts[part].count; ++i) {
            const std::size_t e = 0x64 + 0x1c * (FaceParts[part].first + i);
            std::memset(data.data() + e, 0, 0x1c);
            Write32(data, e, static_cast<u32>(data_at));
            Write32(data, e + 4, FaceTextureBytes);
            Write32(data, e + 8, stored_size);
            Write32(data, e + 0x10, 0x200);
            Write16(data, e + 0x14, static_cast<u16>(FaceTextureDim));
            Write16(data, e + 0x16, static_cast<u16>(FaceTextureDim));
            data[e + 0x18] = 2;
            data[e + 0x19] = 1;
            data[e + 0x1a] = 0;
        }
        const u32 largest = (FaceTextureBytes + 0xfffU) & ~0xfffU;
        Write32(data, 0xc + FaceParts[part].kind * 4, largest);
    }
    return data;
}

void WriteEllipsoidPatch(std::span<u8> data, std::size_t mesh_offset, std::size_t first_entry,
                         std::size_t last_entry, float a0, float a1, float t0, float t1, float grow,
                         bool mask) {
    constexpr std::array<float, 6> HeadBounds{0.0f, 25.0f, -2.0f, 30.5f, 34.0f, 29.5f};
    constexpr std::array<float, 3> FaceMap{0.34f, 0.34f, 0.03f};

    std::vector<u8> raw(HeadRawBytes);
    const std::size_t normal_off = HeadVertexCount * 8;
    const std::size_t uv_off = HeadVertexCount * 12;
    const std::size_t index_off = HeadVertexCount * 16;

    u32 vtx = 0;
    for (u32 j = 0; j <= HeadSegmentsV; ++j) {
        for (u32 i = 0; i <= HeadSegmentsU; ++i, ++vtx) {
            const float a =
                a0 + (a1 - a0) * static_cast<float>(i) / static_cast<float>(HeadSegmentsU);
            const float t =
                t0 + (t1 - t0) * static_cast<float>(j) / static_cast<float>(HeadSegmentsV);
            const float nx = std::sin(t) * std::sin(a);
            const float ny = std::cos(t);
            const float nz = std::sin(t) * std::cos(a);

            Write16(raw, vtx * 8 + 0, FloatToHalf(HeadBounds[0] + HeadBounds[3] * grow * nx));
            Write16(raw, vtx * 8 + 2, FloatToHalf(HeadBounds[1] + HeadBounds[4] * grow * ny));
            Write16(raw, vtx * 8 + 4, FloatToHalf(HeadBounds[2] + HeadBounds[5] * grow * nz));
            Write16(raw, vtx * 8 + 6, FloatToHalf(1.0f));

            const u32 packed_normal =
                (static_cast<u32>(std::lround(nx * 511.0f)) & 0x3ffU) |
                ((static_cast<u32>(std::lround(ny * 511.0f)) & 0x3ffU) << 10) |
                ((static_cast<u32>(std::lround(nz * 511.0f)) & 0x3ffU) << 20);
            Write32(raw, normal_off + vtx * 4, packed_normal);

            const float su = mask ? FaceMap[0] : 0.5f;
            const float sv = mask ? FaceMap[1] : 0.5f;
            const float ov = mask ? FaceMap[2] : 0.0f;
            Write16(raw, uv_off + vtx * 4 + 0, FloatToHalf(0.5f + su * nx));
            Write16(raw, uv_off + vtx * 4 + 2, FloatToHalf(0.5f - sv * ny + ov));
        }
    }

    u32 idx = 0;
    for (u32 j = 0; j < HeadSegmentsV; ++j) {
        for (u32 i = 0; i < HeadSegmentsU; ++i) {
            const u16 p0 = static_cast<u16>(j * (HeadSegmentsU + 1) + i);
            const u16 p1 = static_cast<u16>(p0 + 1);
            const u16 p2 = static_cast<u16>(p0 + HeadSegmentsU + 1);
            const u16 p3 = static_cast<u16>(p2 + 1);
            for (const u16 q : {p0, p2, p1, p1, p2, p3}) {
                Write16(raw, index_off + idx * 2, q);
                ++idx;
            }
        }
    }

    WriteStoredZlib(data, mesh_offset, raw);

    const std::array<float, 6> bbox{
        HeadBounds[0] - HeadBounds[3], HeadBounds[1] - HeadBounds[4], HeadBounds[2] - HeadBounds[5],
        HeadBounds[0] + HeadBounds[3], HeadBounds[1] + HeadBounds[4], HeadBounds[2] + HeadBounds[5],
    };
    for (std::size_t i = first_entry; i <= last_entry; ++i) {
        const std::size_t e = 0x6c + i * 0x58;
        std::memset(data.data() + e, 0, 0x58);
        Write32(data, e + 0, static_cast<u32>(mesh_offset));
        Write32(data, e + 4, HeadRawBytes);
        Write32(data, e + 8, HeadZlibBytes);
        Write32(data, e + 16, 0);
        Write32(data, e + 20, static_cast<u32>(normal_off));
        Write32(data, e + 24, static_cast<u32>(uv_off));
        Write32(data, e + 36, HeadVertexCount * 8);
        Write32(data, e + 40, HeadVertexCount * 4);
        Write32(data, e + 44, HeadVertexCount * 4);
        Write32(data, e + 56, static_cast<u32>(index_off));
        Write32(data, e + 60, HeadIndexCount * 2);
        std::memcpy(data.data() + e + 64, bbox.data(), sizeof(bbox));
    }
}

std::vector<u8> MakeShapes() {
    std::vector<u8> data(MaskMeshOffset + HeadZlibBytes);
    WriteHeader(data, "NFSR", 12);
    for (std::size_t index = 0; index < ShapeCount; ++index) {
        const auto entry = 0x6c + index * 0x58;
        Write32(data, entry, static_cast<u32>(ShapeDataOffset));
        Write32(data, entry + 4, BlankShapeBytes);
        Write32(data, entry + 8, BlankShapeBytes + ZlibOverhead);
        Write32(data, entry + 36, 8);
        Write32(data, entry + 56, 0x10);
        Write32(data, entry + 60, 6);
    }
    WriteBlankZlib(data, ShapeDataOffset, BlankShapeBytes);

    const u32 largest = (HeadRawBytes + 0xfffU) & ~0xfffU;
    WriteEllipsoidPatch(data, HeadMeshOffset, 4, 15, 0.0f, 2.0f * std::numbers::pi_v<float>, 0.0f,
                        std::numbers::pi_v<float>, 1.0f, false);
    Write32(data, 0xc + 1 * 4, largest);
    WriteEllipsoidPatch(data, MaskMeshOffset, 16, 27, -1.35f, 1.35f, 0.45f, 2.75f, 1.015f, true);
    Write32(data, 0xc + 2 * 4, largest);
    return data;
}

}

VirtualDir MiiModel() {
    auto out = std::make_shared<VectorVfsDirectory>(std::vector<VirtualFile>{},
                                                    std::vector<VirtualDir>{}, "data");
    const auto nx_textures = MakeTextures(false);
    for (const char* name : {"NXTextureLowLinear.dat", "NXTextureLowSRGB.dat",
                             "NXTextureMidLinear.dat", "NXTextureMidSRGB.dat"}) {
        out->AddFile(std::make_shared<VectorVfsFile>(nx_textures, name));
    }
    const auto ounce_textures = MakeTextures(true);
    for (const char* name : {"OunceTextureLowLinear.dat", "OunceTextureLowSRGB.dat",
                             "OunceTextureMidLinear.dat", "OunceTextureMidSRGB.dat",
                             "OunceTextureHighLinear.dat", "OunceTextureHighSRGB.dat"}) {
        out->AddFile(std::make_shared<VectorVfsFile>(ounce_textures, name));
    }
    const auto shapes = MakeShapes();
    for (const char* name : {"ShapeHigh.dat", "ShapeMid.dat"}) {
        out->AddFile(std::make_shared<VectorVfsFile>(shapes, name));
    }
    return out;
}

VirtualDir AdaptSwitch1MiiModelForSwitch2(const VirtualDir& sw1_root) {
    if (!sw1_root) {
        return nullptr;
    }
    auto out = std::make_shared<VectorVfsDirectory>(sw1_root->GetFiles(),
                                                    sw1_root->GetSubdirectories(),
                                                    sw1_root->GetName());
    struct Alias {
        const char* ounce_name;
        const char* primary_nx;
        const char* fallback_nx;
    };
    constexpr std::array<Alias, 6> Aliases{{
        {"OunceTextureLowLinear.dat", "NXTextureLowLinear.dat", nullptr},
        {"OunceTextureLowSRGB.dat", "NXTextureLowSRGB.dat", nullptr},
        {"OunceTextureMidLinear.dat", "NXTextureMidLinear.dat", nullptr},
        {"OunceTextureMidSRGB.dat", "NXTextureMidSRGB.dat", nullptr},
        {"OunceTextureHighLinear.dat", "NXTextureHighLinear.dat", "NXTextureMidLinear.dat"},
        {"OunceTextureHighSRGB.dat", "NXTextureHighSRGB.dat", "NXTextureMidSRGB.dat"},
    }};
    for (const auto& alias : Aliases) {
        if (sw1_root->GetFile(alias.ounce_name) != nullptr) {
            continue;
        }
        auto src = sw1_root->GetFile(alias.primary_nx);
        if (!src && alias.fallback_nx != nullptr) {
            src = sw1_root->GetFile(alias.fallback_nx);
        }
        if (src) {
            out->AddFile(std::make_shared<OffsetVfsFile>(src, src->GetSize(), 0, alias.ounce_name));
        }
    }
    return out;
}

}
