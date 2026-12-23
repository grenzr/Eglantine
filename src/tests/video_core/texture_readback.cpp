// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <functional>
#include <memory>
#include <numeric>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/alignment.h"
#include "common/common_types.h"
#include "common/div_ceil.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/device_memory.h"
#include "core/gpu_dirty_memory_manager.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/kernel.h"
#include "core/memory.h"
#include "tests/core/system_test_context.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/memory_manager.h"
#include "video_core/pending_cpu_writes.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/surface.h"
#include "video_core/texture_cache/image_info.h"
#include "video_core/texture_cache/pending_download.h"
#include "video_core/texture_cache/util.h"
#include "video_core/textures/decoders.h"

namespace {

class NullRasterizer final : public VideoCore::RasterizerInterface {
public:
    void Draw(bool, u32) override {}
    void DrawTexture() override {}
    void Clear(u32) override {}
    void DispatchCompute() override {}
    void ResetCounter(VideoCommon::QueryType) override {}
    void Query(GPUVAddr, VideoCommon::QueryType, VideoCommon::QueryPropertiesFlags, u32,
               u32) override {}
    void BindGraphicsUniformBuffer(size_t, u32, GPUVAddr, u32) override {}
    void DisableGraphicsUniformBuffer(size_t, u32) override {}
    void SignalFence(std::function<void()>&&, bool) override {}
    void SyncOperation(std::function<void()>&&) override {}
    void SignalSyncPoint(u32) override {}
    void SignalReference() override {}
    void ReleaseFences(bool) override {}
    void FlushAll() override {}
    void FlushRegion(DAddr, u64, VideoCommon::CacheType) override {}
    bool MustFlushRegion(DAddr, u64, VideoCommon::CacheType) override {
        return false;
    }
    VideoCore::RasterizerDownloadArea GetFlushArea(DAddr addr, u64 size) override {
        return {addr, addr + size, false};
    }
    void InvalidateRegion(DAddr, u64, VideoCommon::CacheType) override {}
    void OnCacheInvalidation(DAddr, u64) override {}
    bool OnCPUWrite(DAddr, u64) override {
        return false;
    }
    void InvalidateGPUCache() override {}
    void UnmapMemory(DAddr, u64) override {}
    void ModifyGPUMemory(size_t, GPUVAddr, u64) override {}
    void FlushAndInvalidateRegion(DAddr, u64, VideoCommon::CacheType) override {}
    void WaitForIdle() override {}
    void FragmentBarrier() override {}
    void TiledCacheBarrier() override {}
    void FlushCommands() override {}
    void TickFrame() override {}
    Tegra::Engines::AccelerateDMAInterface& AccessAccelerateDMA() override {
        std::terminate();
    }
    void AccelerateInlineToMemory(GPUVAddr, size_t, std::span<const u8>) override {}
};

class TestMemory {
public:
    static constexpr DAddr DeviceBase = 0x10000;
    static constexpr VAddr ProcessBase = 0x4000;
    static constexpr GPUVAddr GpuBase = 0x1000000;
    static constexpr size_t MaxSize = 0x40000;

    TestMemory() {
        system.Initialize();
        process = std::make_unique<Kernel::KProcess>(system.Kernel());
        auto& table = process->GetPageTable().GetImpl();
        table.Resize(20, 12);
        backing = system.DeviceMemory().GetPointerFromRaw<u8>(0x100000);
        std::memset(backing, 0, MaxSize);
        const u64 raw = reinterpret_cast<uintptr_t>(backing) - ProcessBase;
        for (size_t page = 0; page < MaxSize / Core::DEVICE_PAGESIZE; ++page) {
            table.entries.GetAndFault((ProcessBase >> 12) + page)
                .Store(false, Common::PageType::Memory, 1, raw);
        }
        process->GetMemory().SetCurrentPageTable(*process);
        device_memory = std::make_unique<Tegra::MaxwellDeviceMemoryManager>(system.DeviceMemory());
        asid = device_memory->RegisterProcess(&process->GetMemory());
        device_memory->BindInterface(&rasterizer);
        device_memory->Map(DeviceBase, ProcessBase, MaxSize, asid);
        memory = std::make_unique<Tegra::MemoryManager>(system, *device_memory, 32, 1ULL << 31);
        memory->BindRasterizer(&rasterizer);
    }

