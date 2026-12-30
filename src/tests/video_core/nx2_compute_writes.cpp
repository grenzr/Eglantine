// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstddef>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "shader_recompiler/shader_info.h"
#include "video_core/nx2.h"
#include "video_core/nx2_compute_writes.h"

namespace {

using VideoCommon::Nx2ComputeWrites::Schema;
using VideoCommon::Nx2ComputeWrites::Lookup;
using VideoCommon::Nx2ComputeWrites::Publish;

Shader::Info StorageAndImageInfo() {
    Shader::Info info{};
    Shader::StorageBufferDescriptor plain{};
    plain.cbuf_index = 0;
    plain.cbuf_offset = 0x20;
    plain.count = 1;
    plain.is_written = true;
    info.storage_buffers_descriptors.push_back(plain);
    Shader::StorageBufferDescriptor atomic{};
    atomic.cbuf_index = 3;
    atomic.cbuf_offset = 0x40;
    atomic.count = 1;
    atomic.is_written = false;
    atomic.is_atomic_target = true;
    atomic.indirect_offset = 0x80;
    info.storage_buffers_descriptors.push_back(atomic);
    Shader::StorageBufferDescriptor read_only{};
    read_only.cbuf_index = 1;
    read_only.cbuf_offset = 0x10;
    read_only.count = 1;
    info.storage_buffers_descriptors.push_back(read_only);
    Shader::ImageDescriptor image{};
    image.is_written = true;
    image.cbuf_index = 2;
    image.cbuf_offset = 0x50;
    image.count = 1;
    image.size_shift = 3;
    info.image_descriptors.push_back(image);
    Shader::ImageBufferDescriptor buffer_image{};
    buffer_image.is_written = true;
    buffer_image.cbuf_index = 4;
    buffer_image.cbuf_offset = 0x60;
    buffer_image.count = 1;
    buffer_image.size_shift = 2;
    info.image_buffer_descriptors.push_back(buffer_image);
    return info;
}

}

TEST_CASE("Nx2 compute writes schema stores written storage and image descriptors",
          "[video_core][nx2_compute_writes]") {
    constexpr u64 AddressSpace = 0x101;
    constexpr u64 Code = 0x316c4bd000;
    constexpr u64 Map = 0x115e;
    const Shader::Info info = StorageAndImageInfo();
    Publish(AddressSpace, Code, Map, info, true, false);
    Schema schema{};
    REQUIRE(Lookup(AddressSpace, Code, Map, schema));
    CHECK(schema.placeable);
    REQUIRE(schema.count == 2);
    CHECK(schema.slots[0].cbuf_index == 0);
    CHECK(schema.slots[0].cbuf_offset == 0x20);
    CHECK(schema.slots[0].indirect_offset == ~0U);
    CHECK(schema.slots[1].cbuf_index == 3);
    CHECK(schema.slots[1].cbuf_offset == 0x40);
    CHECK(schema.slots[1].indirect_offset == 0x80);
    REQUIRE(schema.image_count == 2);
    CHECK(schema.images[0].cbuf_index == 2);
    CHECK(schema.images[0].cbuf_offset == 0x50);
    CHECK(schema.images[0].size_shift == 3);
    CHECK(schema.images[1].cbuf_index == 4);
    CHECK(schema.images[1].cbuf_offset == 0x60);
    CHECK(schema.images[1].size_shift == 2);
    Schema other{};
    CHECK_FALSE(Lookup(AddressSpace, Code, Map + 1, other));
    const u64 generation = VideoCommon::Nx2ComputeWrites::Generation();
    VideoCommon::Nx2ComputeWrites::InvalidateAll();
    CHECK(VideoCommon::Nx2ComputeWrites::Generation() == generation + 1);
    CHECK_FALSE(Lookup(AddressSpace, Code, Map, other));
    Publish(AddressSpace, Code, Map, info, true, false);
    REQUIRE(Lookup(AddressSpace, Code, Map, schema));
    CHECK(schema.placeable);
}

