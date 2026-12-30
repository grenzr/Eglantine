// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <memory>
#include <stop_token>
#include <thread>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/page_table.h"
#include "common/scope_exit.h"
#include "core/core.h"
#include "core/device_memory.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/kernel.h"
#include "core/memory.h"
#include "tests/core/system_test_context.h"
#include "video_core/control.h"
#include "video_core/dirty_flags.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/macro.h"
#include "video_core/nx2_compute_writes.h"
#include "shader_recompiler/shader_info.h"
#include "video_core/textures/texture.h"
#include "video_core/gpu.h"
#include "video_core/gpu_split.h"
#include "video_core/host1x/host1x.h"
#include "video_core/memory_manager.h"
#include "video_core/mme_dma.h"
#include "video_core/native_qmd.h"
#include "video_core/nx2.h"
#include "tests/video_core/null_rasterizer.h"

namespace VideoCommon {

struct GpuSplitTestAccess {
    static void Initialize(GpuSplit& split, Core::System& system, u64 position = 0) {
        split.system = &system;
        split.ring = std::make_unique<u64[]>(GpuSplit::RingWords);
        split.write_position = position;
        split.consumed_cache = position;
        split.published_local = position;
        split.publish_every = GpuSplit::RingWords;
    }

    static u64 End(const GpuSplit& split) {
        return split.write_position;
    }

    static void SetPosition(GpuSplit& split, u64 position) {
        split.write_position = position;
    }

    static void SetConsumed(GpuSplit& split, u64 position) {
        split.consumed.store(position, std::memory_order_release);
    }

    static u64 Word(const GpuSplit& split, u64 position) {
        return split.ring[position & GpuSplit::RingMask];
    }

    static u64 NearWrap() {
        return GpuSplit::RingWords - 1;
    }

    static void SetBackThread(bool value) {
        GpuSplit::on_back_thread = value;
    }

    static u64 Execute(GpuSplit& split, u64 position, u64 available) {
        const size_t index = position & GpuSplit::RingMask;
        const size_t size = split.Execute(
            &split.ring[index], std::min<u64>(available - position, GpuSplit::RingWords - index));
        return position + (size != 0 ? size : GpuSplit::RingWords - index);
    }

    static void BackLoop(GpuSplit& split, std::stop_token token) {
        split.BackLoop(token);
    }

    static void Publish(GpuSplit& split) {
        split.Publish();
    }

    static void Wake(GpuSplit& split) {
        split.wake.fetch_add(1, std::memory_order_seq_cst);
        split.wake.notify_all();
    }

    static bool WaitConsumed(const GpuSplit& split, u64 target) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (split.consumed.load(std::memory_order_acquire) < target &&
               std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        return split.consumed.load(std::memory_order_acquire) >= target;
    }
};

}

struct KeplerComputeTestAccess {
    static bool ReadFrontRange(const Tegra::Engines::KeplerCompute& compute,
                               const VideoCommon::GpuSplit& split, GPUVAddr address, size_t size,
                               void* out) {
        return compute.ReadFrontRange(split, address, size, out);
    }
};

namespace {

using Tegra::Engines::Maxwell3D;

constexpr u32 CbSize = MAXWELL3D_REG_INDEX(const_buffer.size);
constexpr u32 CbAddressHigh = MAXWELL3D_REG_INDEX(const_buffer.address_high);
constexpr u32 CbAddressLow = MAXWELL3D_REG_INDEX(const_buffer.address_low);
constexpr u32 CbOffset = MAXWELL3D_REG_INDEX(const_buffer.offset);
constexpr u32 CbData = MAXWELL3D_REG_INDEX(const_buffer.buffer);
constexpr u32 DrawBegin = MAXWELL3D_REG_INDEX(draw.begin);
constexpr u32 DrawEnd = MAXWELL3D_REG_INDEX(draw.end);
constexpr u32 ShadowControl = MAXWELL3D_REG_INDEX(shadow_ram_control);

constexpr u64 ReplayWord(u32 method, u32 argument) {
    return (u64{method} << 8) | (u64{argument} << 32);
}

constexpr std::array<u32, 16> executable_methods{
    DrawBegin,
    DrawEnd,
    MAXWELL3D_REG_INDEX(vertex_buffer.first),
    MAXWELL3D_REG_INDEX(vertex_buffer.count),
    MAXWELL3D_REG_INDEX(index_buffer.first),
    MAXWELL3D_REG_INDEX(index_buffer.count),
    MAXWELL3D_REG_INDEX(topology_override),
    MAXWELL3D_REG_INDEX(bind_groups[0].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[1].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[2].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[3].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[4].raw_config),
    MAXWELL3D_REG_INDEX(vertex_array_instance_first),
    MAXWELL3D_REG_INDEX(vertex_array_instance_subsequent),
    Maxwell3D::RootTables::SelectMethod,
    Maxwell3D::RootTables::LoadMethod,
};

struct Fixture {
    ScopedSystemTestContext context;
    Core::System system;
    Core::DeviceMemory physical;
    Tegra::MaxwellDeviceMemoryManager device_memory{physical};
    Tegra::MemoryManager memory{system, device_memory, 32, 1ULL << 31};
    Tegra::GPU gpu{system, false, false};
    Null::RasterizerNull rasterizer{gpu};
    Maxwell3D slow{memory};
    Maxwell3D fast{memory};
    std::vector<u32> state_methods;

    Fixture() {
        slow.fast_maxwell3d = false;
        fast.fast_maxwell3d = true;
        for (auto* engine : {&slow, &fast}) {
            engine->BindRasterizer(&rasterizer);
            VideoCommon::Dirty::SetupDirtyFlags(engine->dirty.tables);
            for (u32 method = 0; method < Maxwell3D::Regs::NUM_REGS; ++method) {
                if (engine->dirty.tables[1][method] == 0) {
                    engine->dirty.tables[1][method] =
                        static_cast<u8>(VideoCommon::Dirty::LastCommonEntry + method % 61);
                }
            }
            engine->dirty.flags.reset();
            engine->CallMethod(system, CbAddressHigh, 0x1, true);
            engine->CallMethod(system, CbAddressLow, 0x2000'0000, true);
            engine->CallMethod(system, CbSize, 0x10000, true);
        }
        for (u32 method = 0; method < Maxwell3D::Regs::NUM_REGS; ++method) {
            if (!slow.execution_mask[method] && (method < CbSize || method > CbAddressLow)) {
                state_methods.push_back(method);
            }
        }
    }

    void Call(u32 method, u32 argument, bool is_last) {
        slow.CallMethod(system, method, argument, is_last);
        fast.CallMethod(system, method, argument, is_last);
    }

    void CallMulti(u32 method, const std::vector<u32>& words) {
        const u32 amount = static_cast<u32>(words.size());
        slow.CallMultiMethod(system, method, words.data(), amount, amount);
        fast.CallMultiMethod(system, method, words.data(), amount, amount);
    }

    void Compare() const {
        REQUIRE(fast.regs.reg_array == slow.regs.reg_array);
        REQUIRE(fast.shadow_state.reg_array == slow.shadow_state.reg_array);
        REQUIRE(fast.shadow_state.shadow_ram_control == slow.shadow_state.shadow_ram_control);
        REQUIRE(fast.dirty.flags == slow.dirty.flags);
        const auto& a = fast.draw_manager.draw_state;
        const auto& b = slow.draw_manager.draw_state;
        REQUIRE(a.topology == b.topology);
        REQUIRE(a.draw_mode == b.draw_mode);
        REQUIRE(a.draw_indexed == b.draw_indexed);
        REQUIRE(a.draw_element_count == b.draw_element_count);
        REQUIRE(a.base_index == b.base_index);
        REQUIRE(a.base_instance == b.base_instance);
        REQUIRE(a.instance_count == b.instance_count);
        REQUIRE(a.drawn_instances == b.drawn_instances);
        REQUIRE(std::memcmp(&a.vertex_buffer, &b.vertex_buffer, sizeof(a.vertex_buffer)) == 0);
        REQUIRE(std::memcmp(&a.index_buffer, &b.index_buffer, sizeof(a.index_buffer)) == 0);
        for (size_t stage = 0; stage < fast.state.shader_stages.size(); ++stage) {
            for (size_t slot = 0; slot < Maxwell3D::Regs::MaxConstBuffers; ++slot) {
                const auto& x = fast.state.shader_stages[stage].const_buffers[slot];
                const auto& y = slow.state.shader_stages[stage].const_buffers[slot];
                REQUIRE(x.address == y.address);
                REQUIRE(x.size == y.size);
                REQUIRE(x.enabled == y.enabled);
            }
        }
        REQUIRE(fast.root_tables.tables == slow.root_tables.tables);
        REQUIRE(fast.root_tables.selected == slow.root_tables.selected);
        REQUIRE(fast.root_tables.offset == slow.root_tables.offset);
    }
};

constexpr u32 MacroMethod = 0xe00;
constexpr u32 MacroTarget = MAXWELL3D_REG_INDEX(global_base_instance_index);
constexpr u32 MacroOutput = MAXWELL3D_REG_INDEX(global_base_vertex_index);

void SetMacroField(std::array<u32, 3>& bits, u32 offset, u32 count, u32 value) {
    for (u32 bit = 0; bit < count; ++bit) {
        bits[(offset + bit) / 32] |= ((value >> bit) & 1) << ((offset + bit) % 32);
    }
}

std::array<u32, 3> MacroFifoEmit(u32 method, bool end) {
    std::array<u32, 3> bits{};
    SetMacroField(bits, 0, 1, end ? 1U : 0U);
    for (u32 lane = 0; lane < 2; ++lane) {
        SetMacroField(bits, 15 + lane * 36, 5, 24);
        SetMacroField(bits, 20 + lane * 36, 5, 24);
        SetMacroField(bits, 25 + lane * 36, 5, 24);
    }
    SetMacroField(bits, 30, 16, method);
    SetMacroField(bits, 82, 3, 5);
    SetMacroField(bits, 85, 4, 3);
    return {bits[2], bits[1], bits[0]};
}

std::array<u32, 3> MacroConstantEmit(u32 method, u32 value, bool end) {
    std::array<u32, 3> bits{};
    SetMacroField(bits, 0, 1, end ? 1U : 0U);
    SetMacroField(bits, 30, 16, method);
    SetMacroField(bits, 66, 16, value);
    SetMacroField(bits, 82, 3, 5);
    SetMacroField(bits, 85, 4, 6);
    return {bits[2], bits[1], bits[0]};
}

std::array<u32, 3> MacroReadEmit(u32 method, bool end) {
    std::array<u32, 3> bits{};
    SetMacroField(bits, 0, 1, end ? 1U : 0U);
    SetMacroField(bits, 10, 5, 22);
    SetMacroField(bits, 15, 5, 24);
    SetMacroField(bits, 20, 5, 28);
    SetMacroField(bits, 25, 5, 24);
    SetMacroField(bits, 30, 16, method);
    SetMacroField(bits, 82, 3, 5);
    SetMacroField(bits, 85, 4, 1);
    return {bits[2], bits[1], bits[0]};
}

void InstallMacro(Maxwell3D& engine, std::span<const std::array<u32, 3>> instructions) {
    engine.SetNativeTuringMacroMode(true);
    auto& macro = engine.GetNativeMacroEngine();
    macro.ClearCode(0);
    for (const auto& instruction : instructions) {
        for (const u32 word : instruction) {
            macro.AddCode(0, word);
        }
    }
    engine.GetNativeMacroPositions()[0] = 0;
}

void ExecuteSplit(VideoCommon::GpuSplit& split) {
    const bool saved = VideoCommon::GpuSplit::OnBackThread();
    VideoCommon::GpuSplitTestAccess::SetBackThread(true);
    SCOPE_EXIT {
        VideoCommon::GpuSplitTestAccess::SetBackThread(saved);
    };
    u64 position = 0;
    while (position < VideoCommon::GpuSplitTestAccess::End(split)) {
        position = VideoCommon::GpuSplitTestAccess::Execute(
            split, position, VideoCommon::GpuSplitTestAccess::End(split));
    }
}

u32 RandomArgument(std::mt19937& rng, u32 method, const Maxwell3D& engine) {
    switch (rng() % 4) {
    case 0:
        return engine.regs.reg_array[method];
    case 1:
        return rng() % 4;
    default:
        break;
    }
    if (method == DrawBegin) {
        return (static_cast<u32>(rng() % 3) << 26) | (rng() % 8);
    }
    if (method == Maxwell3D::RootTables::SelectMethod) {
        return (rng() % 8) | ((rng() % 64 * 4) << 8);
    }
    return rng() % 64;
}

struct KeplerGpuMapping {
    KeplerGpuMapping(Fixture& f_, GPUVAddr gpu_address, DAddr device_address, size_t size)
        : f{f_}, gpu{gpu_address}, device{device_address}, bytes{size} {
        f.system.Initialize();
        Tegra::NativeQmdScheduler::RestoreStates({});
        Tegra::Nx2ClearSparseRegions();
        Tegra::g_nx2_sparse_low.store(~u64{0});
        Tegra::g_nx2_sparse_high.store(0);
        Tegra::g_nx2_compute_mapping_sized.store(false);
        Tegra::Nx2ClearGpuWrittenPages();
        for (auto& word : Tegra::g_nx2_gpu_written_regions) {
            word.store(0, std::memory_order_relaxed);
        }
        process = std::make_unique<Kernel::KProcess>(f.system.Kernel());
        auto& table = process->GetPageTable().GetImpl();
        table.Resize(20, 12);
        auto* backing = f.physical.GetPointerFromRaw<u8>(device);
        for (u64 page = 0; page < bytes / 0x1000; ++page) {
            table.entries.GetAndFault(4 + page)
                .Store(false, Common::PageType::Memory, 1,
                       reinterpret_cast<uintptr_t>(backing) - 0x4000);
        }
        process->GetMemory().SetCurrentPageTable(*process);
        asid = f.device_memory.RegisterProcess(&process->GetMemory());
        f.device_memory.BindInterface(&f.rasterizer);
        f.device_memory.Map(device, 0x4000, bytes, asid);
        f.memory.BindRasterizer(&f.rasterizer);
        f.memory.Map(gpu, device, bytes, Tegra::PTEKind::PITCH, false);
    }