    ~TestMemory() {
        memory.reset();
        if (device_memory) {
            device_memory->UnregisterProcess(asid);
        }
        device_memory.reset();
        if (process) {
            system.Kernel().UnregisterKernelObject(process.get());
        }
        process.reset();
    }

    void MapContiguous(GPUVAddr gpu_base, size_t size) {
        const size_t pages =
            Common::AlignUp(size, Core::DEVICE_PAGESIZE) / Core::DEVICE_PAGESIZE;
        REQUIRE(pages <= MaxSize / Core::DEVICE_PAGESIZE);
        for (size_t page = 0; page < pages; ++page) {
            memory->Map(gpu_base + page * Core::DEVICE_PAGESIZE,
                        DeviceBase + page * Core::DEVICE_PAGESIZE, Core::DEVICE_PAGESIZE,
                        Tegra::PTEKind::GENERIC_16BX2, false);
        }
    }

    void MapScattered(GPUVAddr gpu_base, size_t size) {
        const size_t pages =
            Common::AlignUp(size, Core::DEVICE_PAGESIZE) / Core::DEVICE_PAGESIZE;
        REQUIRE(pages <= MaxSize / Core::DEVICE_PAGESIZE);
        if (pages == 0) {
            return;
        }
        size_t multiplier = 1;
        while (std::gcd(multiplier, pages) != 1) {
            ++multiplier;
        }
        const size_t offset = pages > 1 ? pages / 3 : 0;
        for (size_t page = 0; page < pages; ++page) {
            const size_t device_page = (page * multiplier + offset) % pages;
            memory->Map(gpu_base + page * Core::DEVICE_PAGESIZE,
                        DeviceBase + device_page * Core::DEVICE_PAGESIZE,
                        Core::DEVICE_PAGESIZE, Tegra::PTEKind::GENERIC_16BX2, false);
        }
    }

    std::vector<u8> ReadGuest(GPUVAddr base, size_t size) const {
        std::vector<u8> result(size, 0);
        size_t offset = 0;
        while (offset < size) {
            const GPUVAddr address = base + offset;
            const size_t page_offset =
                static_cast<size_t>(address & (Core::DEVICE_PAGESIZE - 1));
            const size_t amount =
                (std::min)(size - offset, Core::DEVICE_PAGESIZE - page_offset);
            if (const auto device = memory->GpuToCpuAddress(address)) {
                if (const u8* source = device_memory->GetPointer<u8>(*device)) {
                    std::memcpy(result.data() + offset, source, amount);
                }
            }
            offset += amount;
        }
        return result;
    }

    void WriteGuest(GPUVAddr base, std::span<const u8> bytes) {
        size_t offset = 0;
        while (offset < bytes.size()) {
            const GPUVAddr address = base + offset;
            const size_t page_offset =
                static_cast<size_t>(address & (Core::DEVICE_PAGESIZE - 1));
            const size_t amount =
                (std::min)(bytes.size() - offset, Core::DEVICE_PAGESIZE - page_offset);
            const auto device = memory->GpuToCpuAddress(address);
            REQUIRE(device);
            u8* destination = device_memory->GetPointer<u8>(*device);
            REQUIRE(destination != nullptr);
            std::memcpy(destination, bytes.data() + offset, amount);
            offset += amount;
        }
    }

