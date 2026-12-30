// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "audio_core/adsp/apps/opus.h"

#include <array>
#include <chrono>
#include <unordered_map>

#include "audio_core/audio_core.h"
#include "audio_core/common.h"
#include "common/assert.h"
#include "common/logging.h"
#include "common/thread.h"
#include "core/core.h"
#include "core/core_timing.h"

namespace AudioCore::ADSP::OpusDecoder {
namespace {
constexpr u32 MonoDecoderSize = 18468;
constexpr u32 StereoDecoderSize = 27236;

struct LibOpusDecoderDeleter {
    void operator()(LibOpusDecoder* decoder) const {
        opus_decoder_destroy(decoder);
    }
};

std::mutex decoders_mutex;
std::unordered_map<const OpusDecodeObject*, std::unique_ptr<LibOpusDecoder, LibOpusDecoderDeleter>>
    decoders;

bool IsValidChannelCount(u32 channel_count) {
    return channel_count == 1 || channel_count == 2;
}
}

u32 OpusDecodeObject::GetWorkBufferSize(u32 channel_count) {
    if (!IsValidChannelCount(channel_count)) {
        return 0;
    }
    return static_cast<u32>(sizeof(OpusDecodeObject)) +
           (channel_count == 1 ? MonoDecoderSize : StereoDecoderSize);
}

OpusDecodeObject& OpusDecodeObject::Initialize(u64 buffer, u64 buffer2) {
    auto* new_decoder = reinterpret_cast<OpusDecodeObject*>(buffer);
    auto* comparison = reinterpret_cast<OpusDecodeObject*>(buffer2);

    if (new_decoder->magic == DecodeObjectMagic) {
        if (!new_decoder->initialized ||
            (new_decoder->initialized && new_decoder->self == comparison)) {
            new_decoder->state_valid = true;
        }
    } else {
        new_decoder->initialized = false;
        new_decoder->state_valid = true;
    }
    return *new_decoder;
}

void OpusDecodeObject::ReleaseAll() {
    std::scoped_lock lock{decoders_mutex};
    decoders.clear();
}

LibOpusDecoder* OpusDecodeObject::GetDecoder() const {
    std::scoped_lock lock{decoders_mutex};
    const auto it = decoders.find(this);
    return it != decoders.end() ? it->second.get() : nullptr;
}

s32 OpusDecodeObject::InitializeDecoder(u32 sample_rate, u32 channel_count) {
    if (!state_valid) {
        return OPUS_INVALID_STATE;
    }

    if (initialized && GetDecoder() != nullptr) {
        return OPUS_OK;
    }

    int ret{};
    LibOpusDecoder* decoder = opus_decoder_create(static_cast<opus_int32>(sample_rate),
                                                  static_cast<int>(channel_count), &ret);
    if (ret == OPUS_OK) {
        {
            std::scoped_lock lock{decoders_mutex};
            decoders.insert_or_assign(
                this, std::unique_ptr<LibOpusDecoder, LibOpusDecoderDeleter>{decoder});
        }
        magic = DecodeObjectMagic;
        initialized = true;
        state_valid = true;
        self = this;
        final_range = 0;
    }
    return ret;
}

s32 OpusDecodeObject::Shutdown() {
    if (!state_valid) {
        return OPUS_INVALID_STATE;
    }

    if (initialized) {
        {
            std::scoped_lock lock{decoders_mutex};
            decoders.erase(this);
        }
        magic = 0x0;
        initialized = false;
        state_valid = false;
        self = nullptr;
        final_range = 0;
    }
    return OPUS_OK;
}

s32 OpusDecodeObject::ResetDecoder() {
    LibOpusDecoder* decoder = GetDecoder();
    if (decoder == nullptr) {
        return OPUS_INVALID_STATE;
    }
    return opus_decoder_ctl(decoder, OPUS_RESET_STATE);
}

s32 OpusDecodeObject::Decode(u32& out_sample_count, u64 output_data, u64 output_data_size,
                             u64 input_data, u64 input_data_size) {
    ASSERT(initialized);
    out_sample_count = 0;

    LibOpusDecoder* decoder = GetDecoder();
    if (!state_valid || decoder == nullptr) {
        return OPUS_INVALID_STATE;
    }

    auto ret_code_or_samples = opus_decode(
        decoder, reinterpret_cast<const u8*>(input_data), static_cast<opus_int32>(input_data_size),
        reinterpret_cast<opus_int16*>(output_data), static_cast<opus_int32>(output_data_size), 0);

    if (ret_code_or_samples < OPUS_OK) {
        return ret_code_or_samples;
    }

    out_sample_count = ret_code_or_samples;
    return opus_decoder_ctl(decoder, OPUS_GET_FINAL_RANGE_REQUEST, &final_range);
}

}