    ~KeplerGpuMapping() {
        f.device_memory.Unmap(device, bytes);
        f.device_memory.UnregisterProcess(asid);
        f.system.Kernel().UnregisterKernelObject(process.get());
    }

    Fixture& f;
    GPUVAddr gpu;
    DAddr device;
    size_t bytes;
    std::unique_ptr<Kernel::KProcess> process;
    Core::Asid asid{};
};

struct KeplerFrontFixture {
    KeplerFrontFixture(KeplerGpuMapping& mapping_)
        : mapping{mapping_}, compute{mapping.f.memory} {
        compute.BindRasterizer(&mapping.f.rasterizer);
        compute.SetNativeMacroMode(&macro, positions);
    }

    void State(u32 method, u32 value) {
        compute.CallStateMethod(mapping.f.system, method, value);
    }

    void SetTic(GPUVAddr tic_base, u32 limit) {
        constexpr u32 Tic = KEPLER_COMPUTE_REG_INDEX(tic);
        State(Tic, static_cast<u32>(tic_base >> 32));
        State(Tic + 1, static_cast<u32>(tic_base));
        State(Tic + 2, limit);
    }

    std::array<u32, 64> Qmd(GPUVAddr code, GPUVAddr cbuf, u32 cbuf_size) const {
        std::array<u32, 64> qmd{};
        qmd[4] = 0;
        qmd[11] = 0;
        qmd[12] = 1;
        qmd[13] = 1;
        qmd[14] = 1;
        qmd[18] = 0x30 | (64U << 16);
        qmd[19] = 64 | (1U << 16);
        qmd[20] = 1;
        qmd[32] = static_cast<u32>(cbuf);
        qmd[33] = static_cast<u32>(cbuf >> 32) & 0xffU;
        qmd[33] |= ((cbuf_size >> 4) & 0x1fffU) << 19;
        qmd[48] = static_cast<u32>(code);
        qmd[49] = static_cast<u32>(code >> 32) & 0x1ffffU;
        return qmd;
    }

    void Submit(GPUVAddr qmd_address, GPUVAddr code, GPUVAddr cbuf, u32 cbuf_size,
                GPUVAddr tic_base, u32 tic_limit) {
        const auto qmd = Qmd(code, cbuf, cbuf_size);
        State(0xa7, 1U << 24);
        State(0xcc, 0);
        State(0xc6, static_cast<u32>(qmd_address >> 40));
        State(0xc7, static_cast<u32>(qmd_address >> 8));
        for (u32 i = 0; i < 64; ++i) {
            State(0xc8 + i, qmd[i]);
        }
        SetTic(tic_base, tic_limit);
        compute.FrontCallMethod(mapping.f.system, *split, 0x107, qmd[63], true, nullptr);
    }

    Shader::Info StorageSchemaInfo() {
        Shader::Info info{};
        Shader::StorageBufferDescriptor desc{};
        desc.cbuf_index = 0;
        desc.cbuf_offset = 0x20;
        desc.count = 1;
        desc.is_written = true;
        info.storage_buffers_descriptors.push_back(desc);
        return info;
    }

    Shader::Info ImageSchemaInfo() {
        Shader::Info info{};
        Shader::ImageDescriptor desc{};
        desc.is_written = true;
        desc.cbuf_index = 0;
        desc.cbuf_offset = 0x40;
        desc.count = 1;
        info.image_descriptors.push_back(desc);
        return info;
    }

