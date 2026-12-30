// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "common/common_types.h"
#include "video_core/renderer_vulkan/submission_policy.h"

TEST_CASE("Native submissions flush at a pass boundary from half the budget",
          "[video_core][submission_policy]") {
    using Vulkan::SubmissionPolicy::NativePassBoundaryFlush;
    REQUIRE_FALSE(NativePassBoundaryFlush(0, 128, true));
    REQUIRE_FALSE(NativePassBoundaryFlush(63, 128, true));
    REQUIRE(NativePassBoundaryFlush(64, 128, true));
    REQUIRE(NativePassBoundaryFlush(127, 128, true));
    REQUIRE_FALSE(NativePassBoundaryFlush(128, 128, true));
    REQUIRE_FALSE(NativePassBoundaryFlush(64, 128, false));
    REQUIRE_FALSE(NativePassBoundaryFlush(2047, 4096, true));
    REQUIRE(NativePassBoundaryFlush(2048, 4096, true));
    REQUIRE(NativePassBoundaryFlush(4095, 4096, true));
    REQUIRE_FALSE(NativePassBoundaryFlush(4096, 4096, true));
    REQUIRE_FALSE(NativePassBoundaryFlush(16, 32, false));
    REQUIRE_FALSE(NativePassBoundaryFlush(0, 0, true));
    REQUIRE_FALSE(NativePassBoundaryFlush(0, 1, true));
}