TEST_CASE("Nx2 compute writes schema falls back for unsafe shaders and descriptors",
          "[video_core][nx2_compute_writes]") {
    constexpr u64 AddressSpace = 0x102;
    constexpr u64 Code = 0x316cebd000;
    constexpr u64 Map = 0x1160;
    Shader::Info info = StorageAndImageInfo();
    SECTION("null slots and mapping-sized stages publish unplaceable schemas") {
        Publish(AddressSpace, Code, Map, info, false, false);
        Schema schema{};
        REQUIRE(Lookup(AddressSpace, Code, Map, schema));
        CHECK_FALSE(schema.placeable);
        Publish(AddressSpace, Code, Map, info, true, true);
        REQUIRE(Lookup(AddressSpace, Code, Map, schema));
        CHECK_FALSE(schema.placeable);
    }
    SECTION("global stores and atomics publish unplaceable schemas") {
        auto unsafe = info;
        unsafe.stores_global_memory = true;
        Publish(AddressSpace, Code, Map, unsafe, true, false);
        Schema schema{};
        REQUIRE(Lookup(AddressSpace, Code, Map, schema));
        CHECK_FALSE(schema.placeable);
        unsafe = info;
        unsafe.global_atomics = 1;
        Publish(AddressSpace, Code, Map, unsafe, true, false);
        REQUIRE(Lookup(AddressSpace, Code, Map, schema));
        CHECK_FALSE(schema.placeable);
        unsafe = info;
        unsafe.stores_raw_global_memory = true;
        Publish(AddressSpace, Code, Map, unsafe, true, false);
        REQUIRE(Lookup(AddressSpace, Code, Map, schema));
        CHECK_FALSE(schema.placeable);
        unsafe = info;
        unsafe.raw_global_table_ssbo = true;
        Publish(AddressSpace, Code, Map, unsafe, true, false);
        REQUIRE(Lookup(AddressSpace, Code, Map, schema));
        CHECK_FALSE(schema.placeable);
        unsafe = info;
        unsafe.is_task = true;
        Publish(AddressSpace, Code, Map, unsafe, true, false);
        REQUIRE(Lookup(AddressSpace, Code, Map, schema));
        CHECK_FALSE(schema.placeable);
    }
    SECTION("storage atomics and typeless image writes stay placeable") {
        auto safe = info;
        safe.uses_atomic_f32_add = true;
        safe.uses_atomic_f16x2_add = true;
        safe.uses_atomic_s32_max = true;
        safe.uses_atomic_image_u32 = true;
        safe.uses_typeless_image_writes = true;
        Publish(AddressSpace, Code, Map, safe, true, false);
        Schema schema{};
        REQUIRE(Lookup(AddressSpace, Code, Map, schema));
        CHECK(schema.placeable);
    }
    SECTION("unbounded descriptors publish unplaceable schemas") {
        auto bad = info;
        bad.storage_buffers_descriptors[0].count = 2;
        Publish(AddressSpace, Code, Map, bad, true, false);
        Schema schema{};
        REQUIRE(Lookup(AddressSpace, Code, Map, schema));
        CHECK_FALSE(schema.placeable);
        bad = info;
        bad.storage_buffers_descriptors[0].cbuf_index = 8;
        Publish(AddressSpace, Code, Map, bad, true, false);
        REQUIRE(Lookup(AddressSpace, Code, Map, schema));
        CHECK_FALSE(schema.placeable);
        bad = info;
        bad.image_descriptors[0].handle_program = 1;
        Publish(AddressSpace, Code, Map, bad, true, false);
        REQUIRE(Lookup(AddressSpace, Code, Map, schema));
        CHECK_FALSE(schema.placeable);
    }
}

TEST_CASE("Nx2 sparse union accepts contiguous sparse regions and rejects gaps",
          "[video_core][nx2_compute_writes]") {
    const auto saved = Tegra::Nx2SnapshotSparse();
    const u64 saved_low = Tegra::g_nx2_sparse_low.load();
    const u64 saved_high = Tegra::g_nx2_sparse_high.load();
    if (saved.low != ~u64{0} || saved.high != 0) {
        Tegra::g_nx2_sparse_low.store(~u64{0});
        Tegra::g_nx2_sparse_high.store(0);
        Tegra::Nx2ClearSparseRegions();
    }
    Tegra::Nx2SparseRegionTiled(0x100000, 0x1000, 0x1000);
    Tegra::Nx2SparseRegionTiled(0x101000, 0x1000, 0x1000);
    Tegra::Nx2SparseRegionTiled(0x104000, 0x1000, 0x1000);
    CHECK(Tegra::Nx2InSparseRegionUnion(0x100000, 0x1000));
    CHECK(Tegra::Nx2InSparseRegionUnion(0x100800, 0x1000));
    CHECK(Tegra::Nx2InSparseRegionUnion(0x100000, 0x2000));
    CHECK_FALSE(Tegra::Nx2InSparseRegionUnion(0x100800, 0x2000));
    CHECK_FALSE(Tegra::Nx2InSparseRegionUnion(0x0fffff, 2));
    CHECK(Tegra::Nx2InSparseRegionUnion(0x104000, 0x1000));
    CHECK_FALSE(Tegra::Nx2InSparseRegionUnion(0x102000, 0x1000));
    Tegra::Nx2RestoreSparse(saved);
    Tegra::g_nx2_sparse_low.store(saved_low);
    Tegra::g_nx2_sparse_high.store(saved_high);
}
