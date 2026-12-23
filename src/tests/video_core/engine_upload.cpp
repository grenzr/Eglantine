// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cstring>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/core.h"
#include "core/device_memory.h"
#include "tests/core/system_test_context.h"
#include "video_core/engines/engine_upload.h"
#include "video_core/engines/maxwell_dma.h"
#include "video_core/memory_manager.h"
#include "video_core/rasterizer_interface.h"

namespace {

class RecordingRasterizer final : public VideoCore::RasterizerInterface {
public:
    struct Write {
        GPUVAddr address{};
        std::vector<u8> bytes;
    };

    std::vector<Write> writes;

    void Draw(bool, u32) override {}
    void DrawTexture() override {}
    void Clear(u32) override {}
    void DispatchCompute() override {}
    void ResetCounter(VideoCommon::QueryType) override {}
    void Query(GPUVAddr, VideoCommon::QueryType, VideoCommon::QueryPropertiesFlags, u32,
               u32) override {}
    void BindGraphicsUniformBuffer(size_t, u32, GPUVAddr, u32) override {}
    void DisableGraphicsUniformBuffer(size_t, u32) override {}
    void SignalFence(std::function<void()>&& func, bool) override { func(); }
    void SyncOperation(std::function<void()>&& func) override { func(); }
    void SignalSyncPoint(u32) override {}
    void SignalReference() override {}
    void ReleaseFences(bool) override {}
    void FlushAll() override {}
    void FlushRegion(DAddr, u64, VideoCommon::CacheType) override {}
    bool MustFlushRegion(DAddr, u64, VideoCommon::CacheType) override { return false; }
    VideoCore::RasterizerDownloadArea GetFlushArea(DAddr addr, u64 size) override {
        return {addr, addr + size, false};
    }
    void InvalidateRegion(DAddr, u64, VideoCommon::CacheType) override {}
    void OnCacheInvalidation(PAddr, u64) override {}
    bool OnCPUWrite(PAddr, u64) override { return false; }
    void InvalidateGPUCache() override {}
    void UnmapMemory(DAddr, u64) override {}
    void ModifyGPUMemory(size_t, GPUVAddr, u64) override {}
    void FlushAndInvalidateRegion(DAddr, u64, VideoCommon::CacheType) override {}
    void WaitForIdle() override {}
    void FragmentBarrier() override {}
    void TiledCacheBarrier() override {}
    void FlushCommands() override {}
    void TickFrame() override {}
    Tegra::Engines::AccelerateDMAInterface& AccessAccelerateDMA() override { return dma; }
    void AccelerateInlineToMemory(GPUVAddr address, size_t copy_size,
                                  std::span<const u8> memory) override {
        writes.push_back(Write{address, std::vector<u8>(memory.begin(), memory.begin() + copy_size)});
    }

private:
    class NoDma final : public Tegra::Engines::AccelerateDMAInterface {
    public:
        bool BufferCopy(GPUVAddr, GPUVAddr, u64) override { return true; }
        bool BufferClear(GPUVAddr, u64, u32) override { return true; }
        bool ImageToBuffer(const Tegra::DMA::ImageCopy&, const Tegra::DMA::ImageOperand&,
                           const Tegra::DMA::BufferOperand&) override { return true; }
        bool BufferToImage(const Tegra::DMA::ImageCopy&, const Tegra::DMA::BufferOperand&,
                           const Tegra::DMA::ImageOperand&) override { return true; }
    } dma;
};

struct UploadFixture {
    ScopedSystemTestContext context;
    Core::System system;
    Core::DeviceMemory physical;
    Tegra::MaxwellDeviceMemoryManager device_memory{physical};
    Tegra::MemoryManager memory{system, device_memory, 32, 1ULL << 31};
    RecordingRasterizer rasterizer;
    Tegra::Engines::Upload::Registers regs{};
    Tegra::Engines::Upload::State state{memory, regs};

    UploadFixture() {
        state.BindRasterizer(&rasterizer);
        regs.dest.address_low = 0x10000;
        regs.dest.address_high = 0;
        regs.line_length_in = 32;
        regs.line_count = 1;
        regs.dest.pitch = 0x100;
    }

    void ResetWrites() {
        rasterizer.writes.clear();
    }

