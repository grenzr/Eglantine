// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "video_core/clean_inval_table.h"
#include "video_core/nx2.h"
#include "video_core/page_filter.h"

namespace {

constexpr u64 PageSize = u64{1} << 12;

struct WrittenPagesReset {
    WrittenPagesReset() {
        Tegra::Nx2ClearGpuWrittenPages();
    }
    ~WrittenPagesReset() {
        Tegra::Nx2ClearGpuWrittenPages();
    }
};

}

TEST_CASE("PageFilter generation advances only for newly marked pages",
          "[video_core][clean_inval_table]") {
    VideoCommon::PageFilter filter;
    CHECK(filter.Generation() == 0);
    CHECK_FALSE(filter.Any(0x1000, PageSize));
    filter.Mark(0, 0);
    CHECK(filter.Generation() == 0);

    filter.Mark(0x1000, 1);
    CHECK(filter.Generation() == 1);
    CHECK(filter.Any(0x1000, 1));
    filter.Mark(0x1000, PageSize);
    CHECK(filter.Generation() == 1);

    filter.Mark(PageSize * 2 - 1, 2);
    CHECK(filter.Generation() == 2);
    CHECK(filter.Any(PageSize * 2, 1));
    filter.Mark(PageSize, PageSize * 2);
    CHECK(filter.Generation() == 2);

    filter.Mark(u64{1} << 36, 1);
    const u64 overflow_generation = filter.Generation();
    CHECK(overflow_generation == 3);
    CHECK(filter.Any(0, 1));
    CHECK(filter.Any(u64{1} << 36, 1));
    filter.Mark(u64{1} << 36, 1);
    CHECK(filter.Generation() == overflow_generation);
    CHECK_FALSE(filter.Any(0, 0));
}

TEST_CASE("GPU-written generation advances only for new pages and clears",
          "[video_core][clean_inval_table]") {
    WrittenPagesReset reset;
    const u64 start = Tegra::Nx2GpuWrittenGeneration();
    Tegra::Nx2MarkGpuWritten(0x4000, PageSize);
    CHECK(Tegra::Nx2GpuWrittenGeneration() == start + 1);
    Tegra::Nx2MarkGpuWritten(0x4000, PageSize);
    CHECK(Tegra::Nx2GpuWrittenGeneration() == start + 1);
    Tegra::Nx2MarkGpuWritten(0x8000, 1);
    CHECK(Tegra::Nx2GpuWrittenGeneration() == start + 2);
    Tegra::Nx2MarkGpuWritten(0x4000, PageSize * 5);
    CHECK(Tegra::Nx2GpuWrittenGeneration() == start + 3);
    Tegra::Nx2MarkGpuWritten(0x4000, PageSize * 5);
    CHECK(Tegra::Nx2GpuWrittenGeneration() == start + 3);
    Tegra::Nx2MarkGpuWritten(0xA000, 0);
    CHECK(Tegra::Nx2GpuWrittenGeneration() == start + 3);
    Tegra::Nx2ClearGpuWrittenPages();
    CHECK(Tegra::Nx2GpuWrittenGeneration() == start + 4);
    CHECK_FALSE(Tegra::Nx2MayBeGpuWritten(0x4000, PageSize));
}

TEST_CASE("Clean invalidation table keys entries by epoch and page",
          "[video_core][clean_inval_table]") {
    VideoCommon::CleanInvalTable table;
    VideoCommon::CleanInvalGenerations generations{
        .pipeline = 1,
        .texture = 2,
        .query = 3,
        .gpu_written = 4,
    };
    table.Sync(generations);
    const u32 first_epoch = table.Epoch();
    constexpr DAddr first = 0x123;
    CHECK_FALSE(table.Contains(first));
    table.Insert(first);
    CHECK(table.Contains(first));

    const auto slot = [](DAddr page) {
        return static_cast<size_t>((page ^ (page >> 7)) &
                                   (VideoCommon::CleanInvalTable::TableSize - 1));
    };
    DAddr colliding = first + 1;
    while (slot(colliding) != slot(first)) {
        ++colliding;
    }
    table.Insert(colliding);
    CHECK(table.Contains(colliding));
    CHECK_FALSE(table.Contains(first));

    table.Sync(generations);
    CHECK(table.Epoch() == first_epoch);
    CHECK(table.Contains(colliding));

    generations.texture++;
    table.Sync(generations);
    CHECK(table.Epoch() != first_epoch);
    CHECK_FALSE(table.Contains(colliding));
    table.Insert(colliding);
    CHECK(table.Contains(colliding));

    generations.gpu_written++;
    table.Sync(generations);
    CHECK_FALSE(table.Contains(colliding));
}

TEST_CASE("Page filter and GPU-write generation changes invalidate clean entries",
          "[video_core][clean_inval_table]") {
    WrittenPagesReset reset;
    VideoCommon::PageFilter pipeline;
    VideoCommon::PageFilter texture;
    VideoCommon::PageFilter query;
    VideoCommon::CleanInvalTable table;
    const auto sync = [&] {
        table.Sync(VideoCommon::CleanInvalGenerations{
            .pipeline = pipeline.Generation(),
            .texture = texture.Generation(),
            .query = query.Generation(),
            .gpu_written = Tegra::Nx2GpuWrittenGeneration(),
        });
    };
    constexpr DAddr address = 0x12000;
    constexpr DAddr page = address >> 12;
    sync();
    CHECK_FALSE(table.Contains(page));
    table.Insert(page);
    CHECK(table.Contains(page));

    texture.Mark(address, 1);
    sync();
    CHECK_FALSE(table.Contains(page));
    table.Insert(page);
    CHECK(table.Contains(page));

    pipeline.Mark(address, 1);
    sync();
    CHECK_FALSE(table.Contains(page));
    table.Insert(page);
    CHECK(table.Contains(page));

    query.Mark(address, 1);
    sync();
    CHECK_FALSE(table.Contains(page));
    table.Insert(page);
    CHECK(table.Contains(page));

    Tegra::Nx2MarkGpuWritten(address, 1);
    sync();
    CHECK_FALSE(table.Contains(page));
}
