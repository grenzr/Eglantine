// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/settings_enums.h"

namespace Vulkan::Nvn {

[[nodiscard]] constexpr bool FrameGenTypeSupported(Settings::FrameGenType type) {
#ifdef HAS_LSFG
    return type == Settings::FrameGenType::Lsfg || type == Settings::FrameGenType::Fsr3;
#else
    static_cast<void>(type);
    return false;
#endif
}

[[nodiscard]] constexpr bool PresentFrameNeedsStorage(bool dlaa, bool frame_gen_enabled,
                                                      Settings::FrameGenType type) {
    return dlaa || (frame_gen_enabled && FrameGenTypeSupported(type));
}

}
