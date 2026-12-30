// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <memory>
#include <mutex>
#include <opus.h>
#include <opus_multistream.h>
#include <thread>
#include <type_traits>

#include "audio_core/adsp/mailbox.h"
#include "common/common_funcs.h"
#include "common/common_types.h"

namespace AudioCore::ADSP::OpusDecoder {
using LibOpusDecoder = ::OpusDecoder;
static constexpr u32 DecodeObjectMagic = 0xDEADBEEF;

class OpusDecodeObject {
public:
    static u32 GetWorkBufferSize(u32 channel_count);
    static OpusDecodeObject& Initialize(u64 buffer, u64 buffer2);
    static void ReleaseAll();

    s32 InitializeDecoder(u32 sample_rate, u32 channel_count);
    s32 Shutdown();
    s32 ResetDecoder();
    s32 Decode(u32& out_sample_count, u64 output_data, u64 output_data_size, u64 input_data,
               u64 input_data_size);
    u32 GetFinalRange() const noexcept {
        return final_range;
    }

private:
    LibOpusDecoder* GetDecoder() const;

    u32 magic;
    bool initialized;
    bool state_valid;
    OpusDecodeObject* self;
    u32 final_range;
};
static_assert(std::is_trivially_constructible_v<OpusDecodeObject>);

}

namespace AudioCore::ADSP::OpusDecoder {

struct SharedMemory {
    std::array<u8, 0x100> channel_mapping{};
    std::array<u64, 16> host_send_data{};
    std::array<u64, 16> dsp_return_data{};
};

}

namespace Core {
class System;
}

namespace AudioCore::ADSP::OpusDecoder {

enum Message : u32 {
    Invalid = 0,
    Start = 1,
    Shutdown = 2,
    StartOK = 11,
    ShutdownOK = 12,
    GetWorkBufferSize = 21,
    InitializeDecodeObject = 22,
    ShutdownDecodeObject = 23,
    DecodeInterleaved = 24,
    MapMemory = 25,
    UnmapMemory = 26,
    GetWorkBufferSizeForMultiStream = 27,
    InitializeMultiStreamDecodeObject = 28,
    ShutdownMultiStreamDecodeObject = 29,
    DecodeInterleavedForMultiStream = 30,

    GetWorkBufferSizeOK = 41,
    InitializeDecodeObjectOK = 42,
    ShutdownDecodeObjectOK = 43,
    DecodeInterleavedOK = 44,
    MapMemoryOK = 45,
    UnmapMemoryOK = 46,
    GetWorkBufferSizeForMultiStreamOK = 47,
    InitializeMultiStreamDecodeObjectOK = 48,
    ShutdownMultiStreamDecodeObjectOK = 49,
    DecodeInterleavedForMultiStreamOK = 50,
};

class OpusDecoder {
public:
    explicit OpusDecoder(Core::System& system);
    ~OpusDecoder();

    bool IsRunning() const noexcept {
        return running;
    }

    void Send(Direction dir, u32 message);
    u32 Receive(Direction dir, std::stop_token stop_token = {});

    [[nodiscard]] std::unique_lock<std::mutex> LockRequest() {
        return std::unique_lock{request_mutex};
    }

    SharedMemory& GetSharedMemory() {
        return shared_memory;
    }

private:
    void Init(std::stop_token stop_token);
    void Main(std::stop_token stop_token);

    Core::System& system;
    Mailbox mailbox;
    std::mutex request_mutex;
    SharedMemory shared_memory;
    std::jthread init_thread{};
    std::jthread main_thread{};
    bool running{};
};

}

namespace AudioCore::ADSP::OpusDecoder {
using LibOpusMSDecoder = ::OpusMSDecoder;
static constexpr u32 DecodeMultiStreamObjectMagic = 0xDEADBEEF;

class OpusMultiStreamDecodeObject {
public:
    static u32 GetWorkBufferSize(u32 total_stream_count, u32 stereo_stream_count);
    static OpusMultiStreamDecodeObject& Initialize(u64 buffer, u64 buffer2);
    static void ReleaseAll();

    s32 InitializeDecoder(u32 sample_rate, u32 total_stream_count, u32 channel_count,
                          u32 stereo_stream_count, u8* mappings);
    s32 Shutdown();
    s32 ResetDecoder();
    s32 Decode(u32& out_sample_count, u64 output_data, u64 output_data_size, u64 input_data,
               u64 input_data_size);
    u32 GetFinalRange() const noexcept {
        return final_range;
    }

private:
    LibOpusMSDecoder* GetDecoder() const;

    u32 magic;
    bool initialized;
    bool state_valid;
    OpusMultiStreamDecodeObject* self;
    u32 final_range;
};
static_assert(std::is_trivially_constructible_v<OpusMultiStreamDecodeObject>);

}
