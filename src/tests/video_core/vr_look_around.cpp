// SPDX-License-Identifier: GPL-3.0-or-later

#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "video_core/vr_look_around.h"

namespace {

using namespace VideoCommon::VR;

Matrix Lens(float shift, float near_plane = .2f) {
    const float far_plane = 10000.0f;
    Matrix p{};
    p[0] = .9f;
    p[5] = .9f * 16.0f / 9.0f;
    p[6] = shift;
    p[10] = -(far_plane + near_plane) / (far_plane - near_plane);
    p[11] = -2 * far_plane * near_plane / (far_plane - near_plane);
    p[14] = -1;
    return p;
}

Matrix ViewTurned(float degrees) {
    const float a = degrees * .01745329252f, c = std::cos(a), s = std::sin(a);
    return {c, 0, s, 3, 0, 1, 0, -2, -s, 0, c, 7, 0, 0, 0, 1};
}

CameraOffset Head(float yaw_right_degrees) {
    CameraOffset base{0, .14f, 0, 0, 0, 5.1f};
    const float a = yaw_right_degrees * .01745329252f, c = std::cos(a), s = std::sin(a);
    base.has_head = true;
    base.head = {c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, 0, 0, 0, 1};
    return base;
}

struct Game {
    LookAround look;
    bool x{};
    bool hold{};
    int delay{};
    bool behind{};

    void Frame(float yaw, bool players_button = false) {
        hold = look.BeginFrame(true, true, Head(yaw), 97, 83);
        x = hold || players_button;
        delay = x == behind ? 0 : delay + 1;
        if (delay >= 4) {
            behind = x;
            delay = 0;
        }
        look.Observe(ViewTurned(behind ? 180.0f : 0.0f), Lens(behind ? 0.0f : -.18f));
    }
    void Frames(int count, float yaw, bool players_button = false) {
        for (int i = 0; i < count; ++i) {
            Frame(yaw, players_button);
        }
    }
};

Matrix LookingAt(const Game& game, float yaw) {
    const Matrix view = ViewTurned(game.behind ? 180.0f : 0.0f);
    CameraOffset offset = game.look.Offset(Head(yaw));
    offset.pitch = 0;
    return Multiply(RigidInverse(view), LocalTransform(offset));
}

}

TEST_CASE("LookAround: the head's angle", "[video_core]") {
    for (const float yaw : {-170.0f, -90.0f, 0.0f, 45.0f, 135.0f}) {
        REQUIRE(LookAround::HeadYawDegrees(Head(yaw)).has_value());
        REQUIRE(std::abs(*LookAround::HeadYawDegrees(Head(yaw)) - yaw) < .01f);
    }
    CameraOffset up = Head(0);
    up.head = {1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1};
    REQUIRE_FALSE(LookAround::HeadYawDegrees(up).has_value());
}

TEST_CASE("LookAround: a turned head holds the button and the world stays put", "[video_core]") {
    for (const float side : {1.0f, -1.0f}) {
        Game game;
        game.Frames(10, 60 * side);
        REQUIRE_FALSE(game.hold);
        const Matrix ahead = LookingAt(game, 100 * side);
        game.Frames(3, 100 * side);
        REQUIRE(game.hold);
        REQUIRE_FALSE(game.look.Behind());
        game.Frames(10, 100 * side);
        REQUIRE(game.look.Behind());
        REQUIRE(game.look.KeepWorld());
        const Matrix behind = LookingAt(game, 100 * side);
        for (const size_t i : {0U, 1U, 2U, 4U, 5U, 6U, 8U, 9U, 10U}) {
            REQUIRE(std::abs(ahead[i] - behind[i]) < 1e-4f);
        }
        game.Frames(30, 90 * side);
        REQUIRE(game.look.Behind());
        game.Frames(2, 80 * side);
        REQUIRE_FALSE(game.hold);
        REQUIRE(game.look.KeepWorld());
        REQUIRE(game.look.Behind());
        game.Frames(10, 80 * side);
        REQUIRE_FALSE(game.look.Behind());
    }
}

