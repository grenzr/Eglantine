// SPDX-FileCopyrightText: Copyright 2026 Orchid Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <atomic>
#include <chrono>
#include <optional>
#include <thread>
#include <vector>

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <catch2/catch_test_macros.hpp>
#include <cubeb/cubeb.h>

#include "audio_core/common/common.h"
#include "audio_core/sink/cubeb_sink.h"
#include "audio_core/sink/sink.h"
#include "audio_core/sink/sink_details.h"
#include "audio_core/sink/sink_stream.h"
#include "core/core.h"

namespace {
using namespace std::chrono_literals;

struct Device {
    std::atomic<unsigned> opens{};
    std::atomic<unsigned> successful_opens{};
    std::atomic<unsigned> starts{};
    std::atomic<unsigned> destroys{};
    std::atomic<bool> available{true};
    std::atomic<unsigned> context_inits{};
    std::atomic<int> context_init_result{CUBEB_OK};
    std::atomic<uint32_t> minimum_latency{960};
    cubeb_state_callback callback{};
    cubeb_data_callback data_callback{};
    void* user{};
};

Device* device{};
cubeb* const fake_context = reinterpret_cast<cubeb*>(1);
cubeb_stream* const fake_stream = reinterpret_cast<cubeb_stream*>(1);

struct Fixture {
    Fixture() {
        device = &mock;
    }
    ~Fixture() {
        device = nullptr;
    }
    Device mock;
};

class DummySdlAudio {
public:
    DummySdlAudio() : was_initialized{SDL_WasInit(SDL_INIT_AUDIO) != 0} {
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    }
    ~DummySdlAudio() {
        if (!was_initialized && SDL_WasInit(SDL_INIT_AUDIO)) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
        SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
    }

private:
    bool was_initialized;
};

template <typename Predicate>
bool WaitFor(Predicate condition, std::chrono::seconds limit = 4s) {
    const auto deadline = std::chrono::steady_clock::now() + limit;
    while (!condition() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(10ms);
    }
    return condition();
}
}

extern "C" {
int __real_cubeb_init(cubeb**, const char*, const char*);
void __real_cubeb_destroy(cubeb*);
int __real_cubeb_get_max_channel_count(cubeb*, uint32_t*);
int __real_cubeb_get_min_latency(cubeb*, cubeb_stream_params*, uint32_t*);
int __real_cubeb_stream_init(cubeb*, cubeb_stream**, const char*, cubeb_devid,
                            cubeb_stream_params*, cubeb_devid, cubeb_stream_params*, uint32_t,
                            cubeb_data_callback, cubeb_state_callback, void*);
void __real_cubeb_stream_destroy(cubeb_stream*);
int __real_cubeb_stream_start(cubeb_stream*);
int __real_cubeb_stream_stop(cubeb_stream*);

int __wrap_cubeb_init(cubeb** context, const char* name, const char* backend) {
    if (!device) {
        return __real_cubeb_init(context, name, backend);
    }
    ++device->context_inits;
    if (device->context_init_result != CUBEB_OK) {
        return device->context_init_result;
    }
    *context = fake_context;
    return CUBEB_OK;
}

void __wrap_cubeb_destroy(cubeb* context) {
    if (context != fake_context) {
        __real_cubeb_destroy(context);
    }
}

int __wrap_cubeb_get_max_channel_count(cubeb* context, uint32_t* channels) {
    if (context != fake_context) {
        return __real_cubeb_get_max_channel_count(context, channels);
    }
    *channels = 2;
    return CUBEB_OK;
}

int __wrap_cubeb_get_min_latency(cubeb* context, cubeb_stream_params* params, uint32_t* latency) {
    if (context != fake_context) {
        return __real_cubeb_get_min_latency(context, params, latency);
    }
    *latency = device->minimum_latency;
    return CUBEB_OK;
}

int __wrap_cubeb_stream_init(cubeb* context, cubeb_stream** stream, const char* name,
                            cubeb_devid input, cubeb_stream_params* in_params, cubeb_devid output,
                            cubeb_stream_params* out_params, uint32_t latency,
                            cubeb_data_callback data, cubeb_state_callback state, void* user) {
    if (context != fake_context) {
        return __real_cubeb_stream_init(context, stream, name, input, in_params, output, out_params,
                                        latency, data, state, user);
    }
    const bool available = device->available;
    ++device->opens;
    if (!available) {
        return CUBEB_ERROR_DEVICE_UNAVAILABLE;
    }
    device->callback = state;
    device->data_callback = data;
    device->user = user;
    *stream = fake_stream;
    ++device->successful_opens;
    return CUBEB_OK;
}

void __wrap_cubeb_stream_destroy(cubeb_stream* stream) {
    if (stream == fake_stream) {
        ++device->destroys;
    } else {
        __real_cubeb_stream_destroy(stream);
    }
}

int __wrap_cubeb_stream_start(cubeb_stream* stream) {
    if (stream != fake_stream) {
        return __real_cubeb_stream_start(stream);
    }
    ++device->starts;
    return CUBEB_OK;
}

int __wrap_cubeb_stream_stop(cubeb_stream* stream) {
    return stream == fake_stream ? CUBEB_OK : __real_cubeb_stream_stop(stream);
}
}

