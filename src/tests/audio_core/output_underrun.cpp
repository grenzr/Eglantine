// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <span>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "audio_core/renderer/voice/voice_info.h"
#include "audio_core/renderer/voice/voice_state.h"
#include "audio_core/sink/sink_stream.h"
#include "core/core.h"

#ifdef _WIN32
#include "common/windows/timer_resolution.h"
#endif

namespace {

using AudioCore::TargetSampleCount;
using AudioCore::Sink::SinkBuffer;
using AudioCore::Sink::SinkStream;
using AudioCore::Sink::StreamType;

class TestOutputStream final : public SinkStream {
public:
    explicit TestOutputStream(Core::System& system, u32 channels = 2)
        : SinkStream{system, StreamType::Out} {
        device_channels = system_channels = channels;
        Start();
    }

    void Start(bool = false) override {
        paused = false;
    }

    void Stop() override {
        SignalPause();
    }
};

bool Silent(std::span<const s16> samples) {
    return std::ranges::all_of(samples, [](s16 sample) { return sample == 0; });
}

}

TEST_CASE("Audio output conceals short gaps and fades out during a longer stall", "[audio_core]") {
    Core::System system;
    auto stream = std::make_unique<TestOutputStream>(system);
    stream->ProcessAudioOutAndRender({}, 0);

    std::array<s16, 8> pcm{100, -200, 1000, -1100, 2000, -2200, 3000, -3300};
    SinkBuffer buffer{.frames = 4};
    stream->AppendBuffer(buffer, pcm);
    std::array<s16, 12> output{};
    stream->ProcessAudioOutAndRender(output, output.size() / 2);
    REQUIRE(std::ranges::equal(std::span{output}.first(pcm.size()), pcm));
    CHECK(output[8] > output[10]);
    CHECK(output[10] > 0);
    CHECK(output[9] < output[11]);
    CHECK(output[11] < 0);

    std::vector<s16> stall((TargetSampleCount * 6 - 1) * 2, 1);
    stream->ProcessAudioOutAndRender(stall, stall.size() / 2);
    CHECK(Silent(std::span{stall}.last(4)));
    CHECK(stream->GetExpectedPlayedSampleCount() == TargetSampleCount * 5 + buffer.frames);

    std::vector<s16> next(TargetSampleCount * 2, 1200);
    buffer.frames = TargetSampleCount;
    stream->AppendBuffer(buffer, next);
    std::vector<s16> recovery(next.size());
    constexpr std::size_t FirstRecoveryFrames = TargetSampleCount / 4;
    auto first_recovery = std::span{recovery}.first(FirstRecoveryFrames * 2);
    auto rest_recovery = std::span{recovery}.subspan(first_recovery.size());
    stream->ProcessAudioOutAndRender(first_recovery, first_recovery.size() / 2);
    stream->ProcessAudioOutAndRender(rest_recovery, rest_recovery.size() / 2);
    CHECK(recovery.front() > 0);
    CHECK(recovery.front() < next.front());
    CHECK(rest_recovery.front() - first_recovery.back() == 10);
    CHECK(recovery.back() == next.back());
}

TEST_CASE("Audio output does not replay its old tail after a pause, clear, or mute", "[audio_core]") {
    Core::System system;
    auto stream = std::make_unique<TestOutputStream>(system);
    std::array<s16, 2> pcm{1000, -2000};
    SinkBuffer buffer{.frames = 1};
    stream->AppendBuffer(buffer, pcm);
    std::array<s16, 2> output{};
    stream->ProcessAudioOutAndRender(output, 1);
    REQUIRE(output == pcm);
    SECTION("pause and restart without an intervening callback") {
        stream->Stop();
        stream->Start();
    }
    SECTION("clear queued audio") {
        stream->ClearQueue();
    }
    SECTION("mute and unmute") {
        stream->SetSystemVolume(0.0f);
        stream->ProcessAudioOutAndRender(output, 1);
        CHECK(Silent(output));
        stream->SetSystemVolume(1.0f);
    }
    output.fill(1);
    stream->ProcessAudioOutAndRender(output, 1);
    CHECK(Silent(output));
    stream->AppendBuffer(buffer, pcm);
    stream->ProcessAudioOutAndRender(output, 1);
    CHECK(output == pcm);
}

