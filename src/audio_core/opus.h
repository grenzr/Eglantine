// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <mutex>
#include <opus.h>
#include <span>

#include "audio_core/adsp/apps/opus.h"
#include "audio_core/adsp/mailbox.h"
#include "common/common_funcs.h"
#include "common/common_types.h"
#include "core/hle/kernel/k_transfer_memory.h"
#include "core/hle/service/audio_types.h"

namespace AudioCore::OpusDecoder {
constexpr size_t OpusStreamCountMax = 255;
constexpr size_t MaxChannels = 2;

struct OpusParameters {
     u32 sample_rate;
     u32 channel_count;
};
static_assert(sizeof(OpusParameters) == 0x8, "OpusParameters has the wrong size!");

struct OpusParametersEx {
     u32 sample_rate;
     u32 channel_count;
     bool use_large_frame_size;
     INSERT_PADDING_BYTES_NOINIT(7);
};
static_assert(sizeof(OpusParametersEx) == 0x10, "OpusParametersEx has the wrong size!");

struct OpusMultiStreamParameters {
     u32 sample_rate;
     u32 channel_count;
     u32 total_stream_count;
     u32 stereo_stream_count;
     std::array<u8, OpusStreamCountMax + 1> mappings;
};
static_assert(sizeof(OpusMultiStreamParameters) == 0x110,
              "OpusMultiStreamParameters has the wrong size!");

struct OpusMultiStreamParametersEx {
     u32 sample_rate;
     u32 channel_count;
     u32 total_stream_count;
     u32 stereo_stream_count;
     bool use_large_frame_size;
     INSERT_PADDING_BYTES_NOINIT(7);
     std::array<u8, OpusStreamCountMax + 1> mappings;
};
static_assert(sizeof(OpusMultiStreamParametersEx) == 0x118,
              "OpusMultiStreamParametersEx has the wrong size!");

struct OpusPacketHeader {
     u32 size;
     u32 final_range;
};
static_assert(sizeof(OpusPacketHeader) == 0x8, "OpusPacketHeader has the wrong size!");
}

namespace Core {
class System;
}

namespace AudioCore::OpusDecoder {
class HardwareOpus;

class OpusDecoder {
public:
    explicit OpusDecoder(Core::System& system, HardwareOpus& hardware_opus_);
    ~OpusDecoder();

    Result Initialize(const OpusParametersEx& params, Kernel::KTransferMemory* transfer_memory,
                      u64 transfer_memory_size);
    Result Initialize(const OpusMultiStreamParametersEx& params,
                      Kernel::KTransferMemory* transfer_memory, u64 transfer_memory_size);
    Result DecodeInterleaved(u32* out_data_size, u64* out_time_taken, u32* out_sample_count,
                             std::span<const u8> input_data, std::span<u8> output_data, bool reset);
    Result SetContext([[maybe_unused]] std::span<const u8> context);
    Result DecodeInterleavedForMultiStream(u32* out_data_size, u64* out_time_taken,
                                           u32* out_sample_count, std::span<const u8> input_data,
                                           std::span<u8> output_data, bool reset);

private:
    Core::System& system;
    HardwareOpus& hardware_opus;
    std::vector<u8> shared_buffer{};
    std::span<u8> in_data{};
    std::span<u8> out_data{};
    u64 buffer_size{};
    s32 sample_rate{};
    s32 channel_count{};
    bool use_large_frame_size{false};
    s32 total_stream_count{};
    s32 stereo_stream_count{};
    bool shared_memory_mapped{false};
    bool decode_object_initialized{false};
};

}

namespace AudioCore::OpusDecoder {
class OpusDecoder;
class HardwareOpus {
public:
    HardwareOpus(Core::System& system);
    explicit HardwareOpus(ADSP::OpusDecoder::OpusDecoder& decoder);
    Result RegisterDecoder(OpusDecoder* decoder);
    void UnregisterDecoder(OpusDecoder* decoder);

    u32 GetWorkBufferSize(u32 channel);
    u32 GetWorkBufferSizeForMultiStream(u32 total_stream_count, u32 stereo_stream_count);

    Result InitializeDecodeObject(u32 sample_rate, u32 channel_count, void* buffer,
                                  u64 buffer_size);
    Result InitializeMultiStreamDecodeObject(u32 sample_rate, u32 channel_count,
                                             u32 totaL_stream_count, u32 stereo_stream_count,
                                             const void* mappings, void* buffer, u64 buffer_size);
    Result ShutdownDecodeObject(void* buffer, u64 buffer_size);
    Result ShutdownMultiStreamDecodeObject(void* buffer, u64 buffer_size);
    Result DecodeInterleaved(u32& out_sample_count, void* output_data, u64 output_data_size,
                             u32 channel_count, void* input_data, u64 input_data_size, void* buffer,
                             u64& out_time_taken, bool reset);
    Result DecodeInterleavedForMultiStream(u32& out_sample_count, void* output_data,
                                           u64 output_data_size, u32 channel_count,
                                           void* input_data, u64 input_data_size, void* buffer,
                                           u64& out_time_taken, bool reset);
    Result MapMemory(void* buffer, u64 buffer_size);
    Result UnmapMemory(void* buffer, u64 buffer_size);

private:
    std::mutex registration_mutex;
    std::array<OpusDecoder*, 24> decoders{};
    ADSP::OpusDecoder::OpusDecoder& opus_decoder;
    ADSP::OpusDecoder::SharedMemory& shared_memory;
};
}

namespace Core {
class System;
}

namespace AudioCore::OpusDecoder {

class OpusDecoderManager {
public:
    OpusDecoderManager(Core::System& system);

    HardwareOpus& GetHardwareOpus() {
        return hardware_opus;
    }

    Result GetWorkBufferSize(const OpusParameters& params, u32& out_size);
    Result GetWorkBufferSizeEx(const OpusParametersEx& params, u32& out_size);
    Result GetWorkBufferSizeExEx(const OpusParametersEx& params, u32& out_size);
    Result GetWorkBufferSizeForMultiStream(const OpusMultiStreamParameters& params, u32& out_size);
    Result GetWorkBufferSizeForMultiStreamEx(const OpusMultiStreamParametersEx& params,
                                             u32& out_size);
    Result GetWorkBufferSizeForMultiStreamExEx(const OpusMultiStreamParametersEx& params,
                                               u32& out_size);

private:
    Core::System& system;
    HardwareOpus hardware_opus;
    std::array<u32, MaxChannels> required_workbuffer_sizes{};
};

}