    KeplerGpuMapping& mapping;
    Tegra::Engines::KeplerCompute compute;
    Tegra::MacroEngine macro{true};
    std::array<u32, 0x80> positions{};
    VideoCommon::GpuSplit* split{};
};

Tegra::Texture::TICEntry PitchTic(GPUVAddr address) {
    using namespace Tegra::Texture;
    TICEntry tic{};
    tic.format.Assign(TextureFormat::A8B8G8R8);
    tic.r_type.Assign(ComponentType::UNORM);
    tic.g_type.Assign(ComponentType::UNORM);
    tic.b_type.Assign(ComponentType::UNORM);
    tic.a_type.Assign(ComponentType::UNORM);
    tic.address_low = static_cast<u32>(address);
    tic.address_high.Assign(static_cast<u32>(address >> 32));
    tic.header_version.Assign(TICHeaderVersion::Pitch);
    tic.pitch_high.Assign(256 >> 5);
    tic.width_minus_one.Assign(64 - 1);
    tic.height_minus_1.Assign(32 - 1);
    tic.depth_minus_1.Assign(1 - 1);
    tic.texture_type.Assign(TextureType::Texture2D);
    tic.max_mip_level.Assign(0);
    return tic;
}

TEST_CASE("Kepler front plans exact writer ranges and leaves unrelated acquire slots clean",
          "[video_core][maxwell_fast_method][kepler_front_plan]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    constexpr GPUVAddr GpuBase = 0x10000000;
    constexpr DAddr DevBase = 0x10000;
    KeplerGpuMapping mapping{f, GpuBase, DevBase, 0x10000};
    Tegra::Nx2ClearGpuWrittenPages();
    Tegra::g_nx2_compute_mapping_sized.store(false);
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    KeplerFrontFixture k{mapping};
    k.split = &split;
    constexpr u32 QmdOffset = 0x000;
    constexpr u32 CbufOffset = 0x400;
    constexpr u32 TicOffset = 0x800;
    constexpr u32 BufferOffset = 0x1000;
    constexpr u32 ImageOffset = 0x4000;
    const GPUVAddr code = GpuBase + 0x8000;
    const GPUVAddr qmd_addr = GpuBase + QmdOffset;
    const GPUVAddr cbuf = GpuBase + CbufOffset;
    const GPUVAddr tic_base = GpuBase + TicOffset;
    const GPUVAddr buffer = GpuBase + BufferOffset;
    const GPUVAddr image = GpuBase + ImageOffset;
    std::array<u64, 2> descriptor{buffer, 0x100};
    f.memory.WriteBlockUnsafe(cbuf + 0x20, descriptor.data(), sizeof(descriptor));
    const u32 handle = 3;
    f.memory.WriteBlockUnsafe(cbuf + 0x40, &handle, sizeof(handle));
    const auto tic = PitchTic(image);
    f.memory.WriteBlockUnsafe(tic_base + u64{handle} * sizeof(tic), &tic, sizeof(tic));
    auto info = k.StorageSchemaInfo();
    auto image_info = k.ImageSchemaInfo();
    info.image_descriptors = image_info.image_descriptors;
    VideoCommon::Nx2ComputeWrites::Publish(f.memory.GetID(), code, f.memory.GetMapSerial(), info,
                                           true, false);
    k.Submit(qmd_addr, code, cbuf, 0x100, tic_base, 8);
    const u64 end = Access::End(split);
    REQUIRE(end != 0);
    CHECK(split.Writes().LastUnknown() == 0);
    CHECK(split.Writes().LastWriter() == 0);
    const DAddr qmd_dev = DevBase + QmdOffset;
    const DAddr cbuf_dev = DevBase + CbufOffset;
    const DAddr buffer_dev = DevBase + BufferOffset;
    const DAddr image_dev = DevBase + ImageOffset;
    const DAddr unrelated_dev = DevBase + 0x7000;
    CHECK(split.Writes().LastWriteTo(qmd_dev, qmd_dev + 256) == end);
    CHECK(split.Writes().LastWriteTo(buffer_dev, buffer_dev + 0x100) == end);
    CHECK(split.Writes().LastWriteTo(image_dev, image_dev + 0x2000) == end);
    CHECK(split.Writes().WriterReadTarget(buffer_dev, buffer_dev + 0x100) == end);
    CHECK(split.Writes().WriterReadTarget(image_dev, image_dev + 0x2000) == end);
    CHECK(split.Writes().WriterReadTarget(unrelated_dev, unrelated_dev + 0x10) == 0);
    CHECK(split.Writes().WriterReadTarget(cbuf_dev, cbuf_dev + 0x10) == 0);
}

TEST_CASE("Kepler front skips image writes contained in the sparse region",
          "[video_core][maxwell_fast_method][kepler_front_plan]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    constexpr GPUVAddr GpuBase = 0x10000000;
    constexpr DAddr DevBase = 0x10000;
    KeplerGpuMapping mapping{f, GpuBase, DevBase, 0x10000};
    const auto sparse_snapshot = Tegra::Nx2SnapshotSparse();
    const u64 sparse_low = Tegra::g_nx2_sparse_low.load();
    const u64 sparse_high = Tegra::g_nx2_sparse_high.load();
    SCOPE_EXIT {
        Tegra::Nx2RestoreSparse(sparse_snapshot);
        Tegra::g_nx2_sparse_low.store(sparse_low);
        Tegra::g_nx2_sparse_high.store(sparse_high);
    };
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    KeplerFrontFixture k{mapping};
    k.split = &split;
    constexpr u32 CbufOffset = 0x400;
    constexpr u32 TicOffset = 0x800;
    constexpr u32 ImageOffset = 0x4000;
    const GPUVAddr code = GpuBase + 0x8000;
    const GPUVAddr qmd_addr = GpuBase;
    const GPUVAddr cbuf = GpuBase + CbufOffset;
    const GPUVAddr tic_base = GpuBase + TicOffset;
    const GPUVAddr image = GpuBase + ImageOffset;
    Tegra::Nx2SparseRegionTiled(image, 0x2000, 0x1000);
    const u32 handle = 3;
    f.memory.WriteBlockUnsafe(cbuf + 0x40, &handle, sizeof(handle));
    const auto tic = PitchTic(image);
    f.memory.WriteBlockUnsafe(tic_base + u64{handle} * sizeof(tic), &tic, sizeof(tic));
    auto info = k.ImageSchemaInfo();
    VideoCommon::Nx2ComputeWrites::Publish(f.memory.GetID(), code, f.memory.GetMapSerial(), info,
                                           true, false);
    k.Submit(qmd_addr, code, cbuf, 0x100, tic_base, 8);
    const u64 end = Access::End(split);
    REQUIRE(end != 0);
    CHECK(split.Writes().LastUnknown() == 0);
    CHECK(split.Writes().LastWriter() == 0);
    CHECK(split.Writes().LastWriteTo(DevBase, DevBase + 256) == end);
    CHECK(split.Writes().LastWriteTo(DevBase + ImageOffset, DevBase + ImageOffset + 0x2000) == 0);
    CHECK(split.Writes().WriterReadTarget(DevBase + ImageOffset, DevBase + ImageOffset + 0x2000) == 0);
}

TEST_CASE("Kepler front falls back to a global writer for unsafe or unmapped launches",
          "[video_core][maxwell_fast_method][kepler_front_plan]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    constexpr GPUVAddr GpuBase = 0x10000000;
    constexpr DAddr DevBase = 0x10000;

    SECTION("unsafe schema") {
        Fixture f;
        KeplerGpuMapping mapping{f, GpuBase, DevBase, 0x10000};
        Tegra::Nx2ClearGpuWrittenPages();
        Tegra::g_nx2_compute_mapping_sized.store(false);
        VideoCommon::GpuSplit split;
        Access::Initialize(split, f.system);
        KeplerFrontFixture k{mapping};
        k.split = &split;
        const GPUVAddr code = GpuBase + 0x8000;
        const GPUVAddr cbuf = GpuBase + 0x400;
        auto info = k.StorageSchemaInfo();
        info.stores_global_memory = true;
        VideoCommon::Nx2ComputeWrites::Publish(f.memory.GetID(), code, f.memory.GetMapSerial(),
                                               info, true, false);
        k.Submit(GpuBase, code, cbuf, 0x100, GpuBase + 0x800, 8);
        const u64 end = Access::End(split);
        REQUIRE(end != 0);
        CHECK(split.Writes().LastWriter() == end);
        CHECK(split.Writes().WriterReadTarget(DevBase + 0x1000, DevBase + 0x1004) == end);
        CHECK(split.Writes().WriterReadTarget(DevBase + 0x8000, DevBase + 0x8004) == end);
    }
    SECTION("unmapped qmd") {
        Fixture f;
        KeplerGpuMapping mapping{f, GpuBase, DevBase, 0x10000};
        Tegra::Nx2ClearGpuWrittenPages();
        Tegra::g_nx2_compute_mapping_sized.store(false);
        VideoCommon::GpuSplit split;
        Access::Initialize(split, f.system);
        KeplerFrontFixture k{mapping};
        k.split = &split;
        const GPUVAddr code = GpuBase + 0x8000;
        const GPUVAddr cbuf = GpuBase + 0x400;
        auto info = k.StorageSchemaInfo();
        VideoCommon::Nx2ComputeWrites::Publish(f.memory.GetID(), code, f.memory.GetMapSerial(),
                                               info, true, false);
        k.Submit(0x20000000, code, cbuf, 0x100, GpuBase + 0x800, 8);
        const u64 end = Access::End(split);
        REQUIRE(end != 0);
        CHECK(split.Writes().LastWriter() == end);
        CHECK(split.Writes().WriterReadTarget(DevBase + 0x1000, DevBase + 0x1004) == end);
    }
}

TEST_CASE("Kepler front upload writes placed ranges and keeps byte shadow readable",
          "[video_core][maxwell_fast_method][kepler_front_plan]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    constexpr GPUVAddr GpuBase = 0x10000000;
    constexpr DAddr DevBase = 0x10000;
    KeplerGpuMapping mapping{f, GpuBase, DevBase, 0x10000};
    Tegra::Nx2ClearGpuWrittenPages();
    Tegra::g_nx2_compute_mapping_sized.store(false);
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    KeplerFrontFixture k{mapping};
    k.split = &split;
    constexpr GPUVAddr Dest = GpuBase + 0x3000;
    std::array<u8, 16> zeros{};
    f.memory.WriteBlockUnsafe(Dest, zeros.data(), zeros.size());
    constexpr u32 Upload = KEPLER_COMPUTE_REG_INDEX(upload);
    constexpr u32 ExecUpload = KEPLER_COMPUTE_REG_INDEX(exec_upload);
    constexpr u32 DataUpload = KEPLER_COMPUTE_REG_INDEX(data_upload);
    k.State(Upload + 0, 16);
    k.State(Upload + 1, 1);
    k.State(Upload + 2, static_cast<u32>(Dest >> 32));
    k.State(Upload + 3, static_cast<u32>(Dest));
    k.State(Upload + 4, 16);
    k.compute.FrontCallMethod(f.system, split, ExecUpload, 1, true, nullptr);
    std::array<u32, 4> words{0x11223344, 0x55667788, 0x99aabbcc, 0xddeeff00};
    k.compute.FrontCallMultiMethod(f.system, split, DataUpload, words.data(),
                                   static_cast<u32>(words.size()),
                                   static_cast<u32>(words.size()), nullptr);
    const u64 end = Access::End(split);
    REQUIRE(end != 0);
    const DAddr dest_dev = DevBase + 0x3000;
    CHECK(split.Writes().LastUnknown() == 0);
    CHECK(split.Writes().LastWriter() == 0);
    CHECK(split.Writes().LastWriteTo(dest_dev, dest_dev + 16) == end);
    CHECK(split.Writes().WriterReadTarget(dest_dev, dest_dev + 16) == end);
    CHECK(split.Writes().WriterReadTarget(DevBase + 0x5000, DevBase + 0x5010) == 0);
    std::array<u32, 4> read{};
    REQUIRE(KeplerComputeTestAccess::ReadFrontRange(k.compute, split, Dest, sizeof(read),
                                                    read.data()));
    CHECK(read == words);
    std::array<u8, 16> raw{};
    f.memory.ReadBlockUnsafe(Dest, raw.data(), raw.size());
    CHECK(raw == std::array<u8, 16>{});
}

TEST_CASE("Kepler front upload fallback marks the global unknown writer",
          "[video_core][maxwell_fast_method][kepler_front_plan]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    constexpr GPUVAddr GpuBase = 0x10000000;
    constexpr DAddr DevBase = 0x10000;
    KeplerGpuMapping mapping{f, GpuBase, DevBase, 0x10000};
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    KeplerFrontFixture k{mapping};
    k.split = &split;
    constexpr GPUVAddr Dest = GpuBase + 0x20000;
    constexpr u32 Upload = KEPLER_COMPUTE_REG_INDEX(upload);
    constexpr u32 ExecUpload = KEPLER_COMPUTE_REG_INDEX(exec_upload);
    constexpr u32 DataUpload = KEPLER_COMPUTE_REG_INDEX(data_upload);
    k.State(Upload + 0, 16);
    k.State(Upload + 1, 1);
    k.State(Upload + 2, static_cast<u32>(Dest >> 32));
    k.State(Upload + 3, static_cast<u32>(Dest));
    k.State(Upload + 4, 16);
    k.compute.FrontCallMethod(f.system, split, ExecUpload, 1, true, nullptr);
    std::array<u32, 2> words{0x12345678, 0x9abcdef0};
    k.compute.FrontCallMultiMethod(f.system, split, DataUpload, words.data(),
                                   static_cast<u32>(words.size()),
                                   static_cast<u32>(words.size()), nullptr);
    const u64 end = Access::End(split);
    REQUIRE(end != 0);
    CHECK(split.Writes().LastUnknown() == end);
    CHECK(split.Writes().WriterReadTarget(DevBase + 0x1000, DevBase + 0x1004) == end);
}

}

TEST_CASE("Maxwell3D fast method dispatch matches CallMethod on random method streams",
          "[video_core][maxwell_fast_method]") {
    Fixture f;
    for (const u32 seed : {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u}) {
        CAPTURE(seed);
        std::mt19937 rng{seed};
        for (u32 step = 0; step < 20000; ++step) {
            CAPTURE(step);
            const u32 kind = rng() % 100;
            if (kind < 45) {
                const u32 method = f.state_methods[rng() % f.state_methods.size()];
                f.Call(method, RandomArgument(rng, method, f.slow), rng() % 2 == 0);
            } else if (kind < 75) {
                const u32 method = executable_methods[rng() % executable_methods.size()];
                f.Call(method, RandomArgument(rng, method, f.slow), rng() % 2 == 0);
            } else if (kind < 85) {
                f.Call(CbData + rng() % 16, rng(), true);
            } else if (kind < 88) {
                f.Call(CbOffset, (rng() % 0x4000) * 4, true);
            } else if (kind < 92) {
                std::vector<u32> words(1 + rng() % 8);
                for (u32& word : words) {
                    word = rng() % 3 == 0 ? rng() : rng() % 4;
                }
                const u32 method = rng() % 2 == 0
                                       ? CbData + rng() % 16
                                       : f.state_methods[rng() % f.state_methods.size()];
                f.CallMulti(method, words);
            } else if (kind < 94) {
                f.Call(ShadowControl, rng() % 4, true);
            } else if (kind < 97) {
                for (auto* engine : {&f.slow, &f.fast}) {
                    engine->dirty.flags.reset();
                }
            } else {
                for (auto* engine : {&f.slow, &f.fast}) {
                    engine->draw_manager.DrawDeferred(*engine);
                }
            }
            f.Compare();
        }
    }
}

TEST_CASE("Maxwell3D fast method dispatch issues deferred instanced draws as CallMethod does",
          "[video_core][maxwell_fast_method]") {
    Fixture f;
    constexpr u32 subsequent = 1u << 26;
    const auto draw = [&f](u32 begin) {
        f.Call(DrawBegin, begin, true);
        f.Call(MAXWELL3D_REG_INDEX(vertex_buffer.first), 0, true);
        f.Call(MAXWELL3D_REG_INDEX(vertex_buffer.count), 3, true);
        f.Call(DrawEnd, 0, true);
        f.Compare();
    };
    draw(0);
    draw(subsequent);
    draw(subsequent);
    REQUIRE(f.fast.draw_manager.HasDeferredDraw());
    f.Call(CbData, 7, true);
    f.Compare();
    REQUIRE_FALSE(f.fast.draw_manager.HasDeferredDraw());
    draw(subsequent);
    f.Call(MAXWELL3D_REG_INDEX(bind_groups[4].raw_config), 1 | (3 << 4), true);
    f.Compare();
    draw(subsequent);
    f.Call(MAXWELL3D_REG_INDEX(topology_override), 5, true);
    f.Compare();
    draw(subsequent);
    f.Call(MAXWELL3D_REG_INDEX(global_base_instance_index), 9, true);
    f.Compare();
    REQUIRE_FALSE(f.fast.draw_manager.HasDeferredDraw());
}

TEST_CASE("Maxwell3D constant buffer word runs match single CallMethod writes",
          "[video_core][maxwell_fast_method]") {
    Fixture f;
    std::mt19937 rng{11};
    constexpr u32 subsequent = 1u << 26;
    for (u32 step = 0; step < 20000; ++step) {
        CAPTURE(step);
        switch (rng() % 8) {
        case 0:
            f.Call(ShadowControl, rng() % 4, true);
            break;
        case 1:
            f.Call(CbSize, rng() % 2 == 0 ? 0x10000 : 0x100 + rng() % 0x40, true);
            break;
        case 2:
            f.Call(CbOffset, rng() % 3 == 0 ? 0xF0 + (rng() % 8) * 4 : (rng() % 0x400) * 4, true);
            break;
        case 3:
            f.Call(DrawBegin, rng() % 2 == 0 ? 0 : subsequent, true);
            f.Call(DrawEnd, 0, true);
            break;
        default: {
            const u32 count = 1 + rng() % 64;
            std::vector<u64> entries(count);
            const u32 first = CbData + rng() % 16;
            for (u32 i = 0; i < count; ++i) {
                const u32 method = rng() % 2 == 0 ? first : CbData + (first - CbData + i) % 16;
                const u32 argument = rng() % 2 == 0 ? rng() : rng() % 4;
                entries[i] = ReplayWord(method, argument);
                f.slow.CallMethod(f.system, method, argument, true);
            }
            f.fast.ReplayConstBufferWords(f.system, entries);
            break;
        }
        }
        f.Compare();
    }
}

TEST_CASE("GpuSplit constant buffer data blocks match per-word writes",
          "[video_core][maxwell_fast_method][gpu_split_dispatch]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    f.system.Initialize();
    Kernel::KProcess process{f.system.Kernel()};
    SCOPE_EXIT { f.system.Kernel().UnregisterKernelObject(&process); };
    auto& table = process.GetPageTable().GetImpl();
    table.Resize(20, 12);
    constexpr GPUVAddr gpu_address = 0x100000;
    constexpr DAddr device_address = 0x10000;
    for (u64 page = 0; page < 3; ++page) {
        const VAddr virtual_address = 0x4000 + page * 0x1000;
        auto* backing = f.physical.GetPointerFromRaw<u8>(0x10000 + page * 0x8000);
        table.entries.GetAndFault(virtual_address >> 12)
            .Store(false, Common::PageType::Memory, 1,
                   reinterpret_cast<uintptr_t>(backing) - virtual_address);
    }
    process.GetMemory().SetCurrentPageTable(process);
    const auto asid = f.device_memory.RegisterProcess(&process.GetMemory());
    f.device_memory.BindInterface(&f.rasterizer);
    SCOPE_EXIT {
        f.device_memory.Unmap(device_address, 0x3000);
        f.device_memory.UnregisterProcess(asid);
    };
    f.device_memory.Map(device_address, 0x4000, 0x3000, asid);
    f.memory.BindRasterizer(&f.rasterizer);
    f.memory.Map(gpu_address, device_address, 0x3000, Tegra::PTEKind::PITCH, false);

    for (auto* engine : {&f.slow, &f.fast}) {
        engine->CallMethod(f.system, CbAddressHigh, 0, true);
        engine->CallMethod(f.system, CbAddressLow, static_cast<u32>(gpu_address), true);
        engine->CallMethod(f.system, CbSize, 0x3000, true);
        engine->CallMethod(f.system, CbOffset, 0, true);
        engine->dirty.flags.reset();
    }
    std::array<u8, 0x3000> cleared{};
    f.memory.WriteBlockUnsafe(gpu_address, cleared.data(), cleared.size());
    std::array<u32, 64> methods{};
    std::array<u32, 64> arguments{};
    for (u32 i = 0; i < 64; ++i) {
        methods[i] = CbData + (i * 7) % 16;
        arguments[i] = 0x12340000 + i * 3;
    }
    for (u32 i = 0; i < 64; ++i) {
        f.slow.CallMethod(f.system, methods[i], arguments[i], true);
    }
    f.slow.CallMethod(f.system, CbData + 5, 0xfedcba98, true);
    std::array<u8, 0x3000> expected{};
    f.memory.ReadBlockUnsafe(gpu_address, expected.data(), expected.size());
    f.memory.WriteBlockUnsafe(gpu_address, cleared.data(), cleared.size());
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    for (u32 i = 0; i < 64; ++i) {
        split.CbDataWrite(&f.fast, f.memory, methods[i] - CbData, gpu_address + i * 4,
                          arguments[i], VideoCommon::GpuSplit::Effect::None);
    }
    split.CbDataWrite(&f.fast, f.memory, 5, gpu_address + 64 * 4, 0xfedcba98,
                      VideoCommon::GpuSplit::Effect::None);
    split.FlushCbData();
    REQUIRE(Access::End(split) == 41);
    REQUIRE((Access::Word(split, 2) & 0xf) == 8);
    REQUIRE((Access::Word(split, 2) >> 32) == 64);
    REQUIRE((Access::Word(split, 37) & 0xf) == 8);
    REQUIRE((Access::Word(split, 37) >> 32) == 1);
    for (u64 position = 0; position < Access::End(split);) {
        position = Access::Execute(split, position, Access::End(split));
    }
    std::array<u8, 0x3000> actual{};
    f.memory.ReadBlockUnsafe(gpu_address, actual.data(), actual.size());
    REQUIRE(actual == expected);
    REQUIRE(f.fast.regs.reg_array == f.slow.regs.reg_array);
    REQUIRE(f.fast.shadow_state.reg_array == f.slow.shadow_state.reg_array);
    REQUIRE(f.fast.dirty.flags == f.slow.dirty.flags);
    REQUIRE(f.fast.regs.const_buffer.offset == f.slow.regs.const_buffer.offset);
    REQUIRE(f.fast.regs.reg_array[CbData + 5] == 0xfedcba98);
}

TEST_CASE("GpuSplit front constant buffer writes coalesce into data blocks",
          "[video_core][maxwell_fast_method][gpu_split_dispatch]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    f.system.Initialize();
    Kernel::KProcess process{f.system.Kernel()};
    SCOPE_EXIT { f.system.Kernel().UnregisterKernelObject(&process); };
    auto& table = process.GetPageTable().GetImpl();
    table.Resize(20, 12);
    constexpr GPUVAddr gpu_address = 0x100000;
    constexpr DAddr device_address = 0x10000;
    for (u64 page = 0; page < 3; ++page) {
        const VAddr virtual_address = 0x4000 + page * 0x1000;
        auto* backing = f.physical.GetPointerFromRaw<u8>(0x10000 + page * 0x8000);
        table.entries.GetAndFault(virtual_address >> 12)
            .Store(false, Common::PageType::Memory, 1,
                   reinterpret_cast<uintptr_t>(backing) - virtual_address);
    }
    process.GetMemory().SetCurrentPageTable(process);
    const auto asid = f.device_memory.RegisterProcess(&process.GetMemory());
    f.device_memory.BindInterface(&f.rasterizer);
    SCOPE_EXIT {
        f.device_memory.Unmap(device_address, 0x3000);
        f.device_memory.UnregisterProcess(asid);
    };
    f.device_memory.Map(device_address, 0x4000, 0x3000, asid);
    f.memory.BindRasterizer(&f.rasterizer);
    f.memory.Map(gpu_address, device_address, 0x3000, Tegra::PTEKind::PITCH, false);

    std::vector<std::pair<u32, u32>> stream;
    const auto write = [&](u32 method, u32 argument) { stream.emplace_back(method, argument); };
    write(ShadowControl, 0);
    write(CbAddressHigh, 0);
    write(CbAddressLow, static_cast<u32>(gpu_address));
    write(CbSize, 0x2000);
    write(CbOffset, 0);
    for (u32 i = 0; i < 70; ++i) {
        write(CbData + (i * 7) % 16, 0x11000000 + i);
    }
    write(ShadowControl, 1);
    for (u32 i = 0; i < 10; ++i) {
        write(CbData + i % 16, 0x22000000 + i);
    }
    write(CbOffset, 0x100);
    for (u32 i = 0; i < 19; ++i) {
        write(CbData + (i * 3) % 16, 0x33000000 + i);
    }
    write(CbOffset, 0x1000);
    write(CbSize, 0x400);
    for (u32 i = 0; i < 5; ++i) {
        write(CbData + i % 16, 0x44000000 + i);
    }
    write(CbSize, 0x2000);
    write(ShadowControl, 2);
    for (u32 i = 0; i < 5; ++i) {
        write(CbData + i % 16, 0x55000000 + i);
    }
    write(ShadowControl, 0);
    write(CbOffset, 0);
    for (u32 i = 0; i < 5; ++i) {
        write(CbData + i, 0x66000000 + i);
    }

    std::array<u8, 0x3000> cleared{};
    f.memory.WriteBlockUnsafe(gpu_address, cleared.data(), cleared.size());
    for (const auto& [method, argument] : stream) {
        f.slow.CallMethod(f.system, method, argument, true);
    }
    std::array<u8, 0x3000> expected{};
    f.memory.ReadBlockUnsafe(gpu_address, expected.data(), expected.size());
    f.memory.WriteBlockUnsafe(gpu_address, cleared.data(), cleared.size());
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    for (const auto& [method, argument] : stream) {
        f.fast.FrontCallMethod(f.system, split, method, argument, true);
    }
    split.FlushCbData();
    for (u64 position = 0; position < Access::End(split);) {
        position = Access::Execute(split, position, Access::End(split));
    }
    std::array<u8, 0x3000> actual{};
    f.memory.ReadBlockUnsafe(gpu_address, actual.data(), actual.size());
    REQUIRE(actual == expected);
    REQUIRE(f.fast.regs.reg_array == f.slow.regs.reg_array);
    REQUIRE(f.fast.shadow_state.reg_array == f.slow.shadow_state.reg_array);
    REQUIRE(f.fast.shadow_state.shadow_ram_control == f.slow.shadow_state.shadow_ram_control);
    REQUIRE(f.fast.dirty.flags == f.slow.dirty.flags);
    REQUIRE(f.fast.regs.const_buffer.offset == f.slow.regs.const_buffer.offset);
}

TEST_CASE("Split front native macro keeps deferred constant buffer writes ordered",
          "[video_core][maxwell_fast_method][native_macro_front]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    struct Counts {
        size_t engines{};
        size_t cb_blocks{};
        u32 cb_words{};
        size_t state{};
    };
    const auto execute = [&](VideoCommon::GpuSplit& split) {
        Counts counts{};
        for (u64 position = 0; position < Access::End(split);) {
            const u64 head = Access::Word(split, position);
            switch (head & 0xf) {
            case 0:
                return counts;
            case 1:
                ++counts.engines;
                position += 2;
                break;
            case 7:
                counts.state += head >> 32;
                position += 1 + ((head >> 32) + 1) / 2;
                break;
            case 8:
                ++counts.cb_blocks;
                counts.cb_words += static_cast<u32>(head >> 32);
                position += 3 + ((head >> 32) + 1) / 2;
                break;
            case 9:
            case 10:
                position += 1;
                break;
            default:
                ++counts.state;
                position += 1;
                break;
            }
        }
        return counts;
    };
    const std::array<std::array<u32, 3>, 4> ordered{
        MacroConstantEmit(CbData, 0x1111, false),
        MacroConstantEmit(MacroTarget, 0x2222, false),
        MacroConstantEmit(CbData + 1, 0x3333, true),
        {0, 0, 0},
    };
    for (const bool deferred : {false, true}) {
        CAPTURE(deferred);
        Fixture f;
        InstallMacro(f.slow, ordered);
        InstallMacro(f.fast, ordered);
        for (auto* engine : {&f.slow, &f.fast}) {
            engine->CallMethod(f.system, ShadowControl, 0, true);
        }
        if (deferred) {
            constexpr u32 subsequent = 1u << 26;
            f.Call(DrawBegin, 4, true);
            f.Call(MAXWELL3D_REG_INDEX(vertex_buffer.first), 0, true);
            f.Call(MAXWELL3D_REG_INDEX(vertex_buffer.count), 3, true);
            f.Call(DrawEnd, 0, true);
            f.Call(DrawBegin, subsequent, true);
            f.Call(DrawEnd, 0, true);
            REQUIRE(f.fast.draw_manager.HasDeferredDraw());
        }
        VideoCommon::GpuSplit split;
        Access::Initialize(split, f.system);
        f.fast.FrontCallMethod(f.system, split, MacroMethod, 0, true);
        split.FlushCbData();
        const Counts counts = execute(split);
        if (deferred) {
            REQUIRE(counts.cb_blocks == 2);
        } else {
            REQUIRE(counts.cb_blocks == 1);
        }
        REQUIRE(counts.engines == 1);
        REQUIRE(counts.cb_words == 2);
        REQUIRE(counts.state == 1);
    }
    const std::array<std::array<u32, 3>, 4> sized{
        MacroConstantEmit(CbData, 0x1111, false),
        MacroConstantEmit(CbSize, 0x8000, false),
        MacroConstantEmit(CbData + 1, 0x3333, true),
        {0, 0, 0},
    };
    Fixture f;
    InstallMacro(f.slow, sized);
    InstallMacro(f.fast, sized);
    for (auto* engine : {&f.slow, &f.fast}) {
        engine->CallMethod(f.system, ShadowControl, 0, true);
    }
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    f.fast.FrontCallMethod(f.system, split, MacroMethod, 0, true);
    split.FlushCbData();
    const Counts counts = execute(split);
    REQUIRE(counts.engines == 1);
    REQUIRE(counts.cb_blocks == 2);
    REQUIRE(counts.cb_words == 2);
    REQUIRE(counts.state == 1);
}

