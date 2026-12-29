// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_resource_limit.h"
#include "core/hle/kernel/k_thread.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/service/os/mutex.h"
#include "core/hle/service/server_manager.h"
#include "tests/core/system_test_context.h"

namespace {

class ServiceProcessEnvironment {
public:
    ServiceProcessEnvironment() {
        system.Initialize();
        auto& kernel = system.Kernel();
        bootstrap.emplace(kernel);
        REQUIRE(
            Kernel::KThread::InitializeDummyThread(system, &*bootstrap, nullptr).IsSuccess());
        kernel.SetCurrentEmuThread(&*bootstrap);
        kernel.Initialize();

        process = Kernel::KProcess::Create(kernel);
        REQUIRE(process != nullptr);
        REQUIRE(process->Initialize(kernel, Kernel::Svc::CreateProcessParameter{},
                                    kernel.GetSystemResourceLimit(), false)
                    .IsSuccess());
        Kernel::KProcess::Register(kernel, process);

        REQUIRE(process->GetResourceLimit()->Reserve(
            kernel, Kernel::LimitableResource::ThreadCountMax, 1));
        service_thread = Kernel::KThread::Create(kernel);
        REQUIRE(service_thread != nullptr);
        REQUIRE(
            Kernel::KThread::InitializeDummyThread(system, service_thread, process).IsSuccess());
        Kernel::KThread::Register(kernel, service_thread);
        kernel.SetCurrentEmuThread(service_thread);
    }

    ~ServiceProcessEnvironment() {
        auto& kernel = system.Kernel();
        kernel.SetCurrentEmuThread(&*bootstrap);
        service_thread->Close(kernel);
        process->Close(kernel);
        system.CoreTiming().ClearPendingEvents();
        kernel.Shutdown();
        kernel.SetCurrentEmuThread(nullptr);
        kernel.UnregisterKernelObject(&*bootstrap);
    }

    s64 ReservedEvents() {
        return process->GetResourceLimit()->GetCurrentValue(
            Kernel::LimitableResource::EventCountMax);
    }

    ScopedSystemTestContext context;
    Core::System system;
    std::optional<Kernel::KThread> bootstrap;
    Kernel::KProcess* process{};
    Kernel::KThread* service_thread{};
};

}

TEST_CASE("Service mutex events belong to the process that creates them", "[core][kernel]") {
    ServiceProcessEnvironment environment;
    const s64 reserved_events = environment.ReservedEvents();
    const u32 process_references = environment.process->GetReferenceCount();
    {
        Service::Mutex mutex{environment.system};
        CHECK(environment.ReservedEvents() == reserved_events + 1);
        CHECK(environment.process->GetReferenceCount() == process_references + 1);
        mutex.lock();
        mutex.unlock();
    }
    CHECK(environment.ReservedEvents() == reserved_events);
    CHECK(environment.process->GetReferenceCount() == process_references);
}

TEST_CASE("Server manager events belong to the service process", "[core][kernel]") {
    ServiceProcessEnvironment environment;
    auto& kernel = environment.system.Kernel();
    const s64 reserved_events = environment.ReservedEvents();
    const u32 process_references = environment.process->GetReferenceCount();
    Kernel::KEvent* deferral_event{};
    {
        Service::ServerManager server_manager{environment.system};
        CHECK(environment.ReservedEvents() == reserved_events + 2);
        REQUIRE(server_manager.ManageDeferral(&deferral_event).IsSuccess());
        CHECK(deferral_event->GetOwner() == environment.process);
        CHECK(environment.ReservedEvents() == reserved_events + 3);
        server_manager.RequestStop();
        REQUIRE(server_manager.LoopProcess().IsSuccess());
    }
    CHECK(environment.ReservedEvents() == reserved_events + 1);
    deferral_event->Close(kernel);
    CHECK(environment.ReservedEvents() == reserved_events);
    CHECK(environment.process->GetReferenceCount() == process_references);
}
