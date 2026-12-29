// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <memory>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "common/fs/path_util.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/file_sys/registered_cache.h"
#include "core/file_sys/vfs/vfs_real.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/graphics_context.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/service/am/applet_manager.h"
#include "core/hle/service/filesystem/filesystem.h"
#include "tests/core/system_test_context.h"
#include "tests/temp_path.h"

namespace {

#ifdef _WIN32
constexpr auto UnsupportedWindowSystem = Core::Frontend::WindowSystemType::X11;
#else
constexpr auto UnsupportedWindowSystem = Core::Frontend::WindowSystemType::Windows;
#endif

class UnpresentableWindow final : public Core::Frontend::EmuWindow {
public:
    UnpresentableWindow() {
        window_info.type = UnsupportedWindowSystem;
    }

    std::unique_ptr<Core::Frontend::GraphicsContext> CreateSharedContext() const override {
        return std::make_unique<Core::Frontend::GraphicsContext>();
    }

    bool IsShown() const override {
        return false;
    }
};

class ProgramEnvironment {
public:
    ProgramEnvironment() {
        Common::FS::SetEdenPath(Common::FS::EdenPath::CacheDir, cache.Path());
    }
    ~ProgramEnvironment() {
        Common::FS::SetEdenPath(Common::FS::EdenPath::CacheDir, previous_cache);
        Settings::values.memory_layout_mode.SetGlobal(true);
        Settings::SetCurrentProgramIsSwitch2(false);
        Settings::SetCurrentProgramID(program_id);
    }

private:
    Tests::TempDir cache{"failed-gpu-start"};
    std::filesystem::path previous_cache{
        Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir)};
    u64 program_id{Settings::GetCurrentProgramID()};
};

}

TEST_CASE("A failed GPU start ends the load without running the program", "[core][gpu_start]") {
    ScopedSystemTestContext environment;
    ProgramEnvironment program_environment;
    const std::string program = std::string{EGLANTINE_NX_FIXTURE_DIR} + "/lichii_synthetic.nx";
    REQUIRE(Settings::values.renderer_backend.GetValue() == Settings::RendererBackend::Vulkan);

    Core::System system;
    system.Initialize();
    system.SetContentProvider(std::make_unique<FileSys::ContentProviderUnion>());
    system.SetFilesystem(std::make_shared<FileSys::RealVfsFilesystem>());
    system.GetFileSystemController().CreateFactories(*system.GetFilesystem());

    UnpresentableWindow window;
    for (int attempt = 0; attempt < 2; ++attempt) {
        Service::AM::FrontendAppletParameters parameters{
            .applet_id = Service::AM::AppletId::Application,
        };
        REQUIRE(system.Load(window, program, parameters) ==
                Core::SystemResultStatus::ErrorVideoCore);
        REQUIRE(Settings::CurrentProgramIsSwitch2());
        CHECK_FALSE(system.IsPoweredOn());
        CHECK(system.Kernel().ApplicationProcess() == nullptr);
    }
}
