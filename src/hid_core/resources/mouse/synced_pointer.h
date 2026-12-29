// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>

#include "common/common_types.h"

namespace Service::HID {

class SyncedPointer {
public:
    struct Motion {
        f32 x;
        f32 y;
    };

    static constexpr s64 GameHoldNs = 1'000'000'000;

    void OnGameMove() {
        game_moved = true;
    }

    void OnHostLost() {
        host_known = false;
    }

    Motion Follow(f32 host_x, f32 host_y, f32 max_x, f32 max_y, s64 now_ns, f32& x, f32& y) {
        if (game_moved) {
            game_moved = false;
            game_holds = true;
            last_game_move_ns = now_ns;
        } else if (game_holds && now_ns - last_game_move_ns > GameHoldNs) {
            game_holds = false;
        }
        const Motion motion{host_known ? host_x - last_host_x : 0.0f,
                            host_known ? host_y - last_host_y : 0.0f};
        host_known = true;
        last_host_x = host_x;
        last_host_y = host_y;
        x = std::clamp(game_holds ? x + motion.x : host_x, 0.0f, max_x);
        y = std::clamp(game_holds ? y + motion.y : host_y, 0.0f, max_y);
        return motion;
    }

private:
    bool host_known{};
    bool game_moved{};
    bool game_holds{};
    f32 last_host_x{};
    f32 last_host_y{};
    s64 last_game_move_ns{};
};

}