TEST_CASE("Maxwell3D batched constant buffer words flush deferred draws in every shadow mode",
          "[video_core][maxwell_fast_method]") {
    Fixture f;
    constexpr u32 subsequent = 1u << 26;
    const std::array<u32, 4> methods{CbData, CbData + 3, CbData + 1, CbData + 2};
    const std::array<u32, 4> arguments{0x11223344, 0x55667788, 0x99aabbcc, 0xddeeff00};
    for (const u32 control : {0U, 1U, 2U, 3U}) {
        CAPTURE(control);
        f.Call(ShadowControl, control, true);
        for (const u32 begin : {4U, subsequent | 1U, subsequent | 1U}) {
            f.Call(DrawBegin, begin, true);
            f.Call(MAXWELL3D_REG_INDEX(vertex_buffer.first), 0, true);
            f.Call(MAXWELL3D_REG_INDEX(vertex_buffer.count), 3, true);
            f.Call(DrawEnd, 0, true);
        }
        REQUIRE(f.slow.draw_manager.HasDeferredDraw());
        REQUIRE(f.fast.draw_manager.HasDeferredDraw());
        for (size_t i = 0; i < methods.size(); ++i) {
            f.slow.CallMethod(f.system, methods[i], arguments[i], true);
        }
        f.fast.CallConstBufferWords(f.system, methods.data(), arguments.data(),
                                    static_cast<u32>(methods.size()));
        REQUIRE_FALSE(f.fast.draw_manager.HasDeferredDraw());
        f.Compare();
    }
}

TEST_CASE("Maxwell3D state method runs match single CallMethod writes",
          "[video_core][maxwell_fast_method]") {
    Fixture f;
    std::mt19937 rng{19};
    constexpr u64 kind_method = 2;
    constexpr u64 kind_state_method = 5;
    constexpr u64 is_last = 1ULL << 4;
    constexpr u64 has_segment = 1ULL << 5;
    constexpr u64 direct = 1ULL << 6;
    for (const u32 method : f.state_methods) {
        f.fast.dirty.pipeline_state_registers[method] = method % 5 == 0;
        f.slow.dirty.pipeline_state_registers[method] = method % 5 == 0;
    }
    for (u32 step = 0; step < 5000; ++step) {
        CAPTURE(step);
        if (rng() % 6 == 0) {
            f.Call(ShadowControl, rng() % 4, true);
            f.Compare();
            continue;
        }
        for (auto* engine : {&f.slow, &f.fast}) {
            engine->dirty.flags.reset();
            engine->dirty.pipeline_state_dirty = false;
        }
        const bool tagged = (step % 2) != 0;
        const u64 kind = tagged ? kind_state_method : kind_method;
        const size_t run_len = 1 + rng() % 32;
        std::vector<u64> ring(run_len + 1);
        for (size_t i = 0; i < run_len; ++i) {
            const u32 method = f.state_methods[rng() % f.state_methods.size()];
            const u32 arg = RandomArgument(rng, method, f.slow);
            const u64 flags = (rng() % 2 == 0 ? is_last : 0) | (rng() % 2 == 0 ? direct : 0);
            ring[i] = kind | flags | ReplayWord(method, arg);
            f.slow.CallMethod(f.system, method, arg, (flags & is_last) != 0);
        }
        switch (rng() % 3) {
        case 0:
            ring[run_len] = kind_method | (u64{DrawBegin} << 8);
            break;
        case 1:
            ring[run_len] =
                kind | has_segment | ReplayWord(f.state_methods[0], 1);
            break;
        default:
            ring[run_len] = 3;
            break;
        }
        const size_t consumed = f.fast.CallStateMethodRun(ring.data(), ring.size(), tagged);
        REQUIRE(consumed == run_len);
        REQUIRE(f.fast.dirty.pipeline_state_dirty == f.slow.dirty.pipeline_state_dirty);
        f.Compare();
    }
}