    static std::vector<u8> Bytes(std::span<const u32> words) {
        std::vector<u8> out(words.size() * sizeof(u32));
        std::memcpy(out.data(), words.data(), out.size());
        return out;
    }
};

std::vector<u8> AssembleLinear(const std::vector<RecordingRasterizer::Write>& writes,
                               u64 start, size_t size) {
    std::vector<u8> out(size);
    for (const auto& write : writes) {
        REQUIRE(write.address >= start);
        const u64 offset = write.address - start;
        REQUIRE(offset + write.bytes.size() <= size);
        std::memcpy(out.data() + offset, write.bytes.data(), write.bytes.size());
    }
    return out;
}

}

TEST_CASE("Engine upload partial linear calls preserve pending words", "[video_core][engine_upload]") {
    UploadFixture f;
    const std::array<u32, 8> words{0x11111111, 0x22222222, 0x33333333, 0x44444444,
                                   0x55555555, 0x66666666, 0x77777777, 0x88888888};
    f.state.SetNativePartialTransfers(true);
    f.state.ProcessExec(true);
    REQUIRE(f.state.CanFastLinearBatch());
    f.state.ProcessData(words[0], false);
    f.state.ProcessData(words[1], false);
    REQUIRE(f.rasterizer.writes.empty());
    f.state.ProcessData(words.data() + 2, 6);
    const auto expected = UploadFixture::Bytes(words);
    CHECK(AssembleLinear(f.rasterizer.writes, 0x10000, expected.size()) == expected);
    REQUIRE(f.rasterizer.writes.size() == 2);
    CHECK(f.rasterizer.writes[0].address == 0x10000);
    CHECK(f.rasterizer.writes[0].bytes.size() == 8);
    CHECK(f.rasterizer.writes[1].address == 0x10008);
    CHECK(f.rasterizer.writes[1].bytes.size() == 24);
}

TEST_CASE("Engine upload complete bulk linear writes match single-word writes",
          "[video_core][engine_upload]") {
    UploadFixture f;
    const std::array<u32, 8> words{1, 2, 3, 4, 5, 6, 7, 8};
    const auto expected = UploadFixture::Bytes(words);
    f.state.SetNativePartialTransfers(true);
    f.state.ProcessExec(true);
    for (u32 i = 0; i < words.size(); ++i) {
        f.state.ProcessData(words[i], i + 1 == words.size());
    }
    const auto single = AssembleLinear(f.rasterizer.writes, 0x10000, expected.size());
    f.ResetWrites();
    f.state.ProcessExec(true);
    f.state.ProcessData(words.data(), words.size());
    const auto bulk = AssembleLinear(f.rasterizer.writes, 0x10000, expected.size());
    CHECK(single == expected);
    CHECK(bulk == expected);
    CHECK(f.rasterizer.writes.size() == 1);
    CHECK(f.rasterizer.writes[0].address == 0x10000);
    CHECK(f.rasterizer.writes[0].bytes == expected);
}

TEST_CASE("Engine upload clipped bulk writes stay within received bytes",
          "[video_core][engine_upload]") {
    UploadFixture f;
    f.regs.line_length_in = 16;
    f.regs.line_count = 2;
    f.regs.dest.pitch = 0x20;
    f.state.SetNativePartialTransfers(false);
    f.state.ProcessExec(true);
    std::array<u32, 4> words{0x10, 0x11, 0x12, 0x13};
    f.state.ProcessData(words.data(), 3);
    CHECK(f.rasterizer.writes.empty());
    f.state.ProcessData(words[3], true);
    const auto expected = UploadFixture::Bytes(words);
    REQUIRE(f.rasterizer.writes.size() == 1);
    CHECK(f.rasterizer.writes[0].address == 0x10000);
    CHECK(f.rasterizer.writes[0].bytes == expected);
}

TEST_CASE("Engine upload oversized dimensions do not wrap copy size", "[video_core][engine_upload]") {
    UploadFixture f;
    f.regs.line_length_in = 0x10000;
    f.regs.line_count = 0x10000;
    f.state.SetNativePartialTransfers(true);
    f.state.ProcessExec(true);
    CHECK(f.state.GetUploadSize() == 0);
    f.state.ProcessData(0x1234, true);
    CHECK(f.rasterizer.writes.empty());
}