    ScopedSystemTestContext context;
    Core::System system;
    std::unique_ptr<Kernel::KProcess> process;
    NullRasterizer rasterizer;
    std::unique_ptr<Tegra::MaxwellDeviceMemoryManager> device_memory;
    std::unique_ptr<Tegra::MemoryManager> memory;
    Core::Asid asid{};
    u8* backing{};
};

void WirePending(VideoCommon::PendingCpuWrites& pending, Core::GPUDirtyMemoryManager& manager) {
    pending.SetCallbacks({
        .for_each =
            [&manager](const std::function<void(DAddr, size_t)>& callback) {
                manager.ForEachPending(callback);
            },
        .begin_readback = [&manager](DAddr address) { manager.BeginReadback(address); },
        .end_readback = [&manager] { manager.EndReadback(); },
        .generation = [&manager] { return manager.Generation(); },
    });
}

void Gap(Core::GPUDirtyMemoryManager& manager) {
    std::function<void(PAddr, size_t)> callback = [](PAddr, size_t) {};
    manager.Gather(callback);
    manager.ClearGathered();
}

void ReferenceSwizzle(const VideoCommon::ImageInfo& info, std::span<const u8> staging,
                      std::span<u8> guest) {
    const auto copies = VideoCommon::FullDownloadCopies(info);
    if (info.type == VideoCommon::ImageType::Linear) {
        const u32 bpp = VideoCore::Surface::BytesPerBlock(info.format);
        for (const auto& copy : copies) {
            const u32 row_length = copy.image_extent.width * bpp;
            const u32 guest_offset_x = copy.image_offset.x * bpp;
            for (u32 line = 0; line < copy.image_extent.height; ++line) {
                const u32 src_offset = line * info.pitch;
                const u32 guest_offset =
                    guest_offset_x + (copy.image_offset.y + line) * info.pitch;
                std::memcpy(guest.data() + guest_offset, staging.data() + src_offset,
                            row_length);
            }
        }
        return;
    }
    const auto offsets = VideoCommon::CalculateMipLevelOffsets(info);
    const auto sizes = VideoCommon::CalculateMipLevelSizes(info);
    const u32 layer_stride = VideoCommon::CalculateLayerStride(info);
    const u32 bpp = VideoCore::Surface::BytesPerBlock(info.format);
    const VideoCommon::Extent2D tile_size{VideoCore::Surface::DefaultBlockWidth(info.format),
                             VideoCore::Surface::DefaultBlockHeight(info.format)};
    for (const auto& copy : copies) {
        const s32 level = copy.image_subresource.base_level;
        const VideoCommon::Extent3D level_size = VideoCommon::MipSize(info.size, level);
        const VideoCommon::Extent3D num_tiles{
            Common::DivCeil(level_size.width, tile_size.width),
            Common::DivCeil(level_size.height, tile_size.height),
            level_size.depth,
        };
        const VideoCommon::Extent3D block = VideoCommon::MipBlockSize(info, level);
        const u32 host_bytes_per_layer =
            num_tiles.width * num_tiles.height * num_tiles.depth * bpp;
        for (s32 layer = 0; layer < info.resources.layers; ++layer) {
            const u32 guest_offset = offsets[level] + layer * layer_stride;
            const u32 src_offset = copy.buffer_offset + layer * host_bytes_per_layer;
            Tegra::Texture::SwizzleTexture(
                guest.subspan(guest_offset, sizes[level]), staging.subspan(src_offset), bpp,
                num_tiles.width, num_tiles.height, num_tiles.depth, block.height, block.depth, 1,
                info.native_tiling);
        }
    }
}

VideoCommon::ImageInfo BlockInfo(u32 width, u32 height) {
    VideoCommon::ImageInfo info;
    info.type = VideoCommon::ImageType::e2D;
    info.format = VideoCore::Surface::PixelFormat::A8B8G8R8_UNORM;
    info.size = {width, height, 1};
    info.resources = {.levels = 1, .layers = 1};
    info.block = {0, 1, 0};
    return info;
}

VideoCommon::ImageInfo PitchInfo(u32 width, u32 height, u32 pitch) {
    VideoCommon::ImageInfo info;
    info.type = VideoCommon::ImageType::Linear;
    info.format = VideoCore::Surface::PixelFormat::A8B8G8R8_UNORM;
    info.size = {width, height, 1};
    info.resources = {.levels = 1, .layers = 1};
    info.pitch = pitch;
    return info;
}

std::vector<u8> StagingBytes(size_t size, u8 start = 1) {
    std::vector<u8> bytes(size);
    for (size_t i = 0; i < size; ++i) {
        bytes[i] = static_cast<u8>(start + (i * 37 + i / 7) % 190);
    }
    return bytes;
}

void CheckTextureReadback(const VideoCommon::ImageInfo& info) {
    TestMemory memory;
    const size_t guest_size = VideoCommon::CalculateGuestSizeInBytes(info);
    const size_t unswizzled_size = VideoCommon::CalculateUnswizzledSizeBytes(info);
    memory.MapScattered(TestMemory::GpuBase, guest_size);
    const auto copies = VideoCommon::FullDownloadCopies(info);
    const auto staging = StagingBytes(unswizzled_size);
    constexpr u8 Sentinel = 0xFA;
    std::vector<u8> expected(guest_size, Sentinel);
    ReferenceSwizzle(info, staging, expected);
    size_t inside = expected.size();
    size_t padding = expected.size();
    for (size_t i = 0; i < expected.size(); ++i) {
        if (expected[i] != Sentinel) {
            if (inside == expected.size()) {
                inside = i;
            }
        } else if (padding == expected.size()) {
            padding = i;
        }
    }
    REQUIRE(inside < expected.size());
    REQUIRE(padding < expected.size());
    memory.WriteGuest(TestMemory::GpuBase, expected);
    Core::GPUDirtyMemoryManager manager;
    VideoCommon::PendingCpuWrites pending;
    WirePending(pending, manager);
    const auto write_byte = [&](size_t offset, u8 value) {
        const GPUVAddr gpu_address = TestMemory::GpuBase + offset;
        const auto device = memory.memory->GpuToCpuAddress(gpu_address);
        REQUIRE(device);
        manager.Collect(*device, 1);
        u8* pointer = memory.device_memory->GetPointer<u8>(*device);
        REQUIRE(pointer != nullptr);
        *pointer = value;
        expected[offset] = value;
    };
    write_byte(inside, static_cast<u8>(expected[inside] ^ 0x5A));
    write_byte(padding, static_cast<u8>(expected[padding] ^ 0x3C));
    Common::ScratchBuffer<u8> tmp;
    Common::ScratchBuffer<u8> mask;
    VideoCommon::SwizzleImage(*memory.memory, TestMemory::GpuBase, info, copies, staging, tmp,
                              &pending, nullptr, &mask);
    const auto actual = memory.ReadGuest(TestMemory::GpuBase, guest_size);
    CHECK(actual == expected);
}

}