TEST_CASE("Maxwell3D state method runs finish a deferred draw before changing its state",
          "[video_core][maxwell_fast_method]") {
    Fixture f;
    for (const u32 begin : {4U, (1U << 26) | 4U, (1U << 26) | 4U}) {
        f.Call(DrawBegin, begin, true);
        f.Call(MAXWELL3D_REG_INDEX(vertex_buffer.first), 0, true);
        f.Call(MAXWELL3D_REG_INDEX(vertex_buffer.count), 3, true);
        f.Call(DrawEnd, 0, true);
    }
    REQUIRE(f.fast.draw_manager.HasDeferredDraw());

    constexpr u32 method = MAXWELL3D_REG_INDEX(global_base_instance_index);
    REQUIRE_FALSE(f.fast.execution_mask[method]);
    constexpr u64 kind_state_method = 5;
    constexpr std::array entries{kind_state_method | ReplayWord(method, 9),
                                 kind_state_method | ReplayWord(method, 10)};
    f.slow.CallMethod(f.system, method, 9, true);
    f.slow.CallMethod(f.system, method, 10, true);
    REQUIRE(f.fast.CallStateMethodRun(entries.data(), entries.size(), true) == entries.size());
    REQUIRE_FALSE(f.fast.draw_manager.HasDeferredDraw());
    f.Compare();
}

TEST_CASE("GpuSplit CB batching respects device remaps within GPU big pages",
          "[video_core][maxwell_fast_method][gpu_split_dispatch]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    f.system.Initialize();
    Kernel::KProcess process{f.system.Kernel()};
    SCOPE_EXIT { f.system.Kernel().UnregisterKernelObject(&process); };
    auto& table = process.GetPageTable().GetImpl();
    table.Resize(20, 12);
    auto* backing = f.physical.GetPointerFromRaw<u8>(0x10000);
    auto* replacement = f.physical.GetPointerFromRaw<u8>(0x30000);
    for (u64 page = 0; page < 16; ++page) {
        table.entries.GetAndFault(4 + page)
            .Store(false, Common::PageType::Memory, 1,
                   reinterpret_cast<uintptr_t>(backing) - 0x4000);
    }
    table.entries.GetAndFault(0x20).Store(false, Common::PageType::Memory, 1,
                                        reinterpret_cast<uintptr_t>(replacement) - 0x20000);
    process.GetMemory().SetCurrentPageTable(process);
    const auto asid = f.device_memory.RegisterProcess(&process.GetMemory());
    f.device_memory.BindInterface(&f.rasterizer);
    SCOPE_EXIT {
        f.device_memory.Unmap(0x10000, 0x10000);
        f.device_memory.UnregisterProcess(asid);
    };
    f.device_memory.Map(0x10000, 0x4000, 0x10000, asid);
    f.memory.BindRasterizer(&f.rasterizer);
    f.memory.Map(0x100000, 0x10000, 0x10000, Tegra::PTEKind::PITCH, true);
    f.device_memory.Unmap(0x11000, 0x1000);
    f.device_memory.Map(0x11000, 0x20000, 0x1000, asid);
    REQUIRE(f.memory.GetPointer(0x100ffc) == backing + 0xffc);
    REQUIRE(f.memory.GetPointer(0x101000) == replacement);

    for (auto* engine : {&f.slow, &f.fast}) {
        std::memset(backing, 0, 0x10000);
        std::memset(replacement, 0, 0x1000);
        VideoCommon::GpuSplit split;
        Access::Initialize(split, f.system);
        split.MacroWrite(engine, CbAddressHigh, 0);
        split.MacroWrite(engine, CbAddressLow, 0x100ffc);
        split.MacroWrite(engine, CbSize, 8);
        split.MacroWrite(engine, CbOffset, 0);
        split.MacroWrite(engine, CbData, 0x12345678);
        split.MacroWrite(engine, CbData + 1, 0x87654321);
        u64 position{};
        while (position < Access::End(split)) {
            position = Access::Execute(split, position, Access::End(split));
        }
        u32 first{}, second{}, stale{};
        std::memcpy(&first, backing + 0xffc, sizeof(first));
        std::memcpy(&second, replacement, sizeof(second));
        std::memcpy(&stale, backing + 0x1000, sizeof(stale));
        CAPTURE(engine == &f.fast);
        CAPTURE(stale);
        REQUIRE(first == 0x12345678);
        REQUIRE(second == 0x87654321);
        REQUIRE(stale == 0);
        REQUIRE(engine->regs.const_buffer.offset == 8);
    }
    f.Compare();

    constexpr DAddr code = 0x11000;
    auto& pages = Tegra::g_nx2_proven_code_pages[(code >> Tegra::Nx2WrittenPageBits) / 64];
    const u64 saved_pages = pages.exchange(0);
    const bool saved_flag = Tegra::g_nx2_has_proven_code.load();
    SCOPE_EXIT {
        pages.store(saved_pages);
        Tegra::g_nx2_has_proven_code.store(saved_flag);
    };
    Tegra::Nx2MarkProvenCode(code, 4);
    const std::array<u32, 2> data{1, 2};
    const u64 before = Tegra::g_nx2_code_epoch.load();
    f.memory.WriteBlockCached(0x100ff8, data.data(), sizeof(data));
    CHECK(Tegra::g_nx2_code_epoch.load() == before);
    f.memory.WriteBlockCached(0x100ffc, data.data(), sizeof(data));
    const u64 after = Tegra::g_nx2_code_epoch.load();
    CHECK(after > before);
    f.memory.WriteWordsCached(0x100ffc, data.data(), data.size());
    CHECK(Tegra::g_nx2_code_epoch.load() > after);
}

TEST_CASE("GpuSplit dispatch preserves mapped uploads and macro boundaries",
          "[video_core][maxwell_fast_method][gpu_split_dispatch]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    f.system.Initialize();
    Kernel::KProcess process{f.system.Kernel()};
    SCOPE_EXIT { f.system.Kernel().UnregisterKernelObject(&process); };
    auto& table = process.GetPageTable().GetImpl();
    table.Resize(20, 12);
    constexpr GPUVAddr gpu_address = 0x100000;
    constexpr DAddr device_address = 0x10000;
    for (u64 page = 0; page < 3; ++page) {
        const VAddr virtual_address = 0x4000 + page * 0x1000;
        auto* backing = f.physical.GetPointerFromRaw<u8>(0x10000 + page * 0x8000);
        table.entries.GetAndFault(virtual_address >> 12)
            .Store(false, Common::PageType::Memory, 1,
                   reinterpret_cast<uintptr_t>(backing) - virtual_address);
    }
    process.GetMemory().SetCurrentPageTable(process);
    const auto asid = f.device_memory.RegisterProcess(&process.GetMemory());
    f.device_memory.BindInterface(&f.rasterizer);
    SCOPE_EXIT {
        f.device_memory.Unmap(device_address, 0x3000);
        f.device_memory.UnregisterProcess(asid);
    };
    f.device_memory.Map(device_address, 0x4000, 0x3000, asid);
    f.memory.BindRasterizer(&f.rasterizer);
    f.memory.Map(gpu_address, device_address, 0x3000, Tegra::PTEKind::PITCH, false);

    struct Snapshot {
        std::array<u8, 0x3000> bytes{};
        std::array<u32, Maxwell3D::Regs::NUM_REGS> regs{};
        std::array<u32, Maxwell3D::Regs::NUM_REGS> shadow{};
        Maxwell3D::DirtyState::Flags dirty{};
        GPUVAddr segment{};
    };
    const auto snapshot = [&](const Maxwell3D& engine) {
        Snapshot result;
        f.memory.ReadBlockUnsafe(gpu_address, result.bytes.data(), result.bytes.size());
        result.regs = engine.regs.reg_array;
        result.shadow = engine.shadow_state.reg_array;
        result.dirty = engine.dirty.flags;
        result.segment = engine.current_dma_segment;
        return result;
    };

    for (const bool wrap : {false, true}) {
        CAPTURE(wrap);
        std::vector<Snapshot> expected;
        for (auto* engine : {&f.slow, &f.fast}) {
            VideoCommon::GpuSplit split;
            struct ProbeEngine final : Tegra::Engines::EngineInterface {
                u32 writes{};
                void CallMethod(Core::System&, u32, u32, bool) override {
                    ++writes;
                }
                void CallMultiMethod(Core::System&, u32, const u32*, u32 amount, u32) override {
                    writes += amount;
                }
            } probe;
            const u64 start = wrap ? Access::NearWrap() : 0;
            Access::Initialize(split, f.system, start);
            std::vector<u64> boundaries;
            std::array<u8, 0x3000> cleared{};
            f.memory.WriteBlockUnsafe(gpu_address, cleared.data(), cleared.size());
            engine->current_dma_segment = 0;
            engine->dirty.flags.reset();
            const auto state = [&](u32 method, u32 value) {
                split.Method(engine, method, value, true, nullptr);
                boundaries.push_back(Access::End(split));
            };
            const auto direct = [&](u32 method, u32 value) {
                split.MacroWrite(engine, method, value);
                boundaries.push_back(Access::End(split));
            };
            size_t observed{};
            const auto inspect = [&] {
                split.Defer([&, engine] {
                    auto actual = snapshot(*engine);
                    if (engine == &f.slow) {
                        expected.push_back(std::move(actual));
                    } else {
                        REQUIRE(observed < expected.size());
                        const auto& reference = expected[observed];
                        REQUIRE(actual.bytes == reference.bytes);
                        REQUIRE(actual.regs == reference.regs);
                        REQUIRE(actual.shadow == reference.shadow);
                        REQUIRE(actual.dirty == reference.dirty);
                        REQUIRE(actual.segment == reference.segment);
                    }
                    ++observed;
                });
                boundaries.push_back(Access::End(split));
            };
            state(ShadowControl, 0);
            state(CbAddressHigh, 0);
            state(CbAddressLow, static_cast<u32>(gpu_address));
            state(CbSize, 0x3000);
            state(CbOffset, 0xffb);
            direct(MAXWELL3D_REG_INDEX(global_base_instance_index), 17);
            inspect();
            for (u32 i = 0; i < 129; ++i) {
                if (i % 2 == 0) {
                    direct(CbData + i % 16, 0x12340000 + i);
                } else {
                    state(CbData + i % 16, 0x56780000 + i);
                }
            }
            inspect();
            state(ShadowControl, 3);
            state(CbOffset, 0x1ffd);
            for (u32 i = 0; i < 33; ++i) {
                direct(CbData + i % 16, 0xdeadbeef);
            }
            inspect();
            state(ShadowControl, 2);
            state(CbOffset, 0x1ffd);
            direct(DrawBegin, 0);
            direct(DrawEnd, 0);
            direct(DrawBegin, 1u << 26);
            direct(DrawEnd, 0);
            direct(CbData, 0x11223344);
            direct(CbData + 1, 0xaabbccdd);
            const GPUVAddr segment = 0x12345678;
            split.Method(engine, CbData + 2, 0x87654321, false, &segment);
            boundaries.push_back(Access::End(split));
            direct(CbData + 3, 0x76543210);
            split.MacroWrite(&probe, 0x10, 42);
            boundaries.push_back(Access::End(split));
            direct(CbData + 4, 0x65432100);
            const std::array<u32, 3> multi{19, 20, 21};
            split.MultiMethod(engine, CbData, multi.data(), 3, 3, &segment);
            boundaries.push_back(Access::End(split));
            inspect();
            state(CbSize, 7);
            state(CbOffset, 0);
            direct(CbData, 0x99aabbcc);
            direct(CbData + 1, 0xddeeff00);
            inspect();

            u64 position = start;
            if (wrap) {
                for (const u64 available : boundaries) {
                    while (position < available) {
                        position = Access::Execute(split, position, available);
                        REQUIRE(position <= available);
                    }
                }
            } else {
                while (position < Access::End(split)) {
                    position = Access::Execute(split, position, Access::End(split));
                    REQUIRE(position <= Access::End(split));
                }
            }
            REQUIRE(observed == expected.size());
            REQUIRE(probe.writes == 1);
        }
        f.Compare();
    }
}

TEST_CASE("GpuSplit CB batching preserves words at the GPU address space end",
          "[video_core][maxwell_fast_method][gpu_split_dispatch]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    f.system.Initialize();
    Kernel::KProcess process{f.system.Kernel()};
    SCOPE_EXIT { f.system.Kernel().UnregisterKernelObject(&process); };
    auto& table = process.GetPageTable().GetImpl();
    table.Resize(20, 12);
    auto* backing = f.physical.GetPointerFromRaw<u8>(0x10000);
    table.entries.GetAndFault(4).Store(false, Common::PageType::Memory, 1,
                                     reinterpret_cast<uintptr_t>(backing) - 0x4000);
    process.GetMemory().SetCurrentPageTable(process);
    const auto asid = f.device_memory.RegisterProcess(&process.GetMemory());
    f.device_memory.BindInterface(&f.rasterizer);
    SCOPE_EXIT {
        f.device_memory.Unmap(0x10000, 0x1000);
        f.device_memory.UnregisterProcess(asid);
    };
    f.device_memory.Map(0x10000, 0x4000, 0x1000, asid);
    f.memory.BindRasterizer(&f.rasterizer);
    f.memory.Map(0xfffff000, 0x10000, 0x1000, Tegra::PTEKind::PITCH, false);
    for (auto* engine : {&f.slow, &f.fast}) {
        std::memset(backing, 0, 0x1000);
        VideoCommon::GpuSplit split;
        Access::Initialize(split, f.system);
        split.MacroWrite(engine, CbAddressHigh, 0);
        split.MacroWrite(engine, CbAddressLow, 0xfffffffcu);
        split.MacroWrite(engine, CbSize, 8);
        split.MacroWrite(engine, CbOffset, 0);
        split.MacroWrite(engine, CbData, 0x12345678);
        split.MacroWrite(engine, CbData + 1, 0x87654321);
        u64 position{};
        while (position < Access::End(split)) {
            position = Access::Execute(split, position, Access::End(split));
        }
        u32 word{};
        std::memcpy(&word, backing + 0xffc, sizeof(word));
        CAPTURE(engine == &f.fast);
        REQUIRE(word == 0x12345678);
        REQUIRE(engine->regs.const_buffer.offset == 8);
    }
    f.Compare();
}