TEST_CASE("LookAround: the player's own button turns the view", "[video_core]") {
    Game game;
    game.Frames(10, 0);
    game.Frames(10, 0, true);
    REQUIRE(game.look.Behind());
    REQUIRE_FALSE(game.look.KeepWorld());
    game.Frames(10, 120, true);
    REQUIRE_FALSE(game.hold);
    game.Frames(12, 120);
    REQUIRE(game.hold);
    game.Frames(10, 120);
    REQUIRE(game.look.Behind());
    REQUIRE(game.look.KeepWorld());
}

TEST_CASE("LookAround: a button held past the turn back shows what is behind", "[video_core]") {
    Game game;
    game.Frames(10, 0);
    game.Frames(20, 120);
    REQUIRE(game.look.KeepWorld());
    game.Frames(LookAround::SettleFrames + 5, 0, true);
    REQUIRE(game.look.Behind());
    REQUIRE_FALSE(game.look.KeepWorld());
}

TEST_CASE("LookAround: the look-behind camera keeps its eyes between two near planes",
          "[video_core]") {
    Game game;
    game.Frames(10, 0);
    game.Frames(10, 120);
    REQUIRE(game.look.Behind());
    game.look.BeginFrame(true, true, Head(120), 97, 83);
    REQUIRE_FALSE(game.look.Observe(ViewTurned(180), Lens(0, .15f)));
    REQUIRE(game.look.Seen() == LookAround::Camera::Behind);
    REQUIRE_FALSE(IsMainCameraProjection(Lens(0, .15f)));
    look_behind_camera = true;
    REQUIRE(IsMainCameraProjection(Lens(0, .15f)));
    look_behind_camera = false;
}

TEST_CASE("SteadyHeading: the view goes on where it was and settles", "[video_core]") {
    for (const float degrees : {-16.0f, 7.0f, 25.0f}) {
        SteadyHeading heading;
        const Matrix before = RigidInverse(ViewTurned(10));
        const Matrix after = RigidInverse(ViewTurned(10 + degrees));
        heading.Carry(before, after);
        const Matrix steady = Multiply(after, heading.Rotation());
        for (const size_t i : {0U, 1U, 2U, 4U, 5U, 6U, 8U, 9U, 10U}) {
            REQUIRE(std::abs(steady[i] - before[i]) < 1e-4f);
        }
        for (int i = 0; i < 90; ++i) {
            heading.Step();
        }
        const Matrix settled = Multiply(after, heading.Rotation());
        REQUIRE(std::abs(settled[2] - after[2]) < .02f);
    }
    SteadyHeading heading;
    heading.Carry(RigidInverse(ViewTurned(0)), RigidInverse(ViewTurned(120)));
    REQUIRE(heading.Rotation() == Identity());
}

TEST_CASE("LookAround: other cameras are left alone", "[video_core]") {
    LookAround look;
    REQUIRE_FALSE(look.BeginFrame(true, true, Head(0), 97, 83));
    REQUIRE_FALSE(look.Observe(ViewTurned(180), Lens(0)));
    REQUIRE(look.Seen() == LookAround::Camera::Other);
    look.BeginFrame(true, true, Head(0), 97, 83);
    look.Observe(ViewTurned(0), Lens(-.18f));
    look.BeginFrame(true, true, Head(0), 97, 83);
    REQUIRE_FALSE(look.Observe(ViewTurned(60), Lens(0)));
    REQUIRE(look.Seen() == LookAround::Camera::Other);
    REQUIRE_FALSE(look.Behind());
    REQUIRE_FALSE(look.BeginFrame(false, true, Head(150), 97, 83));
    REQUIRE_FALSE(look.BeginFrame(true, false, Head(150), 97, 83));
}
