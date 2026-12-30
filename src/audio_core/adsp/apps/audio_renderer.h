// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <span>
#include <thread>

#include "audio_core/adsp/mailbox.h"
#include "audio_core/common.h"
#include "audio_core/renderer/command/command_list_header.h"
#include "common/common_types.h"
#include "common/polyfill_thread.h"
#include "common/thread.h"

namespace Kernel {
class KProcess;
}

namespace AudioCore::ADSP::AudioRenderer {

struct CommandBuffer {
    CpuAddr buffer{};
    u64 size{};
    u64 time_limit{};
    u64 applet_resource_user_id{};
    Kernel::KProcess* process{};
    bool reset_buffer{};
    u32 remaining_command_count{};
    u64 render_time_taken_us{};
};

}

namespace Core {
namespace Memory {
class Memory;
}
class System;
}

namespace Kernel {
class KProcess;
}

namespace AudioCore {
namespace Sink {
class SinkStream;
}

namespace Renderer {
struct CommandListHeader;
}

namespace ADSP::AudioRenderer {

class CommandListProcessor {
public:
    void Initialize(Core::System& system, Kernel::KProcess& process, CpuAddr buffer, u64 size,
                    Sink::SinkStream* stream);

    void SetProcessTimeMax(u64 time);

    u32 GetRemainingCommandCount() const;

    Sink::SinkStream* GetOutputSinkStream() const;

    u64 Process(u32 session_id);

    Core::System* system{};
    Core::Memory::Memory* memory{};
    Sink::SinkStream* stream{};
    Renderer::CommandListHeader* header{};
    u8* commands{};
    u64 commands_buffer_size{};
    u64 max_process_time{};
    u32 command_count{};
    u32 sample_count{};
    u32 target_sample_rate{};
    std::span<s32> mix_buffers{};
    u32 buffer_count{};
    u32 processed_command_count{};
    u64 start_time{};
    u64 current_processing_time{};
    u64 end_time{};
    std::string last_dump{};
};

}
}

namespace Core {
class System;
}

namespace Kernel {
class KProcess;
}

namespace AudioCore {
namespace Sink {
class Sink;
}

namespace ADSP::AudioRenderer {

enum Message : u32 {
    Invalid = 0,
    MapUnmap_Map = 1,
    MapUnmap_MapResponse = 2,
    MapUnmap_Unmap = 3,
    MapUnmap_UnmapResponse = 4,
    MapUnmap_InvalidateCache = 5,
    MapUnmap_InvalidateCacheResponse = 6,
    MapUnmap_Shutdown = 7,
    MapUnmap_ShutdownResponse = 8,
    InitializeOK = 22,
    RenderResponse = 32,
    Render = 42,
    Shutdown = 52,
};

class AudioRenderer {
public:
    explicit AudioRenderer(Core::System& system, Sink::Sink& sink);
    ~AudioRenderer();

    void Start();

    void Stop();

    void Signal();
    void Wait();

    void Send(Direction dir, u32 message);
    u32 Receive(Direction dir);

    void SetCommandBuffer(s32 session_id, CpuAddr buffer, u64 size, u64 time_limit,
                          u64 applet_resource_user_id, Kernel::KProcess* process,
                          bool reset) noexcept;
    u32 GetRemainCommandCount(s32 session_id) const noexcept;
    void ClearRemainCommandCount(s32 session_id) noexcept;
    void HoldCommands(s32 session_id, bool hold);
    void DiscardCommands(s32 session_id);
    bool IsWaitingForHold(s32 session_id) const;
    u64 GetRenderingStartTick(s32 session_id) const noexcept;

private:
    void Main(std::stop_token stop_token);

    void CreateSinkStreams();

    void PostDSPClearCommandBuffer() noexcept;

    std::unique_lock<std::mutex> LockCommands(u32 index);

    Core::System& system;
    Sink::Sink& sink;
    Mailbox mailbox;
    std::jthread main_thread{};
    std::atomic<bool> running{};
    std::array<CommandBuffer, MaxRendererSessions> command_buffers{};
    std::array<bool, MaxRendererSessions> held_sessions{};
    std::array<bool, MaxRendererSessions> waiting_sessions{};
    mutable std::mutex command_mutex{};
    std::condition_variable command_cv{};
    std::array<CommandListProcessor, MaxRendererSessions> command_list_processors{};
    std::array<Sink::SinkStream*, MaxRendererSessions> streams{};
    u64 signalled_tick{0};
};

}
}
