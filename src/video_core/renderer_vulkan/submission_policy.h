// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/common_types.h"

namespace Vulkan::SubmissionPolicy {

[[nodiscard]] constexpr bool NativePassBoundaryFlush(u32 draws, u32 budget, bool pass_boundary) {
    return pass_boundary && budget >= 2 && draws >= budget / 2 && draws < budget;
}

}