TEST_CASE("An oversized output buffer preserves the next buffer's channels and timing", "[audio_core]") {
    constexpr std::size_t Channels = 6;
    constexpr std::size_t FirstFrames = 0x10000 / Channels + 3;
    Core::System system;
    auto stream = std::make_unique<TestOutputStream>(system, Channels);
    std::vector<s16> pcm(FirstFrames * Channels, 3000);
    SinkBuffer first{.frames = FirstFrames};
    stream->AppendBuffer(first, pcm);
    constexpr std::size_t FirstCallback = TargetSampleCount;
    stream->ProcessAudioOutAndRender(std::span{pcm}.first(FirstCallback * Channels), FirstCallback);

    constexpr std::array<s16, Channels> Expected{1300, -2400, 3500, -4600, 5700, -6800};
    std::vector<s16> next(TargetSampleCount * Channels);
    for (std::size_t frame = 0; frame < TargetSampleCount; ++frame) {
        std::ranges::copy(Expected, next.data() + frame * Channels);
    }
    SinkBuffer second{.frames = TargetSampleCount};
    stream->AppendBuffer(second, next);
    std::vector<s16> output((FirstFrames - FirstCallback + TargetSampleCount) * Channels);
    stream->ProcessAudioOutAndRender(output, output.size() / Channels);
    CHECK(std::ranges::equal(std::span{output}.last(Channels), Expected));
    stream->ProcessAudioOutAndRender(next, TargetSampleCount);
    CHECK(stream->GetExpectedPlayedSampleCount() == TargetSampleCount * 6 + FirstFrames);
}

TEST_CASE("Audio output delay stays short after the device stalls", "[audio_core]") {
    using namespace std::chrono_literals;
    constexpr u32 RingSize = 4;
    constexpr u32 MostQueued = RingSize + 1;
    Core::System system;
    auto stream = std::make_unique<TestOutputStream>(system);
    stream->SetRingSize(RingSize);
    std::jthread renderer([&stream](std::stop_token stop) {
        std::array<s16, TargetSampleCount * 2> samples{};
        while (!stop.stop_requested()) {
            stream->WaitFreeSpace(stop);
            SinkBuffer buffer{.frames = TargetSampleCount};
            stream->AppendBuffer(buffer, samples);
        }
    });

    std::this_thread::sleep_for(300ms);
    CHECK(stream->GetQueueSize() >= RingSize);
    CHECK(stream->GetQueueSize() <= MostQueued);

    std::array<s16, TargetSampleCount * 2> output{};
    const auto start = std::chrono::steady_clock::now();
    u32 most = 0;
    u32 least = MostQueued;
    for (u32 played = 0; played < 100; ++played) {
        std::this_thread::sleep_until(start + played * 5ms);
        stream->ProcessAudioOutAndRender(output, TargetSampleCount);
        most = (std::max)(most, stream->GetQueueSize());
        least = (std::min)(least, stream->GetQueueSize());
    }
    CHECK(most <= MostQueued);
    CHECK(least <= RingSize);
}

TEST_CASE("Audio lists keep their distance when the device takes many samples at once",
          "[audio_core]") {
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;
#ifdef _WIN32
    Common::Windows::SetCurrentTimerResolutionToMaximum();
#endif
    constexpr u32 DeviceFrames = 1024;
    constexpr u32 Callbacks = 40;
    Core::System system;
    auto stream = std::make_unique<TestOutputStream>(system);
    stream->SetRingSize(4);
    std::vector<Clock::time_point> lists;
    std::array<s16, DeviceFrames * 2> output{};
    u32 least = 1000;
    {
        std::jthread renderer([&](std::stop_token stop) {
            std::array<s16, TargetSampleCount * 2> samples{};
            while (!stop.stop_requested()) {
                stream->WaitFreeSpace(stop);
                lists.push_back(Clock::now());
                SinkBuffer buffer{.frames = TargetSampleCount};
                stream->AppendBuffer(buffer, samples);
            }
        });
        const auto start = Clock::now();
        for (u32 callback = 0; callback < Callbacks; ++callback) {
            std::this_thread::sleep_until(start + callback * 21333us);
            if (callback > 4) {
                least = (std::min)(least, stream->GetQueueSize());
            }
            stream->ProcessAudioOutAndRender(output, DeviceFrames);
        }
    }
    CHECK(least >= 5);

    u32 close = 0;
    for (std::size_t i = 30; i < lists.size(); ++i) {
        close += lists[i] - lists[i - 1] < 4ms;
    }
    REQUIRE(lists.size() > 100);
    CHECK(close * 8 < lists.size());
}

TEST_CASE("Sound onset reports only the first sound after a real silence", "[audio_core]") {
    AudioCore::Sink::SoundOnset onset;
    std::array<s16, TargetSampleCount * 2> silence{};
    std::array<s16, TargetSampleCount * 2> sound{};
    sound[7] = -2000;
    CHECK_FALSE(onset.Add(sound, TargetSampleCount));
    for (u32 i = 0; i < 99; ++i) {
        CHECK_FALSE(onset.Add(silence, TargetSampleCount));
    }
    CHECK_FALSE(onset.Add(sound, TargetSampleCount));
    for (u32 i = 0; i < 200; ++i) {
        CHECK_FALSE(onset.Add(silence, TargetSampleCount));
    }
    CHECK(onset.Add(sound, TargetSampleCount) == 1000);
    CHECK_FALSE(onset.Add(sound, TargetSampleCount));
}