TEST_CASE("GpuSplit draw.begin repeat counts match separate entries",
          "[video_core][split_writes][draw_begin_coalesce]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    constexpr auto None = VideoCommon::GpuSplit::Effect::None;
    constexpr u32 first = 4;
    constexpr u32 subsequent = (1u << 26) | 4;
    for (const u32 repeats : {0u, 1u, 254u, 255u, 256u, 600u}) {
        for (const bool counted_on_fast : {true, false}) {
            CAPTURE(repeats, counted_on_fast);
            Fixture f;
            Maxwell3D& counted_engine = counted_on_fast ? f.fast : f.slow;
            Maxwell3D& separate_engine = counted_on_fast ? f.slow : f.fast;
            VideoCommon::GpuSplit counted;
            VideoCommon::GpuSplit separate;
            Access::Initialize(counted, f.system);
            Access::Initialize(separate, f.system);
            counted.MacroWrite(&counted_engine, DrawBegin, first);
            separate.MacroWrite(&separate_engine, DrawBegin, first);
            for (u32 i = 0; i <= repeats; ++i) {
                REQUIRE(counted.RepeatableMethod(&counted_engine, DrawBegin, subsequent, true,
                                                 true, None, false) == (i % 256 != 0));
                separate.MacroWrite(&separate_engine, DrawBegin, subsequent);
            }
            const u64 entries = repeats / 256 + 1;
            REQUIRE(Access::End(counted) == 3 + entries);
            for (u64 i = 0; i < entries; ++i) {
                const u64 word = Access::Word(counted, 3 + i);
                REQUIRE(((word >> 24) & 0xff) == (std::min)(repeats - i * 256, u64{255}));
                REQUIRE(((word >> 8) & 0xffff) == DrawBegin);
                REQUIRE(static_cast<u32>(word >> 32) == subsequent);
            }
            for (auto* split : {&counted, &separate}) {
                u64 position{};
                while (position < Access::End(*split)) {
                    position = Access::Execute(*split, position, Access::End(*split));
                }
            }
            REQUIRE(counted_engine.draw_manager.draw_state.instance_count == repeats + 1);
            REQUIRE(counted_engine.draw_manager.draw_state.draw_mode ==
                    Maxwell3D::DrawManager::DrawMode::Instance);
            f.Compare();
        }
    }
}

TEST_CASE("GpuSplit AddInstances matches repeated draw.begin increments",
          "[video_core][maxwell_fast_method][gpu_split_dispatch]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    constexpr u32 subsequent = (1u << 26) | 4;
    for (const u32 repeats : {1u, 7u, 255u, 4096u}) {
        CAPTURE(repeats);
        Fixture f;
        f.Call(DrawBegin, subsequent, true);
        f.Compare();
        f.fast.dirty.flags.reset();
        f.slow.dirty.flags.reset();
        f.fast.dirty.pipeline_state_dirty = false;
        f.slow.dirty.pipeline_state_dirty = false;
        VideoCommon::GpuSplit split;
        Access::Initialize(split, f.system);
        split.AddInstances(&f.fast, repeats);
        REQUIRE(Access::End(split) == 3);
        for (u32 i = 0; i < repeats; ++i) {
            f.slow.CallMethod(f.system, DrawBegin, subsequent, true);
        }
        u64 position{};
        while (position < Access::End(split)) {
            position = Access::Execute(split, position, Access::End(split));
        }
        f.Compare();
        REQUIRE(f.fast.draw_manager.draw_state.instance_count == repeats + 1);
        REQUIRE(f.fast.draw_manager.draw_state.draw_mode ==
                Maxwell3D::DrawManager::DrawMode::Instance);
    }
}

TEST_CASE("GpuSplit FinishMacro flushes deferred instances at its ring position",
          "[video_core][maxwell_fast_method][gpu_split_dispatch]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    constexpr u32 subsequent = (1u << 26) | 4;
    Fixture f;
    f.Call(DrawBegin, subsequent, true);
    f.fast.dirty.flags.reset();
    f.slow.dirty.flags.reset();
    f.fast.dirty.pipeline_state_dirty = false;
    f.slow.dirty.pipeline_state_dirty = false;
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    split.AddInstances(&f.fast, 2);
    split.FinishMacro(&f.fast, VideoCommon::GpuSplit::Effect::None);
    split.AddInstances(&f.fast, 1);
    u64 position{};
    while (position < Access::End(split)) {
        position = Access::Execute(split, position, Access::End(split));
    }
    f.slow.CallMethod(f.system, DrawBegin, subsequent, true);
    f.slow.CallMethod(f.system, DrawBegin, subsequent, true);
    f.slow.draw_manager.DrawDeferred(f.slow);
    f.slow.CallMethod(f.system, DrawBegin, subsequent, true);
    f.Compare();
    REQUIRE(f.fast.draw_manager.draw_state.instance_count == 1);
    REQUIRE(f.fast.draw_manager.draw_state.draw_mode ==
            Maxwell3D::DrawManager::DrawMode::Instance);
}

TEST_CASE("GpuSplit counts a draw.begin repeat only into the unpublished entry before it",
          "[video_core][split_writes][draw_begin_coalesce]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    constexpr auto None = VideoCommon::GpuSplit::Effect::None;
    constexpr u32 subsequent = (1u << 26) | 4;
    Fixture f;
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    const auto repeat = [&](u32 argument, bool verify) {
        return split.RepeatableMethod(&f.fast, DrawBegin, argument, true, true, None, verify);
    };
    REQUIRE(!repeat(subsequent, false));
    REQUIRE(repeat(subsequent, false));
    REQUIRE(Access::End(split) == 3);
    split.Publish();
    REQUIRE(!repeat(subsequent, false));
    REQUIRE(Access::End(split) == 4);
    split.MacroWrite(&f.fast, DrawEnd, 0);
    REQUIRE(!repeat(subsequent, false));
    REQUIRE(!repeat(subsequent | 1, false));
    REQUIRE(!split.RepeatableMethod(&f.fast, DrawBegin, subsequent | 1, true, false, None, false));
    REQUIRE(Access::End(split) == 8);
    REQUIRE(!repeat(subsequent, true));
    REQUIRE(repeat(subsequent, true));
    REQUIRE(repeat(subsequent, true));
    REQUIRE(Access::End(split) == 11);
    REQUIRE(((Access::Word(split, 8) >> 7) & 1) == 0);
    for (const u64 position : {9ULL, 10ULL}) {
        const u64 word = Access::Word(split, position);
        REQUIRE(((word >> 7) & 1) == 1);
        REQUIRE(((word >> 24) & 0xff) == 0);
    }
    u64 position{};
    while (position < Access::End(split)) {
        position = Access::Execute(split, position, Access::End(split));
    }
    REQUIRE(f.fast.draw_manager.draw_state.instance_count == 9);
}

TEST_CASE("Split front native macro fast paths match back execution across shadow RAM modes",
          "[video_core][maxwell_fast_method][native_macro_front]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    const std::array<std::array<u32, 3>, 2> code{MacroFifoEmit(MacroTarget, true), {0, 0, 0}};
    for (const u32 mode : {0U, 1U, 2U, 3U}) {
        CAPTURE(mode);
        Fixture f;
        InstallMacro(f.slow, code);
        InstallMacro(f.fast, code);
        const auto initialize = [&](Maxwell3D& engine) {
            engine.CallMethod(f.system, ShadowControl, 0, true);
            engine.CallMethod(f.system, MacroTarget, 0x1234, true);
            if (mode == 1) {
                engine.CallMethod(f.system, ShadowControl, 1, true);
            } else if (mode == 2) {
                engine.CallMethod(f.system, ShadowControl, 2, true);
                engine.CallMethod(f.system, MacroTarget, 0x5678, true);
            } else if (mode == 3) {
                engine.CallMethod(f.system, ShadowControl, 2, true);
                engine.CallMethod(f.system, MacroTarget, 0x5678, true);
                engine.CallMethod(f.system, ShadowControl, 3, true);
            }
        };
        initialize(f.slow);
        initialize(f.fast);
        VideoCommon::GpuSplit split;
        Access::Initialize(split, f.system);
        f.fast.FrontCallMethod(f.system, split, MacroMethod, 0x9abc, true);
        ExecuteSplit(split);
        f.slow.CallMethod(f.system, MacroMethod, 0x9abc, true);
        f.Compare();
    }
}

TEST_CASE("Split front native macro clears fast skip when shadow RAM control changes",
          "[video_core][maxwell_fast_method][native_macro_front]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    const std::array<std::array<u32, 3>, 3> code{
        MacroConstantEmit(ShadowControl, 0, false),
        MacroConstantEmit(MacroTarget, 0x5678, true),
        {0, 0, 0},
    };
    Fixture f;
    InstallMacro(f.slow, code);
    InstallMacro(f.fast, code);
    const auto initialize = [&](Maxwell3D& engine) {
        engine.CallMethod(f.system, ShadowControl, 0, true);
        engine.CallMethod(f.system, MacroTarget, 0x1234, true);
        engine.CallMethod(f.system, ShadowControl, 2, true);
        engine.CallMethod(f.system, MacroTarget, 0x5678, true);
    };
    initialize(f.slow);
    initialize(f.fast);
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    f.fast.FrontCallMethod(f.system, split, MacroMethod, 0, true);
    ExecuteSplit(split);
    f.slow.CallMethod(f.system, MacroMethod, 0, true);
    f.Compare();
    CHECK(f.fast.shadow_state.reg_array[MacroTarget] == 0x5678);
}

TEST_CASE("Split front native macro direct register reads match back execution",
          "[video_core][maxwell_fast_method][native_macro_front]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    const std::array<std::array<u32, 3>, 2> code{MacroReadEmit(MacroOutput, true), {0, 0, 0}};
    Fixture f;
    InstallMacro(f.slow, code);
    InstallMacro(f.fast, code);
    const auto initialize = [&](Maxwell3D& engine) {
        engine.CallMethod(f.system, ShadowControl, 0, true);
        engine.CallMethod(f.system, MacroTarget, 0xabcdef, true);
    };
    initialize(f.slow);
    initialize(f.fast);
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    f.fast.FrontCallMethod(f.system, split, MacroMethod, MacroTarget, true);
    ExecuteSplit(split);
    f.slow.CallMethod(f.system, MacroMethod, MacroTarget, true);
    f.Compare();
    CHECK(f.fast.regs.reg_array[MacroOutput] == 0xabcdef);
}

TEST_CASE("GpuSplit back loop replays inline state entries across published batches",
          "[video_core][maxwell_fast_method][gpu_split_back_loop]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    f.system.Initialize();
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    std::jthread back([&](std::stop_token token) { Access::BackLoop(split, token); });
    SCOPE_EXIT {
        if (back.joinable()) {
            back.request_stop();
            Access::Wake(split);
            back.join();
        }
    };
    const u32 first = f.state_methods[0];
    split.Method(&f.fast, first, 0x1234, true, nullptr);
    const u64 first_end = Access::End(split);
    Access::Publish(split);
    REQUIRE(Access::WaitConsumed(split, first_end));
    REQUIRE(f.fast.regs.reg_array[first] == 0x1234);

    const u32 second = f.state_methods[1];
    split.Method(&f.fast, second, 0x5678, true, nullptr);
    const u64 second_end = Access::End(split);
    Access::Publish(split);
    REQUIRE(Access::WaitConsumed(split, second_end));
    REQUIRE(f.fast.regs.reg_array[second] == 0x5678);

    u32 block_first = 0;
    bool found_block = false;
    for (size_t i = 0; i + 6 <= f.state_methods.size(); ++i) {
        if (f.state_methods[i + 5] == f.state_methods[i] + 5) {
            block_first = f.state_methods[i];
            found_block = true;
            break;
        }
    }
    REQUIRE(found_block);
    const std::array<u32, 6> arguments{11, 12, 13, 14, 15, 16};
    split.StateMethodRun(&f.fast, block_first, arguments.data(),
                         static_cast<u32>(arguments.size()), VideoCommon::GpuSplit::Effect::Unknown);
    const u64 block_end = Access::End(split);
    Access::Publish(split);
    REQUIRE(Access::WaitConsumed(split, block_end));
    for (size_t i = 0; i < arguments.size(); ++i) {
        REQUIRE(f.fast.regs.reg_array[block_first + i] == arguments[i]);
    }
}

