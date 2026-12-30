// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>

#include <catch2/catch_test_macros.hpp>

#include "audio_core/renderer/command/resample.h"
#include "audio_core/renderer/dsp/xspe_dsp.h"

namespace {

using AudioCore::SrcQuality;
using Ratio = Common::FixedPoint<49, 15>;

TEST_CASE("Audio resampler keeps samples at the low quality and a ratio of one", "[audio_core]") {
    const std::array<s16, 12> input{1, -2, 3, -4, 5, -6, 7, -8, 9, -10, 11, -12};
    std::array<s32, 4> output{};
    Ratio fraction{};

    AudioCore::Renderer::Resample(output, input, Ratio{1}, fraction, 4, SrcQuality::Low);

    REQUIRE(output == std::array<s32, 4>{1, -2, 3, -4});
    REQUIRE(fraction.to_raw() == 0);
}

TEST_CASE("Audio resampler takes the pass-through table up to a ratio of one", "[audio_core]") {
    std::array<s16, 12> input{};
    input[1] = 32767;
    std::array<s32, 1> output{};
    Ratio fraction{};

    AudioCore::Renderer::Resample(output, input, Ratio{1}, fraction, 1, SrcQuality::Medium);

    REQUIRE(output[0] == 32638);
}

TEST_CASE("Audio ADPCM decoder follows its header and history", "[audio_core]") {
    std::ranges::fill(xspe_audio_wave, u8{0});
    std::ranges::fill(xspe_audio_coefficients, s16{0});
    xspe_audio_wave[0] = 0x02;
    xspe_audio_wave[1] = 0x1F;
    xspe_audio_wave_size[0] = 8;
    xspe_audio_adpcm_header[0] = 0;
    xspe_audio_adpcm_yn0[0] = 0;
    xspe_audio_adpcm_yn1[0] = 0;

    REQUIRE(xspe_audio_adpcm(0, 14, 0, 2) == 2);
    REQUIRE(xspe_audio_samples[0] == 4);
    REQUIRE(xspe_audio_samples[1] == -4);
    REQUIRE(xspe_audio_adpcm_header[0] == 0x02);
    REQUIRE(xspe_audio_adpcm_yn0[0] == -4);
    REQUIRE(xspe_audio_adpcm_yn1[0] == 4);
}

}
