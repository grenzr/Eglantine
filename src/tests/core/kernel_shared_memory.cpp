// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "common/literals.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/file_sys/program_metadata.h"
#include "core/hle/kernel/k_memory_manager.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_resource_limit.h"
#include "core/hle/kernel/k_shared_memory.h"
#include "core/hle/kernel/k_thread.h"
#include "core/hle/kernel/kernel.h"
#include "core/memory.h"
#include "tests/core/system_test_context.h"

namespace {

using namespace Common::Literals;

class KernelEnvironment {
public:
    KernelEnvironment() {
        system.Initialize();
        auto& kernel = system.Kernel();
        thread.emplace(kernel);
        REQUIRE(Kernel::KThread::InitializeDummyThread(system, &*thread, nullptr).IsSuccess());
        kernel.SetCurrentEmuThread(&*thread);
        kernel.Initialize();
    }

    ~KernelEnvironment() {
        auto& kernel = system.Kernel();
        system.CoreTiming().ClearPendingEvents();
        kernel.Shutdown();
        kernel.SetCurrentEmuThread(nullptr);
        kernel.UnregisterKernelObject(&*thread);
    }

    Kernel::KSharedMemory* CreateSharedMemory(size_t size) {
        auto& kernel = system.Kernel();
        auto* const memory = Kernel::KSharedMemory::Create(kernel);
        REQUIRE(memory != nullptr);
        REQUIRE(memory
                    ->Initialize(kernel, system.DeviceMemory(), nullptr,
                                 Kernel::Svc::MemoryPermission::None,
                                 Kernel::Svc::MemoryPermission::Read, size)
                    .IsSuccess());
        Kernel::KSharedMemory::Register(kernel, memory);
        return memory;
    }

    s64 ReservedMemory() {
        return system.Kernel().GetSystemResourceLimit()->GetCurrentValue(
            Kernel::LimitableResource::PhysicalMemoryMax);
    }

    size_t FreeSecureMemory() {
        return system.Kernel().MemoryManager().GetFreeSize(Kernel::KMemoryManager::Pool::Secure);
    }

    ScopedSystemTestContext context;
    Core::System system;
    std::optional<Kernel::KThread> thread;
};

}

TEST_CASE("Shared memory returns exactly the memory it reserved", "[core][kernel][shared_memory]") {
    KernelEnvironment environment;
    const size_t size =
        GENERATE(size_t{1}, Kernel::PageSize, Kernel::PageSize + 1, 3 * Kernel::PageSize - 8);
    const s64 reserved_before = environment.ReservedMemory();
    const size_t free_before = environment.FreeSecureMemory();

    auto* const memory = environment.CreateSharedMemory(size);
    CHECK(memory->GetSize() % Kernel::PageSize == 0);
    CHECK(memory->GetSize() >= size);
    CHECK(environment.ReservedMemory() == reserved_before + static_cast<s64>(memory->GetSize()));
    CHECK(environment.FreeSecureMemory() == free_before - memory->GetSize());

    memory->Close(environment.system.Kernel());
    CHECK(environment.ReservedMemory() == reserved_before);
    CHECK(environment.FreeSecureMemory() == free_before);
}

TEST_CASE("Shared memory is one host range that a process sees page by page",
          "[core][kernel][shared_memory]") {
    KernelEnvironment environment;
    auto& kernel = environment.system.Kernel();
    constexpr size_t Size = 6_MiB + Kernel::PageSize;
    auto* const memory = environment.CreateSharedMemory(Size);
    u8* const host = memory->GetPointer();
    for (size_t offset = 0; offset < Size; offset += Kernel::PageSize) {
        host[offset] = static_cast<u8>(offset / Kernel::PageSize * 7 + 1);
    }

    auto* const process = Kernel::KProcess::Create(kernel);
    REQUIRE(process != nullptr);
    REQUIRE(process
                ->LoadFromMetadata(kernel, FileSys::ProgramMetadata::GetDefault(),
                                   Kernel::PageSize, 0, 0)
                .IsSuccess());
    Kernel::KProcess::Register(kernel, process);
    const Kernel::KProcessAddress address = process->GetPageTable().GetAliasCodeRegionStart() +
                                            64_MiB;
    REQUIRE(
        memory->Map(*process, address, Size, Kernel::Svc::MemoryPermission::Read).IsSuccess());

    size_t mismatches = 0;
    for (size_t offset = 0; offset < Size; offset += Kernel::PageSize) {
        const u8 expected = static_cast<u8>(offset / Kernel::PageSize * 7 + 1);
        mismatches += process->GetMemory().Read8(GetInteger(address) + offset) != expected;
        mismatches += process->GetMemory().GetPointer(address + offset) != host + offset;
    }
    CHECK(mismatches == 0);

    REQUIRE(memory->Unmap(*process, address, Size).IsSuccess());
    process->Close(kernel);
    memory->Close(kernel);
}
