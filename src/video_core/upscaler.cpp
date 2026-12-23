// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#include "video_core/upscaler.h"

#include "common/settings.h"

namespace VideoCore::Upscaler {

Settings::Upscaler Effective() {
    return Settings::values.upscaler.GetValue();
}

void ResetSession() noexcept {}

}
