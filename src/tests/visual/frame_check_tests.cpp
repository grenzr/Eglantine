// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "tests/visual/frame_check.h"

namespace {

using Visual::Frame;
using Visual::FrameHeight;
using Visual::FrameWidth;

Frame Scene(float moved = 0.0f) {
    Frame frame;
    for (std::size_t y = 0; y < FrameHeight; ++y) {
        for (std::size_t x = 0; x < FrameWidth; ++x) {
            const float across = static_cast<float>(x) + moved;
            const float down = static_cast<float>(y);
            frame.At(x, y) = 0.5f + 0.2f * std::sin(across * 0.05f + down * 0.02f) +
                             0.15f * std::sin(across * 0.013f - down * 0.07f);
        }
    }
    return frame;
}

void Fill(Frame& frame, std::size_t left, std::size_t top, std::size_t right, std::size_t bottom,
          float luma) {
    for (std::size_t y = top; y < bottom; ++y) {
        for (std::size_t x = left; x < right; ++x) {
            frame.At(x, y) = luma;
        }
    }
}

}

TEST_CASE("A clean moving scene raises no detector", "[visual]") {
    const Frame scene = Scene();
    REQUIRE(Visual::Dark(scene) == 0.0f);
    REQUIRE(Visual::Stripes(scene) == 0.0f);
    REQUIRE(Visual::Seam(scene) < 0.1f);
    REQUIRE(Visual::Difference(scene, scene) == 0.0f);
    REQUIRE(Visual::Difference(Scene(4.0f), scene) == 0.0f);
    const auto flicker = Visual::Flicker({Scene(0.0f), Scene(2.0f), Scene(4.0f), Scene(6.0f)});
    REQUIRE(std::ranges::max(flicker) < 0.01f);
}

TEST_CASE("Black stripes across the frame are found", "[visual]") {
    Frame frame = Scene();
    for (std::size_t y = 0; y + 5 <= FrameHeight; y += 8) {
        Fill(frame, 0, y, FrameWidth, y + 5, 0.0f);
    }
    REQUIRE(Visual::Stripes(frame) > 0.2f);
}

TEST_CASE("One black bar is dark but not striped", "[visual]") {
    Frame frame = Scene();
    Fill(frame, 0, 0, FrameWidth, FrameHeight / 4, 0.0f);
    REQUIRE(Visual::Dark(frame) == 0.25f);
    REQUIRE(Visual::Stripes(frame) < 0.01f);
}

TEST_CASE("A strip shown twice leaves a seam", "[visual]") {
    Frame frame = Scene();
    for (std::size_t y = 306; y < FrameHeight; ++y) {
        for (std::size_t x = 0; x < FrameWidth; ++x) {
            frame.At(x, y) = frame.At(x, y - 54);
        }
    }
    REQUIRE(Visual::Seam(frame) > Visual::Seam(Scene()) + 0.2f);
}

TEST_CASE("Missing content differs from the reference where it is missing", "[visual]") {
    Frame frame = Scene();
    Fill(frame, 320, 0, 480, 180, 0.95f);
    const float difference = Visual::Difference(frame, Scene());
    REQUIRE(difference > 0.09f);
    REQUIRE(difference < 0.16f);
}

TEST_CASE("One bad frame between good ones is flicker, a cut is not", "[visual]") {
    Frame bad = Scene();
    Fill(bad, 100, 100, 300, 200, 0.0f);
    const auto flash = Visual::Flicker({Scene(), Scene(), bad, Scene(), Scene()});
    REQUIRE(std::ranges::max(flash) > 0.05f);
    REQUIRE(flash[2] == std::ranges::max(flash));

    const auto cut = Visual::Flicker({Scene(), Scene(), bad, bad, bad});
    REQUIRE(std::ranges::max(cut) == 0.0f);
}

TEST_CASE("A picture that changes for several frames jumps, steady motion does not", "[visual]") {
    Frame changed = Scene();
    Fill(changed, 100, 100, 300, 200, 0.0f);
    std::vector<Frame> frames(20, Scene());
    std::fill(frames.begin() + 8, frames.begin() + 12, changed);
    const auto jump = Visual::Jump(frames);
    REQUIRE(jump[8] > 0.01f);
    REQUIRE(jump[12] > 0.01f);
    REQUIRE(std::ranges::count_if(jump, [](float value) { return value > 0.001f; }) == 2);
    REQUIRE(std::ranges::max(Visual::Flicker(frames)) == 0.0f);

    std::vector<Frame> moving;
    for (int step = 0; step < 12; ++step) {
        moving.push_back(Scene(static_cast<float>(step)));
    }
    REQUIRE(std::ranges::max(Visual::Jump(moving)) < 0.005f);
}

TEST_CASE("Only the chosen region is measured", "[visual]") {
    std::vector<unsigned char> rgb(1280 * 720 * 3, 128);
    std::fill(rgb.begin(), rgb.begin() + 1280 * 360 * 3, static_cast<unsigned char>(0));
    REQUIRE(Visual::Dark(Visual::Shrink(rgb.data(), 1280, 720)) == 0.5f);
    REQUIRE(Visual::Dark(Visual::Shrink(rgb.data(), 1280, 720, {0.0f, 0.5f, 1.0f, 1.0f})) == 0.0f);
}