TEST_CASE("Sound gaps are added up and reported at most once a second", "[audio_core]") {
    using namespace std::chrono_literals;
    AudioCore::Sink::SoundGaps gaps;
    const AudioCore::Sink::SoundGaps::Clock::time_point start{};
    CHECK_FALSE(gaps.Take(start));
    gaps.AddDevice(240);
    gaps.AddVoice();
    const auto first = gaps.Take(start);
    REQUIRE(first);
    CHECK(first->device_gaps == 1);
    CHECK(first->device_frames == 240);
    CHECK(first->voice_gaps == 1);
    gaps.AddDevice(100);
    gaps.AddDevice(60);
    CHECK_FALSE(gaps.Take(start + 999ms));
    const auto second = gaps.Take(start + 1s);
    REQUIRE(second);
    CHECK(second->device_gaps == 2);
    CHECK(second->device_frames == 160);
    CHECK(second->voice_gaps == 0);
    CHECK_FALSE(gaps.Take(start + 5s));
}

TEST_CASE("A late sound update is reported once, with its length", "[audio_core]") {
    using namespace std::chrono_literals;
    AudioCore::Sink::UpdateGap gap;
    const AudioCore::Sink::UpdateGap::Clock::time_point start{};
    CHECK_FALSE(gap.Rendered(start));
    CHECK_FALSE(gap.Updated(start));
    CHECK_FALSE(gap.Rendered(start + 99ms));
    CHECK(gap.Rendered(start + 100ms));
    CHECK_FALSE(gap.Rendered(start + 105ms));
    CHECK(gap.Updated(start + 700ms) == 700ms);
    CHECK_FALSE(gap.Updated(start + 705ms));
    CHECK(gap.Rendered(start + 900ms));
    gap.Reset();
    CHECK_FALSE(gap.Rendered(start + 2s));
    CHECK_FALSE(gap.Updated(start + 2s));
}

TEST_CASE("Voice starts are listed by their age, with joint starts as one", "[audio_core]") {
    using namespace std::chrono_literals;
    using AudioCore::Sink::VoiceStarts;
    VoiceStarts starts;
    const VoiceStarts::Clock::time_point begin{1h};
    CHECK(starts.Describe(begin) == "none");
    starts.Add(begin);
    starts.Add(begin + 20s);
    starts.Add(begin + 20s + 1ms);
    starts.Add(begin + 21s);
    CHECK(starts.Describe(begin + 22s) == "2 at -2000 ms, 1 at -1000 ms");
    for (u32 i = 0; i < 20; ++i) {
        starts.Add(begin + 30s + i * 10ms);
    }
    CHECK(starts.Describe(begin + 31s).starts_with("1 at -880 ms, "));
    CHECK(starts.Describe(begin + 60s) == "none");
}

TEST_CASE("Voices held silent are reported on a change, at most once a second", "[audio_core]") {
    using namespace std::chrono_literals;
    using AudioCore::Sink::HeldVoiceReport;
    using AudioCore::Sink::HeldVoices;
    HeldVoiceReport report;
    const HeldVoiceReport::Clock::time_point begin{1h};
    CHECK_FALSE(report.Add({}, begin));
    const auto first = report.Add({2, 1}, begin + 5ms);
    REQUIRE(first);
    CHECK(first->voices == HeldVoices{2, 1});
    CHECK(first->age == 0ms);
    CHECK_FALSE(report.Add({2, 1}, begin + 10ms));
    CHECK_FALSE(report.Add({5, 1}, begin + 105ms));
    CHECK_FALSE(report.Add({}, begin + 110ms));
    const auto second = report.Add({}, begin + 1005ms);
    REQUIRE(second);
    CHECK(second->voices == HeldVoices{5, 1});
    CHECK(second->age == 900ms);
    const auto last = report.Add({}, begin + 2005ms);
    REQUIRE(last);
    CHECK(last->voices == HeldVoices{});
    CHECK_FALSE(report.Add({}, begin + 4s));
}

TEST_CASE("A started voice that ran empty plays a new buffer in the next list", "[audio_core]") {
    using namespace AudioCore::Renderer;
    const auto voice = std::make_unique<VoiceInfo>();
    const auto left = std::make_unique<VoiceState>();
    const auto right = std::make_unique<VoiceState>();
    std::array<VoiceState*, 2> states{left.get(), right.get()};
    voice->channel_count = 2;
    voice->current_play_state = VoiceInfo::ServerPlayState::Started;
    voice->last_play_state = VoiceInfo::ServerPlayState::Started;
    for (auto& wave_buffer : voice->wavebuffers) {
        wave_buffer.sent_to_DSP = true;
    }
    voice->wavebuffers[0].sent_to_DSP = false;
    CHECK(voice->UpdateParametersForCommandGeneration(states));
    for (auto* const state : states) {
        state->wave_buffer_valid[0] = false;
        state->wave_buffer_index = 1;
    }
    CHECK_FALSE(voice->UpdateParametersForCommandGeneration(states));
    CHECK_FALSE(voice->start_noted);
    voice->wavebuffers[1].sent_to_DSP = false;
    CHECK(voice->UpdateParametersForCommandGeneration(states));
    CHECK(voice->start_noted);
    CHECK(left->wave_buffer_valid[1]);
    CHECK(right->wave_buffer_valid[1]);
}