TEST_CASE("Texture readback reports survive in owned bytes and padding", "[video_core][texture_readback]") {
    CheckTextureReadback(BlockInfo(130, 40));
    CheckTextureReadback(PitchInfo(200, 24, 1024));
}

TEST_CASE("Texture readback padding survives a gathered and cleared report",
          "[video_core][texture_readback]") {
    TestMemory memory;
    const auto info = BlockInfo(130, 40);
    const size_t guest_size = VideoCommon::CalculateGuestSizeInBytes(info);
    const size_t unswizzled_size = VideoCommon::CalculateUnswizzledSizeBytes(info);
    memory.MapScattered(TestMemory::GpuBase, guest_size);
    const auto copies = VideoCommon::FullDownloadCopies(info);
    const auto staging = StagingBytes(unswizzled_size);
    constexpr u8 Sentinel = 0xFA;
    std::vector<u8> expected(guest_size, Sentinel);
    ReferenceSwizzle(info, staging, expected);
    size_t padding = expected.size();
    for (size_t i = 0; i < expected.size(); ++i) {
        if (expected[i] == Sentinel) {
            padding = i;
            break;
        }
    }
    REQUIRE(padding < expected.size());
    memory.WriteGuest(TestMemory::GpuBase, expected);
    Core::GPUDirtyMemoryManager manager;
    VideoCommon::PendingCpuWrites pending;
    WirePending(pending, manager);
    const auto device = memory.memory->GpuToCpuAddress(TestMemory::GpuBase + padding);
    REQUIRE(device);
    manager.Collect(*device, 1);
    u8* pointer = memory.device_memory->GetPointer<u8>(*device);
    REQUIRE(pointer != nullptr);
    *pointer = 0x42;
    expected[padding] = 0x42;
    Gap(manager);
    Common::ScratchBuffer<u8> tmp;
    Common::ScratchBuffer<u8> mask;
    VideoCommon::SwizzleImage(*memory.memory, TestMemory::GpuBase, info, copies, staging, tmp,
                              &pending, nullptr, &mask);
    CHECK(memory.ReadGuest(TestMemory::GpuBase, guest_size) == expected);
}

