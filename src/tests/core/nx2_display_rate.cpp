// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "core/hle/service/nx2_display_rate.h"
#include "core/savestate/service_state_blobs.h"

using namespace Service::Nx2DisplayRate;

TEST_CASE("NX2 display rate: the game's capability command switches 120 Hz on and off",
          "[core][nx2]") {
    State state;
    REQUIRE(state.Hz() == 60);
    REQUIRE(RateBit(state.Hz()) == 1);
    state.rates = ApplyCapability(state.rates, 2, 2);
    REQUIRE(state.Hz() == 120);
    REQUIRE(RateBit(state.Hz()) == 2);
    constexpr u64 variable = u64{1} << 63;
    state.rates = ApplyCapability(state.rates, variable, variable);
    REQUIRE(state.Hz() == 120);
    state.rates = ApplyCapability(state.rates, 0, variable);
    state.rates = ApplyCapability(state.rates, 0, 2);
    REQUIRE(state.rates == Rate60);
    REQUIRE(state.Hz() == 60);
}

TEST_CASE("NX2 display rate: an extended swap interval becomes the SDK's present word",
          "[core][nx2]") {
    REQUIRE(SwapWord(1, 60) == ((1U << 16) | 60));
    REQUIRE(SwapWord(1, 120) == ((1U << 16) | 120));
    REQUIRE(SwapWord(2, 120) == ((1U << 16) | 60));
    REQUIRE(SwapWord(3, 60) == ((1U << 16) | 20));
    REQUIRE(SwapWord(60, 60) == ((1U << 16) | 1));
    REQUIRE(SwapWord(-1, 60) == 1);
    REQUIRE(SwapWord(1, 0) == 0);
}

TEST_CASE("NX2 display rate: a present never outruns the display", "[core][nx2]") {
    REQUIRE(SwapOfWord((1U << 16) | 60, 60) == Swap{1, 60});
    REQUIRE(SwapOfWord((2U << 16) | 60, 120) == Swap{2, 60});
    REQUIRE(SwapOfWord((1U << 16) | 120, 120) == Swap{1, 120});
    REQUIRE(SwapOfWord((1U << 16) | 120, 60) == Swap{1, 60});
    REQUIRE(SwapOfWord((1U << 16) | 20, 60) == Swap{1, 20});
    REQUIRE(SwapOfWord(1U << 16, 60) == Swap{1, 60});
    REQUIRE(SwapOfWord((1U << 16) | 5000, 120) == Swap{1, 60});
}

TEST_CASE("NX2 display rate: a window keeps its own interval until the layer sets one",
          "[core][nx2]") {
    State state;
    REQUIRE(state.WindowSwap(1) == Swap{1, 60});
    REQUIRE(state.WindowSwap(2) == Swap{2, 60});
    REQUIRE(state.WindowSwap(0) == Swap{0, 60});
    state.layer_swap_word = SwapWord(1, 120);
    REQUIRE(state.WindowSwap(1) == Swap{1, 60});
    state.rates = ApplyCapability(state.rates, Rate120, Rate120);
    REQUIRE(state.WindowSwap(1) == Swap{1, 120});
    REQUIRE(state.WindowSwap(2) == Swap{1, 120});
    state.Reset();
    REQUIRE(state.WindowSwap(2) == Swap{2, 60});
}

TEST_CASE("NX2 display rate: the vi2 save state keeps the rate and reads older states",
          "[core][nx2][savestate]") {
    using Core::SaveState::ServiceBlobs::Nx2Vi2State;
    Nx2Vi2State saved{};
    saved.presents = 77;
    saved.display_rates = Rate60 | Rate120;
    saved.layer_swap_word = SwapWord(1, 120);
    for (const u32 version : {1U, 2U}) {
        saved.version = version;
        auto writer = Common::SaveState::Archive::ForWrite();
        REQUIRE(saved.Serialize(writer));
        const auto buffer = writer.TakeBuffer();
        auto reader = Common::SaveState::Archive::ForRead(buffer);
        Nx2Vi2State loaded{};
        REQUIRE(loaded.Serialize(reader));
        REQUIRE(reader.Remaining() == 0);
        REQUIRE(loaded.presents == 77);
        REQUIRE(DisplayHz(loaded.display_rates) == (version == 2 ? 120 : 60));
        REQUIRE(loaded.layer_swap_word == (version == 2 ? saved.layer_swap_word : 0));
    }
}