TEST_CASE("Cubeb retries a lost sink and honors pause and resume during reopen",
          "[audio_core][cubeb_recovery]") {
    Fixture fixture;
    Core::System system;
    AudioCore::Sink::CubebSink sink("auto");
    auto* stream = sink.AcquireSinkStream(system, 2, "recovery-fixture",
                                          AudioCore::Sink::StreamType::Out);
    REQUIRE(stream);
    REQUIRE(fixture.mock.opens == 1);
    stream->Start();
    REQUIRE(fixture.mock.starts == 1);
    fixture.mock.available = false;
    fixture.mock.callback(fake_stream, fixture.mock.user, CUBEB_STATE_ERROR);
    REQUIRE(WaitFor([&] { return fixture.mock.opens >= 2; }));
    CHECK(fixture.mock.destroys == 1);
    stream->Stop();
    CHECK(stream->IsPaused());
    unsigned expected_starts = 1;
    SECTION("a paused stream stays paused") {}
    SECTION("a resume is retained even when the backend is absent") {
        stream->Start();
        CHECK_FALSE(stream->IsPaused());
        expected_starts = 2;
    }
    fixture.mock.available = true;
    REQUIRE(WaitFor([&] { return fixture.mock.successful_opens >= 2; }));
    if (expected_starts == 2) {
        REQUIRE(WaitFor([&] { return fixture.mock.starts >= expected_starts; }));
    }
    stream->Finalize();
    stream->Finalize();
    CHECK(fixture.mock.starts == expected_starts);
    CHECK(fixture.mock.destroys == 2);
    sink.CloseStream(stream);
    CHECK(fixture.mock.destroys == 2);
}

TEST_CASE("Cubeb reopens a started stream whose callbacks stop for more than five seconds",
          "[audio_core][cubeb_recovery]") {
    Fixture fixture;
    Core::System system;
    AudioCore::Sink::CubebSink sink("auto");
    auto* stream = sink.AcquireSinkStream(system, 2, "stall-fixture",
                                          AudioCore::Sink::StreamType::Out);
    REQUIRE(stream);
    stream->Start();
    const auto started = std::chrono::steady_clock::now();
    REQUIRE(WaitFor([&] { return fixture.mock.opens >= 2; }, 9s));
    const auto stalled_for = std::chrono::steady_clock::now() - started;
    CHECK(stalled_for >= 6s);
    CHECK(fixture.mock.destroys == 1);
    stream->Finalize();
}


TEST_CASE("Cubeb preroll preserves paused output and ignores paused capture",
          "[audio_core][cubeb_recovery]") {
    Fixture fixture;
    Core::System system;
    AudioCore::Sink::CubebSink sink("auto");
    std::array<s16, 2> pcm{12000, -12000};

    SECTION("output") {
        auto* stream = sink.AcquireSinkStream(system, 2, "preroll", AudioCore::Sink::StreamType::Out);
        REQUIRE(stream);
        REQUIRE(fixture.mock.data_callback);
        AudioCore::Sink::SinkBuffer buffer{.frames = 1};
        stream->AppendBuffer(buffer, pcm);
        std::array<s16, 2> output{1, 1};
        CHECK(fixture.mock.data_callback(fake_stream, fixture.mock.user, nullptr, output.data(), 1) == 1);
        CHECK(output == std::array<s16, 2>{0, 0});
        stream->Start();
        CHECK(fixture.mock.data_callback(fake_stream, fixture.mock.user, nullptr, output.data(), 1) == 1);
        CHECK(output == pcm);
    }
    SECTION("capture") {
        auto* stream = sink.AcquireSinkStream(system, 2, "preroll", AudioCore::Sink::StreamType::In);
        REQUIRE(stream);
        REQUIRE(fixture.mock.data_callback);
        CHECK(fixture.mock.data_callback(fake_stream, fixture.mock.user, pcm.data(), nullptr, 1) == 1);
        CHECK(stream->PopSamples(2) == std::vector<s16>{0, 0});
    }
}

TEST_CASE("Cubeb latency probe reports a failed initialization as no latency",
          "[audio_core][cubeb_latency]") {
    Fixture fixture;
    SECTION("a working context reports the device latency") {
        CHECK(AudioCore::Sink::GetCubebLatency() == std::optional<u32>{960});
    }
    SECTION("a latency below two sample blocks is raised to two sample blocks") {
        fixture.mock.minimum_latency = 1;
        CHECK(AudioCore::Sink::GetCubebLatency() ==
              std::optional<u32>{AudioCore::TargetSampleCount * 2});
    }
    SECTION("a failed context reports nothing") {
        fixture.mock.context_init_result = CUBEB_ERROR;
        CHECK_FALSE(AudioCore::Sink::GetCubebLatency().has_value());
    }
}

TEST_CASE("Automatic audio engine only opens Cubeb when its latency probe succeeds",
          "[audio_core][cubeb_latency]") {
    Fixture fixture;
    DummySdlAudio sdl_audio;
    constexpr unsigned probe_only = 1;
    constexpr unsigned probe_and_sink = 2;
    const auto count_inits = [&] {
        const auto sink =
            AudioCore::Sink::CreateSinkFromID(Settings::AudioEngine::Auto, "auto");
        REQUIRE(sink);
        return fixture.mock.context_inits.load();
    };
    SECTION("low latency selects Cubeb") {
        fixture.mock.minimum_latency = AudioCore::TargetSampleCount * 3;
        CHECK(count_inits() == probe_and_sink);
    }
    SECTION("high latency selects another engine") {
        fixture.mock.minimum_latency = AudioCore::TargetSampleCount * 3 + 1;
        CHECK(count_inits() == probe_only);
    }
    SECTION("a failed probe selects another engine") {
        fixture.mock.context_init_result = CUBEB_ERROR;
        CHECK(count_inits() == probe_only);
    }
}
