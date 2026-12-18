// SPDX-FileCopyrightText: Copyright 2027 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>
#include "input_common/input_engine.h"

TEST_CASE("InputEngine ignores input from unregistered controllers", "[input_common]") {
    struct Engine : InputCommon::InputEngine {
        using InputEngine::InputEngine;
        using InputEngine::SetButton;
    };

    Engine engine{"test"};
    const PadIdentifier pad{};
    engine.SetButton(pad, 0, true);

    engine.PreSetController(pad);
    engine.PreSetButton(pad, 0);
    REQUIRE_FALSE(engine.GetButton(pad, 0));
    REQUIRE(engine.GetMotion(pad, 0).delta_timestamp == 0);

    engine.SetButton(pad, 0, true);
    REQUIRE(engine.GetButton(pad, 0));
}
