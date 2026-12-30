// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "core/hle/service/nvdrv.h"

TEST_CASE("NvMap late unpin cannot poison a later mapping", "[core][nvmap]") {
    using Handle = Service::Nvidia::NvCore::NvMap::Handle;
    using Result = Handle::UnpinResult;
    Handle handle{4096, 4};

    CHECK(handle.DropPin() == Result::Imbalanced);
    CHECK(handle.pins == 0);
    CHECK(handle.DropPin() == Result::Imbalanced);
    CHECK(handle.pins == 0);

    ++handle.pins;
    ++handle.pins;
    CHECK(handle.DropPin() == Result::StillPinned);
    CHECK(handle.pins == 1);
    CHECK(handle.DropPin() == Result::LastPin);
    CHECK(handle.pins == 0);

    CHECK(handle.DropPin() == Result::Imbalanced);
    CHECK(handle.pins == 0);
}
