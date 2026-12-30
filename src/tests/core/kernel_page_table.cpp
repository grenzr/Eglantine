// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "common/literals.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/file_sys/program_metadata.h"
#include "core/hle/kernel/k_memory_manager.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_thread.h"
#include "core/hle/kernel/kernel.h"
#include "core/memory.h"
#include "tests/core/system_test_context.h"

namespace {

using namespace Common::Literals;

constexpr size_t CodeSize = 4 * Kernel::PageSize;

class LoadedProcessEnvironment {
public:
    LoadedProcessEnvironment() {
        system.Initialize();
        auto& kernel = system.Kernel();
        bootstrap.emplace(kernel);
        REQUIRE(
            Kernel::KThread::InitializeDummyThread(system, &*bootstrap, nullptr).IsSuccess());
        kernel.SetCurrentEmuThread(&*bootstrap);
        kernel.Initialize();

        process = LoadProcess();
        kernel.AppendNewProcess(process);

        REQUIRE(process->GetResourceLimit()->Reserve(
            kernel, Kernel::LimitableResource::ThreadCountMax, 1));
        thread = Kernel::KThread::Create(kernel);
        REQUIRE(thread != nullptr);
        REQUIRE(Kernel::KThread::InitializeDummyThread(system, thread, process).IsSuccess());
        Kernel::KThread::Register(kernel, thread);
        kernel.SetCurrentEmuThread(thread);
    }

    ~LoadedProcessEnvironment() {
        auto& kernel = system.Kernel();
        kernel.SetCurrentEmuThread(&*bootstrap);
        thread->Close(kernel);
        kernel.RemoveProcess(process);
        process->Close(kernel);
        system.CoreTiming().ClearPendingEvents();
        kernel.Shutdown();
        kernel.SetCurrentEmuThread(nullptr);
        kernel.UnregisterKernelObject(&*bootstrap);
    }

    Kernel::KProcess* LoadProcess() {
        auto& kernel = system.Kernel();
        auto* const loaded = Kernel::KProcess::Create(kernel);
        REQUIRE(loaded != nullptr);
        REQUIRE(loaded
                    ->LoadFromMetadata(kernel, FileSys::ProgramMetadata::GetDefault(), CodeSize, 0,
                                       0)
                    .IsSuccess());
        Kernel::KProcess::Register(kernel, loaded);
        return loaded;
    }

    size_t FreeApplicationMemory() {
        return system.Kernel().MemoryManager().GetFreeSize(
            Kernel::KMemoryManager::Pool::Application);
    }

    ScopedSystemTestContext context;
    Core::System system;
    std::optional<Kernel::KThread> bootstrap;
    Kernel::KProcess* process{};
    Kernel::KThread* thread{};
};

}

TEST_CASE("Physical memory can be unmapped from the middle of a large mapping",
          "[core][kernel][page_table]") {
    LoadedProcessEnvironment environment;
    auto& page_table = environment.process->GetPageTable();
    auto& memory = environment.process->GetMemory();
    const u64 base = GetInteger(page_table.GetAliasRegionStart());
    constexpr size_t MappedSize = 4_MiB;
    constexpr size_t HoleOffset = 2_MiB + 3 * Kernel::PageSize;
    constexpr size_t HoleSize = 5 * Kernel::PageSize;
    constexpr u64 LastWord = sizeof(u64);
    const size_t free_before = environment.FreeApplicationMemory();

    REQUIRE(page_table.MapPhysicalMemory(base, MappedSize).IsSuccess());
    CHECK(environment.FreeApplicationMemory() == free_before - MappedSize);
    memory.Write64(base, 0x1111);
    memory.Write64(base + HoleOffset - LastWord, 0x2222);
    memory.Write64(base + HoleOffset, 0x3333);
    memory.Write64(base + HoleOffset + HoleSize, 0x4444);
    memory.Write64(base + MappedSize - LastWord, 0x5555);

    REQUIRE(page_table.UnmapPhysicalMemory(base + HoleOffset, HoleSize).IsSuccess());
    CHECK(environment.FreeApplicationMemory() == free_before - MappedSize + HoleSize);
    CHECK(memory.IsValidVirtualAddressRange(base, HoleOffset));
    for (size_t offset = 0; offset < HoleSize; offset += Kernel::PageSize) {
        CHECK_FALSE(memory.IsValidVirtualAddress(base + HoleOffset + offset));
    }
    CHECK(memory.IsValidVirtualAddressRange(base + HoleOffset + HoleSize,
                                            MappedSize - HoleOffset - HoleSize));
    CHECK(memory.Read64(base) == 0x1111);
    CHECK(memory.Read64(base + HoleOffset - LastWord) == 0x2222);
    CHECK(memory.Read64(base + HoleOffset + HoleSize) == 0x4444);
    CHECK(memory.Read64(base + MappedSize - LastWord) == 0x5555);

    REQUIRE(page_table.MapPhysicalMemory(base, MappedSize).IsSuccess());
    CHECK(environment.FreeApplicationMemory() == free_before - MappedSize);
    CHECK(memory.IsValidVirtualAddressRange(base, MappedSize));
    CHECK(memory.Read64(base + HoleOffset) != 0x3333);
    CHECK(memory.Read64(base + HoleOffset - LastWord) == 0x2222);
    CHECK(memory.Read64(base + HoleOffset + HoleSize) == 0x4444);

    REQUIRE(page_table.UnmapPhysicalMemory(base, MappedSize).IsSuccess());
    CHECK(environment.FreeApplicationMemory() == free_before);
    CHECK_FALSE(memory.IsValidVirtualAddress(base));
}