TEST_CASE("Texture readback skips writes recorded against a queued download",
          "[video_core][texture_readback]") {
    TestMemory memory;
    const auto info = BlockInfo(130, 40);
    const size_t guest_size = VideoCommon::CalculateGuestSizeInBytes(info);
    const size_t unswizzled_size = VideoCommon::CalculateUnswizzledSizeBytes(info);
    memory.MapContiguous(TestMemory::GpuBase, guest_size);
    const auto copies = VideoCommon::FullDownloadCopies(info);
    const auto staging = StagingBytes(unswizzled_size);
    constexpr u8 Sentinel = 0xFA;
    std::vector<u8> expected(guest_size, Sentinel);
    ReferenceSwizzle(info, staging, expected);
    size_t inside = expected.size();
    for (size_t i = 0; i < expected.size(); ++i) {
        if (expected[i] != Sentinel) {
            inside = i;
            break;
        }
    }
    REQUIRE(inside < expected.size());
    memory.WriteGuest(TestMemory::GpuBase, expected);
    Core::GPUDirtyMemoryManager manager;
    VideoCommon::PendingCpuWrites pending;
    WirePending(pending, manager);
    struct DummyImage {};
    VideoCommon::PendingImageDownload<DummyImage> download{
        true, 0, Common::SlotId{1}, nullptr, TestMemory::DeviceBase, guest_size, std::nullopt};
    std::vector<VideoCommon::PendingImageDownload<DummyImage>> downloads;
    downloads.push_back(std::move(download));
    VideoCommon::PendingImageDownload<DummyImage> untouched{
        true, 0, Common::SlotId{2}, nullptr, TestMemory::DeviceBase + guest_size, 0x1000,
        std::nullopt};
    downloads.push_back(std::move(untouched));
    const GPUVAddr write_gpu = TestMemory::GpuBase + inside;
    const auto device = memory.memory->GpuToCpuAddress(write_gpu);
    REQUIRE(device);
    manager.Collect(*device, 1);
    u8* pointer = memory.device_memory->GetPointer<u8>(*device);
    REQUIRE(pointer != nullptr);
    *pointer = static_cast<u8>(expected[inside] ^ 0x77);
    expected[inside] = *pointer;
    Gap(manager);
    VideoCommon::RecordPendingImageDownloadWrites(downloads, *device, 1);
    REQUIRE(downloads[0].written_ranges.has_value());
    REQUIRE_FALSE(downloads[1].written_ranges.has_value());
    Common::ScratchBuffer<u8> tmp;
    Common::ScratchBuffer<u8> mask;
    const auto* skip = &*downloads[0].written_ranges;
    VideoCommon::SwizzleImage(*memory.memory, TestMemory::GpuBase, info, copies, staging, tmp,
                              &pending, skip, &mask);
    CHECK(memory.ReadGuest(TestMemory::GpuBase, guest_size) == expected);
}

TEST_CASE("Scattered queued downloads record writes anywhere", "[video_core][texture_readback]") {
    struct DummyImage {};
    std::vector<VideoCommon::PendingImageDownload<DummyImage>> downloads(2);
    downloads[0].SetTarget(0x10000, 0x2000, false);
    downloads[1].SetTarget(0x10000, 0x2000, true);
    VideoCommon::RecordPendingImageDownloadWrites(downloads, 0x900000, 64);
    CHECK_FALSE(downloads[0].written_ranges.has_value());
    REQUIRE(downloads[1].written_ranges.has_value());
    CHECK(downloads[1].written_ranges->Intersects(0x900000, 64));
}

TEST_CASE("A repeated download keeps only the writes made after the last one was queued",
          "[video_core][texture_readback]") {
    struct DummyImage {};
    using Download = VideoCommon::PendingImageDownload<DummyImage>;
    Common::SlotVector<DummyImage> images;
    const auto id = images.insert();
    const auto queue = [id](std::vector<Download>& downloads) {
        Download download{true, 0, id};
        download.SetTarget(0x10000, 0x2000, false);
        downloads.push_back(std::move(download));
    };
    std::vector<Download> downloads;
    queue(downloads);
    VideoCommon::RecordPendingImageDownloadWrites(downloads, 0x10000, 64);
    queue(downloads);
    SECTION("no later write") {
        REQUIRE(VideoCommon::DeduplicatePendingImageDownloads(downloads, images) == 1);
        CHECK_FALSE(downloads[0].written_ranges.has_value());
    }
    SECTION("a later write") {
        VideoCommon::RecordPendingImageDownloadWrites(downloads, 0x10100, 64);
        REQUIRE(VideoCommon::DeduplicatePendingImageDownloads(downloads, images) == 1);
        REQUIRE(downloads[0].written_ranges.has_value());
        CHECK_FALSE(downloads[0].written_ranges->Intersects(0x10000, 64));
        CHECK(downloads[0].written_ranges->Intersects(0x10100, 64));
    }
}

