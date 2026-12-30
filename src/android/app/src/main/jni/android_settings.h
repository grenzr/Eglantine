// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <common/settings_common.h>
#include "common/common_types.h"
#include "common/settings_setting.h"
#include "common/settings_enums.h"

namespace AndroidSettings {

    struct GameDir {
        std::string path;
        bool deep_scan = false;
    };

    struct OverlayControlData {
        std::string id;
        bool enabled;
        std::pair<double, double> landscape_position;
        std::pair<double, double> portrait_position;
        std::pair<double, double> foldable_position;
        float individual_scale;
    };

    struct Values {
#include "android_settings_values.inc"
};

    extern Values values;

}
