// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "hid_core/resources/mouse/synced_pointer.h"

using Service::HID::SyncedPointer;

namespace {

constexpr f32 MaxX = 1919.0f;
constexpr f32 MaxY = 1079.0f;
constexpr s64 SampleNs = 4'000'000;

struct Harness {
    SyncedPointer pointer{};
    f32 x{960.0f};
    f32 y{540.0f};
    s64 now{};

    SyncedPointer::Motion Sample(f32 host_x, f32 host_y) {
        now += SampleNs;
        return pointer.Follow(host_x, host_y, MaxX, MaxY, now, x, y);
    }

    void Center() {
        x = 960.0f;
        y = 540.0f;
        pointer.OnGameMove();
    }
};

}

TEST_CASE("Synced pointer follows the host cursor when the game leaves it alone",
          "[hid_core][mouse]") {
    Harness h;
    h.Sample(100.0f, 200.0f);
    CHECK(h.x == 100.0f);
    CHECK(h.y == 200.0f);
    const auto motion = h.Sample(130.0f, 190.0f);
    CHECK(h.x == 130.0f);
    CHECK(h.y == 190.0f);
    CHECK(motion.x == 30.0f);
    CHECK(motion.y == -10.0f);
}

TEST_CASE("Synced pointer reports only host motion to a game that centers it every frame",
          "[hid_core][mouse]") {
    Harness h;
    h.Center();
    h.Sample(300.0f, 900.0f);
    for (u32 frame = 0; frame < 120; ++frame) {
        CHECK(h.x == 960.0f);
        CHECK(h.y == 540.0f);
        h.Center();
        for (u32 i = 0; i < 8; ++i) {
            h.Sample(300.0f, 900.0f);
        }
    }
    h.Center();
    h.Sample(310.0f, 895.0f);
    h.Sample(320.0f, 890.0f);
    CHECK(h.x == 980.0f);
    CHECK(h.y == 530.0f);
    h.Center();
    h.Sample(320.0f, 890.0f);
    CHECK(h.x == 960.0f);
    CHECK(h.y == 540.0f);
}

TEST_CASE("Synced pointer does not jump when the host cursor comes back elsewhere",
          "[hid_core][mouse]") {
    Harness h;
    h.Center();
    h.Sample(1900.0f, 500.0f);
    h.pointer.OnHostLost();
    h.Center();
    const auto motion = h.Sample(10.0f, 500.0f);
    CHECK(motion.x == 0.0f);
    CHECK(h.x == 960.0f);
}

TEST_CASE("Synced pointer returns to the host cursor once the game stops placing it",
          "[hid_core][mouse]") {
    Harness h;
    h.Center();
    h.Sample(300.0f, 900.0f);
    CHECK(h.x == 960.0f);
    h.now += SyncedPointer::GameHoldNs;
    const auto motion = h.Sample(300.0f, 900.0f);
    CHECK(motion.x == 0.0f);
    CHECK(h.x == 300.0f);
    CHECK(h.y == 900.0f);
}