TEST_CASE("Texture download queued after a cpu write lands in full",
          "[video_core][texture_readback]") {
    TestMemory memory;
    const auto info = BlockInfo(130, 40);
    const size_t guest_size = VideoCommon::CalculateGuestSizeInBytes(info);
    const size_t unswizzled_size = VideoCommon::CalculateUnswizzledSizeBytes(info);
    memory.MapContiguous(TestMemory::GpuBase, guest_size);
    const auto copies = VideoCommon::FullDownloadCopies(info);
    const auto staging = StagingBytes(unswizzled_size);
    constexpr u8 Sentinel = 0xFA;
    std::vector<u8> gpu_data(guest_size, Sentinel);
    ReferenceSwizzle(info, staging, gpu_data);
    size_t inside = gpu_data.size();
    for (size_t i = 0; i < gpu_data.size(); ++i) {
        if (gpu_data[i] != Sentinel) {
            inside = i;
            break;
        }
    }
    REQUIRE(inside < gpu_data.size());
    memory.WriteGuest(TestMemory::GpuBase, gpu_data);
    Core::GPUDirtyMemoryManager manager;
    VideoCommon::PendingCpuWrites pending;
    WirePending(pending, manager);
    const auto device = memory.memory->GpuToCpuAddress(TestMemory::GpuBase + inside);
    REQUIRE(device);
    manager.Collect(*device, 1);
    u8* pointer = memory.device_memory->GetPointer<u8>(*device);
    REQUIRE(pointer != nullptr);
    *pointer = static_cast<u8>(gpu_data[inside] ^ 0x33);
    Gap(manager);
    struct DummyImage {};
    std::vector<VideoCommon::PendingImageDownload<DummyImage>> downloads;
    downloads.push_back({true, 0, Common::SlotId{1}, nullptr, TestMemory::DeviceBase,
                         guest_size, std::nullopt});
    Common::ScratchBuffer<u8> tmp;
    Common::ScratchBuffer<u8> mask;
    VideoCommon::SwizzleImage(*memory.memory, TestMemory::GpuBase, info, copies, staging, tmp,
                              &pending, nullptr, &mask);
    CHECK(memory.ReadGuest(TestMemory::GpuBase, guest_size) == gpu_data);
}

TEST_CASE("SwizzleImage matches the owned-byte layout for formats, mips and layers",
          "[video_core][texture_readback]") {
    TestMemory memory;
    const std::array formats{
        VideoCore::Surface::PixelFormat::A8B8G8R8_UNORM,
        VideoCore::Surface::PixelFormat::R8_UNORM,
        VideoCore::Surface::PixelFormat::R16G16B16A16_FLOAT,
        VideoCore::Surface::PixelFormat::BC1_RGBA_UNORM,
    };
    for (const auto format : formats) {
        for (const bool native : {false, true}) {
            CAPTURE(format, native);
            VideoCommon::ImageInfo info;
            info.type = VideoCommon::ImageType::e2D;
            info.format = format;
            info.size = {37, 23, 1};
            info.resources = {.levels = 3, .layers = 2};
            info.block = {0, 1, 0};
            info.native_tiling = native;
            info.layer_stride = VideoCommon::CalculateLayerStride(info);
            const size_t guest_size = VideoCommon::CalculateGuestSizeInBytes(info);
            const size_t unswizzled_size = VideoCommon::CalculateUnswizzledSizeBytes(info);
            memory.MapScattered(TestMemory::GpuBase, guest_size);
            const auto copies = VideoCommon::FullDownloadCopies(info);
            const auto staging = StagingBytes(unswizzled_size);
            std::vector<u8> expected(guest_size, 0);
            std::vector<u8> initial(guest_size, 0);
            memory.WriteGuest(TestMemory::GpuBase, initial);
            ReferenceSwizzle(info, staging, expected);
            VideoCommon::PendingCpuWrites pending;
            Common::ScratchBuffer<u8> tmp;
            Common::ScratchBuffer<u8> mask;
            VideoCommon::SwizzleImage(*memory.memory, TestMemory::GpuBase, info, copies, staging,
                                      tmp, &pending, nullptr, &mask);
            CHECK(memory.ReadGuest(TestMemory::GpuBase, guest_size) == expected);
        }
    }
}

