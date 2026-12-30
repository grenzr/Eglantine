// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "video_core/shader_notify.h"

TEST_CASE("Shader notice: builds that finish between two looks are not shown", "[video_core]") {
    VideoCore::ShaderNotify notify;
    for (int i = 0; i < 3; ++i) {
        notify.MarkShaderBuilding();
        notify.MarkShaderComplete();
        CHECK(notify.ShadersBuilding() == 0);
    }
    notify.MarkShaderBuilding();
    CHECK(notify.ShadersBuilding() == 1);
}

TEST_CASE("Shader notice: a build seen running stays shown for a moment", "[video_core]") {
    VideoCore::ShaderNotify notify;
    notify.MarkShaderBuilding();
    notify.MarkShaderBuilding();
    CHECK(notify.ShadersBuilding() == 2);
    notify.MarkShaderComplete();
    CHECK(notify.ShadersBuilding() == 2);
    notify.MarkShaderComplete();
    CHECK(notify.ShadersBuilding() == 2);
    CHECK(notify.NumBuildingNoReport() == 0);
}