namespace AudioCore::ADSP::OpusDecoder {

namespace {
constexpr size_t OpusStreamCountMax = 255;

bool IsValidMultiStreamChannelCount(u32 channel_count) {
    return channel_count > 0 && channel_count <= OpusStreamCountMax;
}

bool IsValidMultiStreamStreamCounts(s32 total_stream_count, s32 stereo_stream_count) {
    return IsValidMultiStreamChannelCount(total_stream_count) &&
           stereo_stream_count >= 0 && stereo_stream_count <= total_stream_count;
}
}

OpusDecoder::OpusDecoder(Core::System& system_) : system{system_} {
    init_thread = std::jthread([this](std::stop_token stop_token) { Init(stop_token); });
}

OpusDecoder::~OpusDecoder() {
    if (!running) {
        init_thread.request_stop();
        return;
    }

    const auto lock = LockRequest();
    Send(Direction::DSP, Message::Shutdown);
    auto msg = Receive(Direction::Host);
    ASSERT_MSG(msg == Message::ShutdownOK, "Expected Opus shutdown code {}, got {}",
               Message::ShutdownOK, msg);
    main_thread.request_stop();
    main_thread.join();
    running = false;
}

void OpusDecoder::Send(Direction dir, u32 message) {
    mailbox.Send(dir, std::move(message));
}

u32 OpusDecoder::Receive(Direction dir, std::stop_token stop_token) {
    return mailbox.Receive(dir, stop_token);
}

void OpusDecoder::Init(std::stop_token stop_token) {
    Common::SetCurrentThreadName("DSP_OpusDecoder_Init");

    if (Receive(Direction::DSP, stop_token) != Message::Start) {
        LOG_ERROR(Service_Audio,
                  "DSP OpusDecoder failed to receive Start message. Opus initialization failed.");
        return;
    }
    main_thread = std::jthread([this](std::stop_token st) { Main(st); });
    running = true;
    Send(Direction::Host, Message::StartOK);
}

void OpusDecoder::Main(std::stop_token stop_token) {
    Common::SetCurrentThreadName("DSP_OpusDecoder_Main");

    while (!stop_token.stop_requested()) {
        auto msg = Receive(Direction::DSP, stop_token);
        switch (msg) {
        case Shutdown:
            OpusDecodeObject::ReleaseAll();
            OpusMultiStreamDecodeObject::ReleaseAll();
            Send(Direction::Host, Message::ShutdownOK);
            return;

        case GetWorkBufferSize: {
            auto channel_count = static_cast<s32>(shared_memory.host_send_data[0]);

            ASSERT(IsValidChannelCount(channel_count));

            shared_memory.dsp_return_data[0] = OpusDecodeObject::GetWorkBufferSize(channel_count);
            Send(Direction::Host, Message::GetWorkBufferSizeOK);
        } break;

        case InitializeDecodeObject: {
            auto buffer = shared_memory.host_send_data[0];
            auto buffer_size = shared_memory.host_send_data[1];
            auto sample_rate = static_cast<s32>(shared_memory.host_send_data[2]);
            auto channel_count = static_cast<s32>(shared_memory.host_send_data[3]);

            if (sample_rate <= 0 || !IsValidChannelCount(channel_count) || buffer == 0 ||
                buffer % alignof(OpusDecodeObject) != 0 ||
                buffer_size < OpusDecodeObject::GetWorkBufferSize(channel_count)) {
                shared_memory.dsp_return_data[0] = static_cast<u64>(OPUS_BAD_ARG);
                Send(Direction::Host, Message::InitializeDecodeObjectOK);
                break;
            }

            auto& decoder_object = OpusDecodeObject::Initialize(buffer, buffer);
            shared_memory.dsp_return_data[0] =
                decoder_object.InitializeDecoder(sample_rate, channel_count);

            Send(Direction::Host, Message::InitializeDecodeObjectOK);
        } break;

        case ShutdownDecodeObject: {
            auto buffer = shared_memory.host_send_data[0];
            [[maybe_unused]] auto buffer_size = shared_memory.host_send_data[1];

            auto& decoder_object = OpusDecodeObject::Initialize(buffer, buffer);
            shared_memory.dsp_return_data[0] = decoder_object.Shutdown();

            Send(Direction::Host, Message::ShutdownDecodeObjectOK);
        } break;

        case DecodeInterleaved: {
            auto start_time = system.CoreTiming().GetGlobalTimeUs();

            auto buffer = shared_memory.host_send_data[0];
            auto input_data = shared_memory.host_send_data[1];
            auto input_data_size = shared_memory.host_send_data[2];
            auto output_data = shared_memory.host_send_data[3];
            auto output_data_size = shared_memory.host_send_data[4];
            auto final_range = static_cast<u32>(shared_memory.host_send_data[5]);
            auto reset_requested = shared_memory.host_send_data[6];

            u32 decoded_samples{0};

            auto& decoder_object = OpusDecodeObject::Initialize(buffer, buffer);
            s32 error_code{OPUS_OK};
            if (reset_requested) {
                error_code = decoder_object.ResetDecoder();
            }

            if (error_code == OPUS_OK) {
                error_code = decoder_object.Decode(decoded_samples, output_data, output_data_size,
                                                   input_data, input_data_size);
            }

            if (error_code == OPUS_OK) {
                if (final_range && decoder_object.GetFinalRange() != final_range) {
                    error_code = OPUS_INVALID_PACKET;
                }
            }

            auto end_time = system.CoreTiming().GetGlobalTimeUs();
            shared_memory.dsp_return_data[0] = error_code;
            shared_memory.dsp_return_data[1] = decoded_samples;
            shared_memory.dsp_return_data[2] = (end_time - start_time).count();

            Send(Direction::Host, Message::DecodeInterleavedOK);
        } break;

        case MapMemory: {
            [[maybe_unused]] auto buffer = shared_memory.host_send_data[0];
            [[maybe_unused]] auto buffer_size = shared_memory.host_send_data[1];
            Send(Direction::Host, Message::MapMemoryOK);
        } break;

        case UnmapMemory: {
            [[maybe_unused]] auto buffer = shared_memory.host_send_data[0];
            [[maybe_unused]] auto buffer_size = shared_memory.host_send_data[1];
            Send(Direction::Host, Message::UnmapMemoryOK);
        } break;

        case GetWorkBufferSizeForMultiStream: {
            auto total_stream_count = static_cast<s32>(shared_memory.host_send_data[0]);
            auto stereo_stream_count = static_cast<s32>(shared_memory.host_send_data[1]);

            ASSERT(IsValidMultiStreamStreamCounts(total_stream_count, stereo_stream_count));

            shared_memory.dsp_return_data[0] = OpusMultiStreamDecodeObject::GetWorkBufferSize(
                total_stream_count, stereo_stream_count);
            Send(Direction::Host, Message::GetWorkBufferSizeForMultiStreamOK);
        } break;

        case InitializeMultiStreamDecodeObject: {
            auto buffer = shared_memory.host_send_data[0];
            auto buffer_size = shared_memory.host_send_data[1];
            auto sample_rate = static_cast<s32>(shared_memory.host_send_data[2]);
            auto channel_count = static_cast<s32>(shared_memory.host_send_data[3]);
            auto total_stream_count = static_cast<s32>(shared_memory.host_send_data[4]);
            auto stereo_stream_count = static_cast<s32>(shared_memory.host_send_data[5]);
            auto mappings = shared_memory.channel_mapping.data();

            if (sample_rate <= 0 || !IsValidMultiStreamChannelCount(channel_count) ||
                !IsValidMultiStreamStreamCounts(total_stream_count, stereo_stream_count) ||
                buffer == 0 || buffer % alignof(OpusMultiStreamDecodeObject) != 0 ||
                buffer_size < OpusMultiStreamDecodeObject::GetWorkBufferSize(total_stream_count,
                                                                           stereo_stream_count)) {
                shared_memory.dsp_return_data[0] = static_cast<u64>(OPUS_BAD_ARG);
                Send(Direction::Host, Message::InitializeMultiStreamDecodeObjectOK);
                break;
            }

            auto& decoder_object = OpusMultiStreamDecodeObject::Initialize(buffer, buffer);
            shared_memory.dsp_return_data[0] = decoder_object.InitializeDecoder(
                sample_rate, total_stream_count, channel_count, stereo_stream_count, mappings);

            Send(Direction::Host, Message::InitializeMultiStreamDecodeObjectOK);
        } break;

        case ShutdownMultiStreamDecodeObject: {
            auto buffer = shared_memory.host_send_data[0];
            [[maybe_unused]] auto buffer_size = shared_memory.host_send_data[1];

            auto& decoder_object = OpusMultiStreamDecodeObject::Initialize(buffer, buffer);
            shared_memory.dsp_return_data[0] = decoder_object.Shutdown();

            Send(Direction::Host, Message::ShutdownMultiStreamDecodeObjectOK);
        } break;

        case DecodeInterleavedForMultiStream: {
            auto start_time = system.CoreTiming().GetGlobalTimeUs();

            auto buffer = shared_memory.host_send_data[0];
            auto input_data = shared_memory.host_send_data[1];
            auto input_data_size = shared_memory.host_send_data[2];
            auto output_data = shared_memory.host_send_data[3];
            auto output_data_size = shared_memory.host_send_data[4];
            auto final_range = static_cast<u32>(shared_memory.host_send_data[5]);
            auto reset_requested = shared_memory.host_send_data[6];

            u32 decoded_samples{0};

            auto& decoder_object = OpusMultiStreamDecodeObject::Initialize(buffer, buffer);
            s32 error_code{OPUS_OK};
            if (reset_requested) {
                error_code = decoder_object.ResetDecoder();
            }

            if (error_code == OPUS_OK) {
                error_code = decoder_object.Decode(decoded_samples, output_data, output_data_size,
                                                   input_data, input_data_size);
            }

            if (error_code == OPUS_OK) {
                if (final_range && decoder_object.GetFinalRange() != final_range) {
                    error_code = OPUS_INVALID_PACKET;
                }
            }

            auto end_time = system.CoreTiming().GetGlobalTimeUs();
            shared_memory.dsp_return_data[0] = error_code;
            shared_memory.dsp_return_data[1] = decoded_samples;
            shared_memory.dsp_return_data[2] = (end_time - start_time).count();

            Send(Direction::Host, Message::DecodeInterleavedForMultiStreamOK);
        } break;

        default:
            LOG_ERROR(Service_Audio, "Invalid OpusDecoder command {}", msg);
            continue;
        }
    }
}

}