TEST_CASE("Texture readback never writes padding over a cleared cpu write",
          "[video_core][texture_readback]") {
    TestMemory memory;
    const auto info = BlockInfo(130, 40);
    const size_t guest_size = VideoCommon::CalculateGuestSizeInBytes(info);
    const size_t unswizzled_size = VideoCommon::CalculateUnswizzledSizeBytes(info);
    memory.MapScattered(TestMemory::GpuBase, guest_size);
    const auto copies = VideoCommon::FullDownloadCopies(info);
    const auto staging = StagingBytes(unswizzled_size);
    constexpr u8 Sentinel = 0xFA;
    std::vector<u8> expected(guest_size, Sentinel);
    ReferenceSwizzle(info, staging, expected);
    size_t padding = expected.size();
    for (size_t i = 0; i < expected.size(); ++i) {
        if (expected[i] == Sentinel) {
            padding = i;
            break;
        }
    }
    REQUIRE(padding < expected.size());
    memory.WriteGuest(TestMemory::GpuBase, expected);
    const auto device = memory.memory->GpuToCpuAddress(TestMemory::GpuBase + padding);
    REQUIRE(device);
    const DAddr padding_device = *device;
    const DAddr padding_page =
        Common::AlignDown(padding_device, Core::DEVICE_PAGESIZE);
    Core::GPUDirtyMemoryManager manager;
    manager.Collect(padding_device, 1);
    Gap(manager);
    VideoCommon::PendingCpuWrites pending;
    bool injected = false;
    pending.SetCallbacks({
        .for_each =
            [&manager](const std::function<void(DAddr, size_t)>& callback) {
                manager.ForEachPending(callback);
            },
        .begin_readback =
            [&](DAddr address) {
                manager.BeginReadback(address);
                if (!injected && address == padding_page) {
                    injected = true;
                    u8* pointer = memory.device_memory->GetPointer<u8>(padding_device);
                    REQUIRE(pointer != nullptr);
                    *pointer = 0x42;
                    expected[padding] = 0x42;
                }
            },
        .end_readback = [&manager] { manager.EndReadback(); },
        .generation = [&manager] { return manager.Generation(); },
    });
    Common::ScratchBuffer<u8> tmp;
    Common::ScratchBuffer<u8> mask;
    VideoCommon::SwizzleImage(*memory.memory, TestMemory::GpuBase, info, copies, staging, tmp,
                              &pending, nullptr, &mask);
    CHECK(injected);
    CHECK(memory.ReadGuest(TestMemory::GpuBase, guest_size) == expected);
}

TEST_CASE("Two readback readers and a cpu writer lose no writes",
          "[video_core][texture_readback]") {
    constexpr DAddr PageA = 0x10000;
    constexpr DAddr PageB = 0x20000;
    constexpr u32 Rounds = 10000;
    Core::GPUDirtyMemoryManager manager;
    VideoCommon::PendingCpuWrites pending;
    WirePending(pending, manager);
    std::array<u8, 64> memory_a{};
    std::array<u8, 64> memory_b{};
    std::atomic<u32> read_go{};
    std::atomic<u32> done_a{};
    std::atomic<u32> done_b{};
    const auto make_reader = [&](DAddr page, std::array<u8, 64>& memory, bool textured,
                                 std::atomic<u32>& done) {
        std::array<u8, 64>* memory_ptr = &memory;
        std::atomic<u32>* done_ptr = &done;
        return std::thread([&, page, textured, memory_ptr, done_ptr] {
            std::array<u8, 6> gpu_data{};
            std::array<u8, 6> mask{};
            mask.fill(1);
            if (textured) {
                mask[4] = 0;
            }
            const auto write = [&](DAddr address, const u8* data, size_t size) {
                std::memcpy(memory_ptr->data() + (address - page), data, size);
            };
            for (u32 round = 0; round < Rounds; ++round) {
                while (read_go.load(std::memory_order_acquire) != round + 1) {
                    std::this_thread::yield();
                }
                pending.Write(page, gpu_data, textured ? mask.data() : nullptr, nullptr, write);
                done_ptr->store(round + 1, std::memory_order_release);
            }
        });
    };
    std::thread reader_a = make_reader(PageA, memory_a, false, done_a);
    std::thread reader_b = make_reader(PageB, memory_b, true, done_b);
    u32 lost = 0;
    for (u32 round = 0; round < Rounds; ++round) {
        if (round != 0) {
            Gap(manager);
        }
        memory_a[5] = 0;
        memory_b[5] = 0;
        read_go.store(round + 1, std::memory_order_release);
        for (u32 spin = 0; spin < round % 256; ++spin) {
            std::atomic_signal_fence(std::memory_order_seq_cst);
        }
        manager.Collect(PageA, 8);
        memory_a[5] = 0x5A;
        manager.Collect(PageB, 8);
        memory_b[5] = 0x5A;
        while (done_a.load(std::memory_order_acquire) != round + 1 ||
               done_b.load(std::memory_order_acquire) != round + 1) {
            std::this_thread::yield();
        }
        if (memory_a[5] != 0x5A || memory_b[5] != 0x5A) {
            ++lost;
        }
    }
    reader_a.join();
    reader_b.join();
    INFO("lost writes: " << lost << " of " << Rounds);
    REQUIRE(lost == 0);
}

