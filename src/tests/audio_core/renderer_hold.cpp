// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "audio_core/adsp/apps/audio_renderer/audio_renderer.h"
#include "audio_core/renderer/command/command_list_header.h"
#include "audio_core/sink/null_sink.h"
#include "core/core.h"
#include "tests/core/system_test_context.h"

TEST_CASE("A held audio renderer session keeps its commands until they are discarded",
          "[audio_core]") {
    ScopedSystemTestContext environment;
    Core::System system;
    system.Initialize();
    AudioCore::Sink::NullSink sink{""};
    AudioCore::ADSP::AudioRenderer::AudioRenderer renderer{system, sink};
    renderer.Start();

    constexpr s32 session = 1;
    auto commands = std::make_unique<AudioCore::Renderer::CommandListHeader>();
    renderer.HoldCommands(session, true);
    renderer.SetCommandBuffer(session, reinterpret_cast<AudioCore::CpuAddr>(commands.get()),
                              sizeof(*commands), 1, 0, nullptr, false);

    std::atomic<bool> rendered{false};
    std::thread manager{[&] {
        renderer.Signal();
        renderer.Wait();
        rendered = true;
    }};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    while (!renderer.IsWaitingForHold(session) && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    CHECK(renderer.IsWaitingForHold(session));
    CHECK_FALSE(rendered);

    const auto wait_for_render = [&] {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (!rendered && std::chrono::steady_clock::now() < end) {
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        return rendered.load();
    };
    renderer.DiscardCommands(session);
    CHECK(wait_for_render());
    renderer.HoldCommands(session, false);
    manager.join();
    commands.reset();
    CHECK_FALSE(renderer.IsWaitingForHold(session));
    CHECK(renderer.GetRemainCommandCount(session) == 0);

    renderer.HoldCommands(session, true);
    renderer.Signal();
    renderer.Wait();
    renderer.HoldCommands(session, false);
    renderer.Stop();
}
