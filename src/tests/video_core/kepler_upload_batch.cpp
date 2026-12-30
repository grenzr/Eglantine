// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cstring>
#include <functional>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/core.h"
#include "core/device_memory.h"
#include "tests/core/system_test_context.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/macro.h"
#include "video_core/memory_manager.h"
#include "video_core/rasterizer_interface.h"

namespace {

struct InlineWrite {
    GPUVAddr address;
    std::vector<u8> bytes;
};

class RecordingRasterizer final : public VideoCore::RasterizerInterface {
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
    void AccelerateInlineToMemory(GPUVAddr address, size_t copy_size,
                                  std::span<const u8> memory) override {
        writes.push_back({
            address,
            std::vector<u8>{memory.begin(), memory.begin() + copy_size},
        });
    }

    std::vector<InlineWrite> writes;
};

struct Fixture {
    Fixture() {
        compute.BindRasterizer(&rasterizer);
        compute.SetNativeMacroMode(&macro, positions);
        compute.regs.upload.dest.address_low = 0x4000;
        compute.regs.upload.dest.address_high = 0;
        compute.regs.upload.dest.pitch = 32;
    }

    void StartLinear(u32 line_length, u32 line_count) {
        compute.regs.upload.line_length_in = line_length;
        compute.regs.upload.line_count = line_count;
        compute.CallMethod(system, KEPLER_COMPUTE_REG_INDEX(exec_upload), 1, true);
    }

    void Upload(const std::vector<u32>& words) {
        compute.CallMultiMethod(system, KEPLER_COMPUTE_REG_INDEX(data_upload), words.data(),
                                static_cast<u32>(words.size()), static_cast<u32>(words.size()));
    }

    ScopedSystemTestContext context;
    Core::System system;
    Core::DeviceMemory physical;
    Tegra::MaxwellDeviceMemoryManager device_memory{physical};
    Tegra::MemoryManager memory{system, device_memory, 32, 1ULL << 31};
    RecordingRasterizer rasterizer;
    Tegra::Engines::KeplerCompute compute{memory};
    Tegra::MacroEngine macro{true};
    std::array<u32, 0x80> positions{};
};

std::vector<u8> Bytes(const std::vector<u32>& words) {
    std::vector<u8> out(words.size() * sizeof(u32));
    std::memcpy(out.data(), words.data(), out.size());
    return out;
}

}

TEST_CASE("Kepler native linear upload multi-method writes one inline transfer", "[kepler_upload]") {
    Fixture f;
    f.StartLinear(64, 1);
    std::vector<u32> words(16);
    for (u32 i = 0; i < words.size(); ++i) {
        words[i] = 0x1000 + i;
    }
    f.Upload(words);
    REQUIRE(f.rasterizer.writes.size() == 1);
    CHECK(f.rasterizer.writes[0].address == 0x4000);
    CHECK(f.rasterizer.writes[0].bytes == Bytes(words));
}

TEST_CASE("Kepler native linear upload fast path writes each multi-method chunk in place",
          "[kepler_upload]") {
    Fixture f;
    f.StartLinear(64, 1);
    std::vector<u32> first(8);
    std::vector<u32> second(8);
    for (u32 i = 0; i < 8; ++i) {
        first[i] = 0x2000 + i;
        second[i] = 0x3000 + i;
    }
    f.compute.CallMultiMethod(f.system, KEPLER_COMPUTE_REG_INDEX(data_upload), first.data(), 8, 16);
    f.compute.CallMultiMethod(f.system, KEPLER_COMPUTE_REG_INDEX(data_upload), second.data(), 8, 8);
    REQUIRE(f.rasterizer.writes.size() == 2);
    CHECK(f.rasterizer.writes[0].address == 0x4000);
    CHECK(f.rasterizer.writes[0].bytes == Bytes(first));
    CHECK(f.rasterizer.writes[1].address == 0x4020);
    CHECK(f.rasterizer.writes[1].bytes == Bytes(second));
}

TEST_CASE("Kepler state method run batches direct state writes and stops at boundaries",
          "[kepler_upload][gpu_split_dispatch]") {
    Fixture f;
    constexpr u64 kind_method = 2;
    constexpr u64 direct = 1ULL << 6;
    constexpr u64 has_segment = 1ULL << 5;
    const auto word = [=](u32 method, u32 value, u64 flags = 0) {
        return kind_method | flags | (u64{method} << 8) | (u64{value} << 32);
    };
    const std::array<u64, 4> entries{
        word(0x50, 0x1111, direct),
        word(0x51, 0x2222, direct),
        word(0x52, 0x3333, direct | has_segment),
        word(0x53, 0x4444, direct),
    };
    REQUIRE(f.compute.CallStateMethodRun(entries.data(), entries.size()) == 2);
    REQUIRE(f.compute.regs.reg_array[0x50] == 0x1111);
    REQUIRE(f.compute.regs.reg_array[0x51] == 0x2222);
    REQUIRE(f.compute.regs.reg_array[0x52] == 0);

    const std::array<u64, 2> non_direct{
        word(0x54, 0x5555, direct),
        word(0x55, 0x6666, 0),
    };
    REQUIRE(f.compute.CallStateMethodRun(non_direct.data(), non_direct.size()) == 1);
    REQUIRE(f.compute.regs.reg_array[0x54] == 0x5555);
    REQUIRE(f.compute.regs.reg_array[0x55] == 0);

    const std::array<u64, 2> executable{
        word(0x56, 0x7777, direct),
        word(KEPLER_COMPUTE_REG_INDEX(exec_upload), 1, direct),
    };
    REQUIRE(f.compute.CallStateMethodRun(executable.data(), executable.size()) == 1);
    REQUIRE(f.compute.regs.reg_array[0x56] == 0x7777);
}

TEST_CASE("Kepler multi-line upload keeps per-line inline transfers", "[kepler_upload]") {
    Fixture f;
    f.StartLinear(32, 2);
    std::vector<u32> words(16);
    for (u32 i = 0; i < words.size(); ++i) {
        words[i] = 0x4000 + i;
    }
    f.compute.CallMultiMethod(f.system, KEPLER_COMPUTE_REG_INDEX(data_upload), words.data(), 8,
                              16);
    f.compute.CallMultiMethod(f.system, KEPLER_COMPUTE_REG_INDEX(data_upload), words.data() + 8,
                              8, 8);
    REQUIRE(f.rasterizer.writes.size() == 2);
    CHECK(f.rasterizer.writes[0].address == 0x4000);
    const std::vector<u32> first(words.begin(), words.begin() + 8);
    const std::vector<u32> second(words.begin() + 8, words.end());
    CHECK(f.rasterizer.writes[0].bytes == Bytes(first));
    CHECK(f.rasterizer.writes[1].address == 0x4020);
    CHECK(f.rasterizer.writes[1].bytes == Bytes(second));
}