TEST_CASE("Pitch linear downloads leave the bytes between the rows alone",
          "[video_core][texture_readback]") {
    constexpr size_t RowBytes = 200 * 4;
    constexpr size_t Pitch = 1024;
    constexpr size_t Rows = 24;
    constexpr size_t Size = Pitch * (Rows + 2);
    TestMemory memory;
    memory.MapScattered(TestMemory::GpuBase, Size);
    const std::vector<u8> before(Size, 0xFA);
    memory.WriteGuest(TestMemory::GpuBase, before);
    std::vector<u8> staging(Size, 0xEE);
    const auto texels = StagingBytes(Size);
    auto expected = before;
    for (size_t row = 0; row < Rows; ++row) {
        std::memcpy(staging.data() + row * Pitch, texels.data() + row * Pitch, RowBytes);
        std::memcpy(expected.data() + row * Pitch, texels.data() + row * Pitch, RowBytes);
    }
    VideoCommon::BufferImageCopy copy{};
    copy.buffer_size = Size;
    copy.buffer_row_length = Pitch / 4;
    copy.buffer_image_height = Rows + 2;
    copy.image_extent = {200, static_cast<u32>(Rows), 1};
    const auto rows = VideoCommon::MakeDownloadedRows(
        VideoCore::Surface::PixelFormat::A8B8G8R8_UNORM, copy);
    REQUIRE(rows.row_bytes == RowBytes);
    REQUIRE(rows.pitch == Pitch);
    REQUIRE(rows.count == Rows);
    Core::GPUDirtyMemoryManager manager;
    VideoCommon::PendingCpuWrites pending;
    WirePending(pending, manager);
    const size_t reported = 5 * Pitch + 64;
    const auto reported_device = memory.memory->GpuToCpuAddress(TestMemory::GpuBase + reported);
    REQUIRE(reported_device);
    manager.Collect(*reported_device, 64);
    std::memcpy(expected.data() + reported, before.data() + reported, 64);
    const size_t skipped = 9 * Pitch + 128;
    const auto skipped_device = memory.memory->GpuToCpuAddress(TestMemory::GpuBase + skipped);
    REQUIRE(skipped_device);
    Common::RangeSet<DAddr> skip;
    skip.Add(*skipped_device, 32);
    std::memcpy(expected.data() + skipped, before.data() + skipped, 32);
    VideoCommon::WriteDownloadedRows(*memory.memory, pending, TestMemory::GpuBase, staging, rows,
                                     &skip);
    CHECK(memory.ReadGuest(TestMemory::GpuBase, Size) == expected);
}

TEST_CASE("Downloaded rows follow the block size of the format", "[video_core][texture_readback]") {
    VideoCommon::BufferImageCopy copy{};
    copy.image_extent = {10, 6, 1};
    const auto tight =
        VideoCommon::MakeDownloadedRows(VideoCore::Surface::PixelFormat::BC1_RGBA_UNORM, copy);
    CHECK(tight.row_bytes == 3 * 8);
    CHECK(tight.pitch == 3 * 8);
    CHECK(tight.count == 2);
    copy.buffer_row_length = 32;
    const auto wide =
        VideoCommon::MakeDownloadedRows(VideoCore::Surface::PixelFormat::BC1_RGBA_UNORM, copy);
    CHECK(wide.row_bytes == 3 * 8);
    CHECK(wide.pitch == 8 * 8);
}