TEST_CASE("Maxwell3D front skips identical store-only index buffer writes",
          "[video_core][maxwell_fast_method][gpu_split_dispatch]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    constexpr u32 IndexFirst = MAXWELL3D_REG_INDEX(index_buffer.first);
    constexpr u32 IndexCount = MAXWELL3D_REG_INDEX(index_buffer.count);
    f.Call(IndexFirst, 7, true);
    f.Compare();
    f.slow.dirty.flags.reset();
    f.fast.dirty.flags.reset();
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    f.fast.FrontCallMethod(f.system, split, IndexFirst, 7, true);
    REQUIRE(Access::End(split) == 0);
    f.fast.FrontCallMethod(f.system, split, IndexFirst, 9, true);
    const u64 changed_end = Access::End(split);
    REQUIRE(changed_end > 0);
    f.slow.CallMethod(f.system, IndexFirst, 9, true);
    f.fast.FrontCallMethod(f.system, split, IndexCount, 5, true);
    const u64 count_end = Access::End(split);
    REQUIRE(count_end > changed_end);
    f.fast.FrontCallMethod(f.system, split, IndexCount, 5, true);
    REQUIRE(Access::End(split) > count_end);
    f.slow.CallMethod(f.system, IndexCount, 5, true);
    f.slow.CallMethod(f.system, IndexCount, 5, true);
    ExecuteSplit(split);
    f.Compare();
}

TEST_CASE("Maxwell3D front skips identical constant buffer binds only in tracked mode",
          "[video_core][maxwell_fast_method][gpu_split_dispatch]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    constexpr u32 Bind0 = MAXWELL3D_REG_INDEX(bind_groups[0].raw_config);
    f.Call(CbAddressHigh, 0, true);
    f.Call(CbAddressLow, 0x2000'0000, true);
    f.Call(CbSize, 0x100, true);
    f.Call(ShadowControl, 0, true);
    f.slow.dirty.flags.reset();
    f.fast.dirty.flags.reset();
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    const u32 bind = 1 | (3U << 4);
    f.fast.FrontCallMethod(f.system, split, Bind0, bind, true);
    const u64 first_end = Access::End(split);
    REQUIRE(first_end > 0);
    f.fast.FrontCallMethod(f.system, split, Bind0, bind, true);
    REQUIRE(Access::End(split) == first_end);
    f.slow.CallMethod(f.system, Bind0, bind, true);
    f.slow.CallMethod(f.system, Bind0, bind, true);
    f.fast.FrontCallMethod(f.system, split, CbSize, 0x200, true);
    const u64 resized_end = Access::End(split);
    f.fast.FrontCallMethod(f.system, split, Bind0, bind, true);
    REQUIRE(Access::End(split) > resized_end);
    f.slow.CallMethod(f.system, CbSize, 0x200, true);
    f.slow.CallMethod(f.system, Bind0, bind, true);
    f.fast.FrontCallMethod(f.system, split, ShadowControl, 2, true);
    const u64 replay_end = Access::End(split);
    f.fast.FrontCallMethod(f.system, split, Bind0, bind, true);
    REQUIRE(Access::End(split) > replay_end);
    f.slow.CallMethod(f.system, ShadowControl, 2, true);
    f.slow.CallMethod(f.system, Bind0, bind, true);
    ExecuteSplit(split);
    for (size_t stage = 0; stage < f.fast.state.shader_stages.size(); ++stage) {
        for (size_t slot = 0; slot < Maxwell3D::Regs::MaxConstBuffers; ++slot) {
            const auto& x = f.fast.state.shader_stages[stage].const_buffers[slot];
            const auto& y = f.slow.state.shader_stages[stage].const_buffers[slot];
            CAPTURE(stage, slot);
            REQUIRE(x.enabled == y.enabled);
            REQUIRE(x.address == y.address);
            REQUIRE(x.size == y.size);
        }
    }
}

TEST_CASE("Maxwell3D front skips identical constant buffer binds with a pending draw",
          "[video_core][maxwell_fast_method][gpu_split_dispatch]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    constexpr u32 Bind0 = MAXWELL3D_REG_INDEX(bind_groups[0].raw_config);
    f.Call(CbAddressHigh, 0, true);
    f.Call(CbAddressLow, 0x2000'0000, true);
    f.Call(CbSize, 0x100, true);
    f.Call(ShadowControl, 0, true);
    constexpr u32 subsequent = (1u << 26) | 4;
    f.Call(DrawBegin, 4, true);
    f.Call(MAXWELL3D_REG_INDEX(vertex_buffer.first), 0, true);
    f.Call(MAXWELL3D_REG_INDEX(vertex_buffer.count), 3, true);
    f.Call(DrawEnd, 0, true);
    f.Call(DrawBegin, subsequent, true);
    f.Call(DrawEnd, 0, true);
    REQUIRE(f.fast.draw_manager.HasDeferredDraw());
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    const u32 bind = 1 | (3U << 4);
    f.fast.FrontCallMethod(f.system, split, Bind0, bind, true);
    const u64 first_end = Access::End(split);
    REQUIRE(first_end > 0);
    f.fast.FrontCallMethod(f.system, split, Bind0, bind, true);
    REQUIRE(Access::End(split) == first_end);
}

TEST_CASE("Maxwell3D front inline upload records placed writes with unknown fallback",
          "[video_core][maxwell_fast_method][gpu_split_dispatch]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    f.system.Initialize();
    Kernel::KProcess process{f.system.Kernel()};
    SCOPE_EXIT {
        f.system.Kernel().UnregisterKernelObject(&process);
    };
    auto& table = process.GetPageTable().GetImpl();
    table.Resize(20, 12);
    constexpr GPUVAddr gpu_address = 0x100000;
    constexpr DAddr device_address = 0x10000;
    auto* backing = f.physical.GetPointerFromRaw<u8>(device_address);
    table.entries.GetAndFault(4).Store(false, Common::PageType::Memory, 1,
                                     reinterpret_cast<uintptr_t>(backing) - 0x4000);
    process.GetMemory().SetCurrentPageTable(process);
    const auto asid = f.device_memory.RegisterProcess(&process.GetMemory());
    f.device_memory.BindInterface(&f.rasterizer);
    SCOPE_EXIT {
        f.device_memory.Unmap(device_address, 0x1000);
        f.device_memory.UnregisterProcess(asid);
    };
    f.device_memory.Map(device_address, 0x4000, 0x1000, asid);
    f.memory.BindRasterizer(&f.rasterizer);
    f.memory.Map(gpu_address, device_address, 0x1000, Tegra::PTEKind::PITCH, false);
    constexpr u32 UploadBase = MAXWELL3D_REG_INDEX(upload);
    constexpr u32 LineLength = UploadBase + 0;
    constexpr u32 LineCount = UploadBase + 1;
    constexpr u32 DestLow = UploadBase + 3;
    const u32 LaunchDMA = MAXWELL3D_REG_INDEX(launch_dma);
    const u32 InlineData = MAXWELL3D_REG_INDEX(inline_data);
    for (auto* engine : {&f.slow, &f.fast}) {
        engine->CallMethod(f.system, LineLength, 16, true);
        engine->CallMethod(f.system, LineCount, 1, true);
        engine->CallMethod(f.system, DestLow, static_cast<u32>(gpu_address), true);
        engine->CallMethod(f.system, LaunchDMA, 1, true);
    }
    VideoCommon::GpuSplit split;
    Access::Initialize(split, f.system);
    f.fast.FrontCallMethod(f.system, split, InlineData, 0x11223344, true);
    const u64 placed_end = Access::End(split);
    REQUIRE(placed_end != 0);
    REQUIRE(split.Writes().LastUnknown() == 0);
    REQUIRE(split.Writes().LastWriteTo(device_address, device_address + 16) == placed_end);

    VideoCommon::GpuSplit fallback;
    Access::Initialize(fallback, f.system);
    f.fast.FrontCallMethod(f.system, fallback, LaunchDMA, 0, true);
    const u64 non_linear_end = Access::End(fallback);
    f.fast.FrontCallMethod(f.system, fallback, InlineData, 0x55667788, true);
    REQUIRE(fallback.Writes().LastUnknown() == Access::End(fallback));
    REQUIRE(Access::End(fallback) > non_linear_end);
}

TEST_CASE("Maxwell3D fast method dispatch cost", "[.][maxwell_fast_method_bench]") {
    Fixture f;
    std::vector<std::pair<u32, u32>> stream;
    std::mt19937 rng{1};
    for (u32 draw = 0; draw < 4096; ++draw) {
        for (u32 i = 0; i < 12; ++i) {
            stream.emplace_back(f.state_methods[rng() % 512], rng() % 8);
        }
        stream.emplace_back(CbOffset, 0x640);
        stream.emplace_back(CbData, draw);
        stream.emplace_back(CbData + 1, 0);
        stream.emplace_back(CbData + 2, draw * 3);
        for (const u32 stage : {0u, 2u, 4u}) {
            stream.emplace_back(static_cast<u32>(MAXWELL3D_REG_INDEX(bind_groups[0].raw_config)) + stage * 8,
                                1 | (rng() % 8) << 4);
        }
        stream.emplace_back(DrawBegin, 0);
        stream.emplace_back(static_cast<u32>(MAXWELL3D_REG_INDEX(vertex_buffer.first)), rng() % 4);
        stream.emplace_back(static_cast<u32>(MAXWELL3D_REG_INDEX(vertex_buffer.count)), 3 + rng() % 4);
        stream.emplace_back(DrawEnd, 0);
    }
    const auto run = [&](Maxwell3D& engine) {
        const auto start = std::chrono::steady_clock::now();
        for (u32 round = 0; round < 50; ++round) {
            for (const auto& [method, argument] : stream) {
                engine.CallMethod(f.system, method, argument, true);
            }
        }
        return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start)
                   .count() /
               (50.0 * static_cast<double>(stream.size()));
    };
    run(f.slow);
    run(f.fast);
    const double slow_ns = run(f.slow);
    const double fast_ns = run(f.fast);
    WARN("CallMethod: " << slow_ns << " ns per method, fast path " << fast_ns << " ns");

    constexpr std::array<u32, 3> methods{CbData, CbData + 1, CbData + 2};
    constexpr std::array<u32, 3> arguments{1, 2, 3};
    constexpr std::array entries{
        ReplayWord(methods[0], arguments[0]), ReplayWord(methods[1], arguments[1]),
        ReplayWord(methods[2], arguments[2]),
    };
    const auto words = [&](bool as_run) {
        const auto start = std::chrono::steady_clock::now();
        for (u32 i = 0; i < 1'000'000; ++i) {
            f.fast.CallMethod(f.system, CbOffset, 0x640, true);
            if (as_run) {
                f.fast.ReplayConstBufferWords(f.system, entries);
            } else {
                for (u32 w = 0; w < 3; ++w) {
                    f.fast.CallMethod(f.system, methods[w], arguments[w], true);
                }
            }
        }
        return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start)
                   .count() /
               1'000'000.0;
    };
    words(false);
    words(true);
    const double single_ns = words(false);
    const double run_ns = words(true);
    WARN("Three constant buffer words: " << single_ns << " ns one by one, " << run_ns
                                         << " ns as a run (unmapped buffer)");
}

TEST_CASE("GpuSplit settles queued semaphore, mirror and syncpoint state",
          "[video_core][maxwell_fast_method][split_acquires]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    using VideoCommon::AcquireUnsettled;
    using VideoCommon::GpuSplit;
    Fixture f;
    f.system.Initialize();
    Tegra::Nx2ClearAsyncReports();
    GpuSplit split;
    Access::Initialize(split, f.system, 10);
    Access::SetConsumed(split, 0);
    constexpr u64 device = (u64{1} << 40) | 0x1000;
    constexpr GPUVAddr gpu = 0x100000;
    split.NoteSemaphoreWrite(device, 7, true);
    auto queued = split.QueuedSemaphoreWriteAt(device);
    REQUIRE(queued);
    CHECK(queued->payload == 7);
    CHECK(queued->known);
    CHECK(queued->position == 10);
    AcquireUnsettled why = AcquireUnsettled::Count;
    auto settled = split.SettledWordAt(f.memory, gpu, device, why);
    REQUIRE(settled);
    CHECK(settled->value == 7);
    REQUIRE(settled->release);
    CHECK(*settled->release == 10);
    split.NoteSemaphoreWrite(device, 0, false);
    CHECK_FALSE(split.SettledWordAt(f.memory, gpu, device, why));
    CHECK(why == AcquireUnsettled::Unknown);
    Access::SetPosition(split, 12);
    split.NoteMirrorSemaphoreWrite(device, 9, true);
    auto mirrored = split.QueuedMirrorSemaphoreWriteAt(device);
    REQUIRE(mirrored);
    CHECK(mirrored->payload == 9);
    CHECK(mirrored->position == 12);
    queued = split.QueuedSemaphoreWriteAt(device);
    REQUIRE(queued);
    CHECK(queued->payload == 9);
    Access::SetConsumed(split, 12);
    CHECK_FALSE(split.QueuedSemaphoreWriteAt(device));
    CHECK_FALSE(split.QueuedMirrorSemaphoreWriteAt(device));

    constexpr GPUVAddr shim = 0x4000;
    f.memory.SetNativeSyncpointShim(shim);
    Access::SetPosition(split, 20);
    split.NoteSyncpointIncrement(5);
    CHECK_FALSE(split.SyncpointIncrementLanded(5));
    why = AcquireUnsettled::Count;
    CHECK_FALSE(split.SettledWordAt(f.memory, shim + 5 * sizeof(u32), 0x2000, why));
    CHECK(why == AcquireUnsettled::Elsewhere);
    Access::SetConsumed(split, 20);
    CHECK(split.SyncpointIncrementLanded(5));
    settled = split.SettledWordAt(f.memory, shim + 5 * sizeof(u32), 0x2000, why);
    REQUIRE(settled);
    CHECK(settled->value ==
          f.system.Host1x().GetSyncpointManager().GetGuestSyncpointValue(5));
    CHECK_FALSE(settled->release);
    f.memory.SetNativeSyncpointShim(0);
    Tegra::Nx2ClearAsyncReports();
}

