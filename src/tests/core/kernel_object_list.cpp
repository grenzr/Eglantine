// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_thread.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/service/os/process.h"
#include "core/loader/loader.h"
#include "tests/core/system_test_context.h"

namespace {

class FailingLoader final : public Loader::AppLoader {
public:
    explicit FailingLoader(bool initialize_process_)
        : AppLoader{nullptr}, initialize_process{initialize_process_} {}

    Loader::FileType GetFileType() const override {
        return Loader::FileType::Unknown;
    }

    LoadResult Load(Kernel::KProcess& process, Core::System& system) override {
        loaded_process = &process;
        if (initialize_process) {
            auto& kernel = system.Kernel();
            initialized = process
                              .Initialize(kernel, Kernel::Svc::CreateProcessParameter{},
                                          kernel.GetSystemResourceLimit(), false)
                              .IsSuccess();
        }
        return {Loader::ResultStatus::ErrorNullFile, {}};
    }

    Kernel::KProcess* loaded_process{};
    bool initialized{};

private:
    bool initialize_process;
};

bool IsListed(const Kernel::KAutoObjectWithList& object) {
    return object.is_linked();
}

class KernelEnvironment {
public:
    KernelEnvironment() {
        system.Initialize();
        auto& kernel = system.Kernel();
        bootstrap.emplace(kernel);
        REQUIRE(
            Kernel::KThread::InitializeDummyThread(system, &*bootstrap, nullptr).IsSuccess());
        kernel.SetCurrentEmuThread(&*bootstrap);
        kernel.Initialize();
    }

    ~KernelEnvironment() {
        auto& kernel = system.Kernel();
        system.CoreTiming().ClearPendingEvents();
        kernel.Shutdown();
        kernel.SetCurrentEmuThread(nullptr);
        kernel.UnregisterKernelObject(&*bootstrap);
    }

    ScopedSystemTestContext context;
    Core::System system;
    std::optional<Kernel::KThread> bootstrap;
};

void CheckAddressIsReusable(bool initialize_process) {
    KernelEnvironment environment;
    auto& system = environment.system;
    auto& kernel = system.Kernel();

    FailingLoader loader{initialize_process};
    Loader::ResultStatus status{};
    Service::Process process{system};
    REQUIRE_FALSE(process.Initialize(loader, status));
    REQUIRE(status == Loader::ResultStatus::ErrorNullFile);
    REQUIRE(loader.initialized == initialize_process);

    auto* const reused = Kernel::KProcess::Create(kernel);
    REQUIRE(reused == loader.loaded_process);
    CHECK_FALSE(IsListed(*reused));
    Kernel::KProcess::Register(kernel, reused);
    CHECK(IsListed(*reused));
    reused->Close(kernel);
}

}

TEST_CASE("A process whose load fails before it is initialized leaves the object list",
          "[core][kernel]") {
    CheckAddressIsReusable(false);
}

TEST_CASE("A process whose load fails after it is initialized leaves the object list",
          "[core][kernel]") {
    CheckAddressIsReusable(true);
}

TEST_CASE("A process that was never registered can be closed", "[core][kernel]") {
    KernelEnvironment environment;
    auto& kernel = environment.system.Kernel();

    auto* const process = Kernel::KProcess::Create(kernel);
    REQUIRE(process != nullptr);
    REQUIRE(process->Initialize(kernel, Kernel::Svc::CreateProcessParameter{},
                                kernel.GetSystemResourceLimit(), false)
                .IsSuccess());
    REQUIRE_FALSE(IsListed(*process));
    process->Close(kernel);

    auto* const next = Kernel::KProcess::Create(kernel);
    REQUIRE(next != nullptr);
    Kernel::KProcess::Register(kernel, next);
    CHECK(IsListed(*next));
    next->Close(kernel);
}