namespace AudioCore::ADSP::OpusDecoder {

namespace {
constexpr u32 MultiStreamCountMax = 255;

constexpr u32 MultiStreamHeaderSize = 272;
constexpr u32 AlignedMonoDecoderSize = 18472;
constexpr u32 AlignedStereoDecoderSize = 27240;

struct LibOpusMSDecoderDeleter {
    void operator()(LibOpusMSDecoder* decoder) const {
        opus_multistream_decoder_destroy(decoder);
    }
};

std::mutex multistream_decoders_mutex;
std::unordered_map<const OpusMultiStreamDecodeObject*,
                   std::unique_ptr<LibOpusMSDecoder, LibOpusMSDecoderDeleter>>
    multistream_decoders;

bool IsValidStreamCounts(u32 total_stream_count, u32 stereo_stream_count) {
    return total_stream_count > 0 && total_stream_count <= MultiStreamCountMax &&
           static_cast<s32>(stereo_stream_count) >= 0 &&
           stereo_stream_count <= total_stream_count;
}
}

u32 OpusMultiStreamDecodeObject::GetWorkBufferSize(u32 total_stream_count,
                                                   u32 stereo_stream_count) {
    if (IsValidStreamCounts(total_stream_count, stereo_stream_count)) {
        return static_cast<u32>(sizeof(OpusMultiStreamDecodeObject)) + MultiStreamHeaderSize +
               stereo_stream_count * AlignedStereoDecoderSize +
               (total_stream_count - stereo_stream_count) * AlignedMonoDecoderSize;
    }
    return 0;
}

OpusMultiStreamDecodeObject& OpusMultiStreamDecodeObject::Initialize(u64 buffer, u64 buffer2) {
    auto* new_decoder = reinterpret_cast<OpusMultiStreamDecodeObject*>(buffer);
    auto* comparison = reinterpret_cast<OpusMultiStreamDecodeObject*>(buffer2);

    if (new_decoder->magic == DecodeMultiStreamObjectMagic) {
        if (!new_decoder->initialized ||
            (new_decoder->initialized && new_decoder->self == comparison)) {
            new_decoder->state_valid = true;
        }
    } else {
        new_decoder->initialized = false;
        new_decoder->state_valid = true;
    }
    return *new_decoder;
}

void OpusMultiStreamDecodeObject::ReleaseAll() {
    std::scoped_lock lock{multistream_decoders_mutex};
    multistream_decoders.clear();
}

LibOpusMSDecoder* OpusMultiStreamDecodeObject::GetDecoder() const {
    std::scoped_lock lock{multistream_decoders_mutex};
    const auto it = multistream_decoders.find(this);
    return it != multistream_decoders.end() ? it->second.get() : nullptr;
}

s32 OpusMultiStreamDecodeObject::InitializeDecoder(u32 sample_rate, u32 total_stream_count,
                                                   u32 channel_count, u32 stereo_stream_count,
                                                   u8* mappings) {
    if (!state_valid) {
        return OPUS_INVALID_STATE;
    }

    if (initialized && GetDecoder() != nullptr) {
        return OPUS_OK;
    }

    int ret{};
    LibOpusMSDecoder* decoder = opus_multistream_decoder_create(
        static_cast<opus_int32>(sample_rate), static_cast<int>(channel_count),
        static_cast<int>(total_stream_count), static_cast<int>(stereo_stream_count), mappings,
        &ret);
    if (ret == OPUS_OK) {
        {
            std::scoped_lock lock{multistream_decoders_mutex};
            multistream_decoders.insert_or_assign(
                this, std::unique_ptr<LibOpusMSDecoder, LibOpusMSDecoderDeleter>{decoder});
        }
        magic = DecodeMultiStreamObjectMagic;
        initialized = true;
        state_valid = true;
        self = this;
        final_range = 0;
    }
    return ret;
}

s32 OpusMultiStreamDecodeObject::Shutdown() {
    if (!state_valid) {
        return OPUS_INVALID_STATE;
    }

    if (initialized) {
        {
            std::scoped_lock lock{multistream_decoders_mutex};
            multistream_decoders.erase(this);
        }
        magic = 0x0;
        initialized = false;
        state_valid = false;
        self = nullptr;
        final_range = 0;
    }
    return OPUS_OK;
}

s32 OpusMultiStreamDecodeObject::ResetDecoder() {
    LibOpusMSDecoder* decoder = GetDecoder();
    if (decoder == nullptr) {
        return OPUS_INVALID_STATE;
    }
    return opus_multistream_decoder_ctl(decoder, OPUS_RESET_STATE);
}

s32 OpusMultiStreamDecodeObject::Decode(u32& out_sample_count, u64 output_data,
                                        u64 output_data_size, u64 input_data, u64 input_data_size) {
    ASSERT(initialized);
    out_sample_count = 0;

    LibOpusMSDecoder* decoder = GetDecoder();
    if (!state_valid || decoder == nullptr) {
        return OPUS_INVALID_STATE;
    }

    auto ret_code_or_samples = opus_multistream_decode(
        decoder, reinterpret_cast<const u8*>(input_data), static_cast<opus_int32>(input_data_size),
        reinterpret_cast<opus_int16*>(output_data), static_cast<opus_int32>(output_data_size), 0);

    if (ret_code_or_samples < OPUS_OK) {
        return ret_code_or_samples;
    }

    out_sample_count = ret_code_or_samples;
    return opus_multistream_decoder_ctl(decoder, OPUS_GET_FINAL_RANGE_REQUEST, &final_range);
}

}