namespace {

std::array<u32, 3> DmaInstruction(u32 operation, u32 source_a, u32 source_b, u32 method, u32 emit,
                                  bool end = false) {
    std::array<u32, 3> bits{};
    const auto field = [&](u32 offset, u32 count, u32 value) {
        for (u32 bit = 0; bit < count; ++bit) {
            bits[(offset + bit) / 32] |= ((value >> bit) & 1) << ((offset + bit) % 32);
        }
    };
    field(0, 1, end);
    field(10, 5, operation);
    for (u32 lane = 0; lane < 2; ++lane) {
        field(15 + lane * 36, 5, 24);
        field(20 + lane * 36, 5, lane == 0 ? source_a : 24);
        field(25 + lane * 36, 5, lane == 0 ? source_b : 24);
    }
    field(30, 16, method);
    if (method != 0) {
        field(82, 3, 5);
        field(85, 4, emit);
    }
    return {bits[2], bits[1], bits[0]};
}

std::vector<u32> DmaMacro(u32 dma) {
    constexpr u32 load = 28, load_second = 29, zero = 24;
    std::vector<u32> code;
    for (const auto instruction : {
             DmaInstruction(31, load, load_second, 0, 0),
             DmaInstruction(31, load, load_second, 0, 0),
             DmaInstruction(0, zero, zero, 0x154, 3),
             DmaInstruction(0, zero, zero, 0x155, 3),
             DmaInstruction(0, zero, zero, 0x156, 3),
             DmaInstruction(0, zero, zero, dma, 3),
             DmaInstruction(0, zero, zero, 0x156, 3),
             DmaInstruction(0, zero, zero, 0x15c, 3),
             DmaInstruction(30, load, zero, 0x156, 1, true),
             DmaInstruction(0, zero, zero, 0, 0),
         }) {
        code.insert(code.end(), instruction.begin(), instruction.end());
    }
    return code;
}

struct GuestPages {
    static constexpr GPUVAddr GpuAddress = 0x100000;
    static constexpr DAddr DeviceAddress = 0x10000;

    explicit GuestPages(Fixture& f_) : f{f_}, process{f.system.Kernel()} {
        auto& table = process.GetPageTable().GetImpl();
        table.Resize(20, 12);
        constexpr VAddr virtual_address = 0x4000;
        auto* backing = f.physical.GetPointerFromRaw<u8>(0x10000);
        table.entries.GetAndFault(virtual_address >> 12)
            .Store(false, Common::PageType::Memory, 1,
                   reinterpret_cast<uintptr_t>(backing) - virtual_address);
        process.GetMemory().SetCurrentPageTable(process);
        asid = f.device_memory.RegisterProcess(&process.GetMemory());
        f.device_memory.BindInterface(&f.rasterizer);
        f.device_memory.Map(DeviceAddress, virtual_address, 0x1000, asid);
        f.memory.BindRasterizer(&f.rasterizer);
        f.memory.Map(GpuAddress, DeviceAddress, 0x1000, Tegra::PTEKind::PITCH, false);
        channel.memory_manager = std::shared_ptr<Tegra::MemoryManager>{
            std::shared_ptr<Tegra::MemoryManager>{}, &f.memory};
    }

    ~GuestPages() {
        f.device_memory.Unmap(DeviceAddress, 0x1000);
        f.device_memory.UnregisterProcess(asid);
        f.system.Kernel().UnregisterKernelObject(&process);
    }

    Fixture& f;
    Kernel::KProcess process;
    Core::Asid asid{};
    Tegra::Control::ChannelState channel{0};
};

}

TEST_CASE("MME reductions follow the operation, sign and size fields",
          "[video_core][maxwell_fast_method][mme_dma]") {
    using Tegra::MmeDma::Reduce;
    CHECK(Reduce(0, 0xffffffff, 2) == 1);
    CHECK(Reduce(0x100, 0xffffffff, 2) == 0x1'0000'0001);
    CHECK(Reduce(1, 0xffffffff, 2) == 2);
    CHECK(Reduce(0x11, 0xffffffff, 2) == 0xffffffff);
    CHECK(Reduce(0x12, 0xffffffff, 2) == 2);
    CHECK(Reduce(0x102, ~u64{0}, 2) == ~u64{0});
    CHECK(Reduce(0x112, ~u64{0}, 2) == 2);
    CHECK(Reduce(3, 6, 0xffffffff) == 7);
    CHECK(Reduce(3, 7, 7) == 0);
    CHECK(Reduce(4, 0, 9) == 9);
    CHECK(Reduce(5, 6, 3) == 2);
    CHECK(Reduce(6, 6, 3) == 7);
    CHECK(Reduce(7, 6, 3) == 5);
    for (u32 operation = 0; operation < 8; ++operation) {
        for (const u32 value : {0U, 1U, 7U, 0x80000000U, ~0U}) {
            for (const u32 operand : {0U, 1U, 7U, 0x80000000U, ~0U}) {
                for (const bool is_signed : {false, true}) {
                    CAPTURE(operation, value, operand, is_signed);
                    CHECK(Reduce(operation | (is_signed ? 0x10U : 0U), value, operand) ==
                          Tegra::ReduceSemaphore(operation, is_signed, value, operand));
                }
            }
        }
    }
}

TEST_CASE("MME DMA writes and reductions reach guest memory from every macro path",
          "[video_core][maxwell_fast_method][mme_dma]") {
    using Access = VideoCommon::GpuSplitTestAccess;
    Fixture f;
    f.system.Initialize();
    GuestPages pages{f};
    f.rasterizer.InitializeChannel(pages.channel);
    f.rasterizer.BindChannel(pages.channel);
    SCOPE_EXIT { f.rasterizer.ReleaseChannel(pages.channel.bind_id); };
    auto context = std::make_shared<Tegra::NativeMacroContext>();
    context->engine.native_turing = true;
    context->compute_engine.native_turing = true;
    constexpr GPUVAddr target = GuestPages::GpuAddress + 0x20;

    for (const u32 path : {0U, 1U, 2U, 3U}) {
        CAPTURE(path);
        const auto maxwell_storage = std::make_unique<Maxwell3D>(f.memory);
        Maxwell3D& maxwell = *maxwell_storage;
        maxwell.BindRasterizer(&f.rasterizer);
        maxwell.SetNativeMacroContext(context);
        maxwell.SetNativeTuringMacroMode(true);
        const auto compute_storage =
            std::make_unique<Tegra::Engines::KeplerCompute>(f.memory);
        Tegra::Engines::KeplerCompute& compute = *compute_storage;
        compute.BindRasterizer(&f.rasterizer);
        compute.SetNativeMacroMode(&context->engine, context->positions, context.get());
        compute.SetNativeDataRam(&maxwell.GetNativeDataRam());
        VideoCommon::GpuSplit split;
        Access::Initialize(split, f.system);
        u64 position = 0;
        const bool on_front = path >= 2;
        const auto call = [&](bool use_compute, u32 method, u32 value, bool last) {
            if (on_front) {
                if (use_compute) {
                    compute.FrontCallMethod(f.system, split, method, value, last, nullptr);
                } else {
                    maxwell.FrontCallMethod(f.system, split, method, value, last);
                }
            } else if (use_compute) {
                compute.CallMethod(f.system, method, value, last);
            } else {
                maxwell.CallMethod(f.system, method, value, last);
            }
        };
        const auto finish = [&] {
            while (position < Access::End(split)) {
                position = Access::Execute(split, position, Access::End(split));
            }
        };
        constexpr u32 write_start = 0x40, reduce_start = 0x60;
        for (const auto& [start, dma] : {std::pair{write_start, 0x159U}, {reduce_start, 0x15aU}}) {
            call(false, 0x45, start, true);
            for (const u32 word : DmaMacro(dma)) {
                call(false, 0x46, word, true);
            }
        }
        const bool use_compute = path == 1 || path == 3;
        call(use_compute, 0x47, 5, true);
        call(use_compute, 0x48, write_start, true);
        call(use_compute, 0x48, reduce_start, true);
        const auto run = [&](u32 entry, const std::vector<u32>& parameters) {
            for (size_t i = 0; i < parameters.size(); ++i) {
                call(use_compute, 0xe00 + entry * 2, parameters[i], i + 1 == parameters.size());
            }
        };
        const std::array<u32, 3> initial{1, 2, 3};
        f.memory.WriteBlockUnsafe(target, initial.data(), sizeof(initial));
        auto& ram = maxwell.GetNativeDataRam();
        const u32 low = static_cast<u32>(target);
        run(5, {0x300, 0xffffffff, 0x301, 0x11, 0, low, 0x300, 2, 0x10, 0xabcd, 0x10});
        CHECK(ram[0x10] == 0xabcd);
        if (on_front) {
            CHECK(f.memory.Read<u32>(target) == 1);
        }
        finish();
        CHECK(f.memory.Read<u32>(target) == 0xffffffff);
        CHECK(f.memory.Read<u32>(target + 4) == 0x11);
        CHECK(f.memory.Read<u32>(target + 8) == 3);
        for (u32 repeat = 0; repeat < 2; ++repeat) {
            run(6, {0x300, 2, 0x301, 0, 0, low, 0x300, 0x100, 0x11, 0x1234, 0x11});
        }
        finish();
        CHECK(ram[0x11] == 0x1234);
        CHECK(f.memory.Read<u32>(target) == 3);
        CHECK(f.memory.Read<u32>(target + 4) == 0x12);
        CHECK(f.memory.Read<u32>(target + 8) == 3);
        CHECK_FALSE(context->engine.native_execution_failed);
        CHECK_FALSE(context->compute_engine.native_execution_failed);

        if (use_compute) {
            const auto other = DmaMacro(0x15b);
            call(true, 0x45, write_start, true);
            for (const u32 word : other) {
                call(true, 0x46, word, true);
            }
            run(5, {0x300, 7, 0x301, 8, 0, low, 0x300, 2, 0x12, 0x77, 0x12});
            finish();
            CHECK(ram[0x12] == 0x77);
            CHECK(f.memory.Read<u32>(target) == 3);
            CHECK_FALSE(context->compute_engine.native_execution_failed);
        }
    }
}

TEST_CASE("Compute macro starts belong to the channel that bound them",
          "[video_core][maxwell_fast_method][mme_dma]") {
    Fixture f;
    auto context = std::make_shared<Tegra::NativeMacroContext>();
    context->engine.native_turing = true;
    context->compute_engine.native_turing = true;
    std::array<u32, 0xc00> ram{};
    const auto store = [](Tegra::MacroEngine& engine, u32 start, u32 source_value) {
        engine.ClearCode(start);
        for (const auto instruction : {DmaInstruction(31, 28, source_value, 0, 0, true),
                                       DmaInstruction(0, 24, 24, 0, 0)}) {
            for (const u32 word : instruction) {
                engine.AddCode(0, word);
            }
        }
    };
    store(context->engine, 0x10, 28);
    store(context->engine, 0x20, 24);
    Tegra::Engines::KeplerCompute first{f.memory}, second{f.memory};
    for (auto* compute : {&first, &second}) {
        compute->BindRasterizer(&f.rasterizer);
        compute->SetNativeMacroMode(&context->engine, context->positions, context.get());
        compute->SetNativeDataRam(&ram);
    }
    const auto bind = [&](auto& compute, u32 start) {
        compute.CallMethod(f.system, 0x47, 3, true);
        compute.CallMethod(f.system, 0x48, start, true);
    };
    bind(first, 0x10);
    bind(second, 0x20);
    first.CallMethod(f.system, 0xe06, 0x55, true);
    CHECK(ram[0x55] == 0x55);
    second.CallMethod(f.system, 0xe06, 0x55, true);
    CHECK(ram[0x55] == 0);
    first.CallMethod(f.system, 0xe06, 0x55, true);
    CHECK(ram[0x55] == 0x55);
    CHECK_FALSE(context->engine.native_execution_failed);
}
