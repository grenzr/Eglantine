// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/shared_widget.h"

#include <functional>
#include <utility>
#include <vector>

#include <QWidget>

#include "common/logging.h"
#include "common/settings.h"
#include "common/settings_common.h"
#include "common/vtx_hle_settings.h"
#include "qt_common/config/shared_translation.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/vtx_hle_grey.h"

namespace ConfigurationShared {

namespace {

bool IsAndroidOnly(const Settings::BasicSetting& setting) {
    const std::string& label = setting.GetLabel();
    return label == "emulate_bgr565";
}

}

Builder::Builder(QWidget* parent_, bool runtime_lock_)
    : translations{InitializeTranslations(parent_)},
      combobox_translations{ComboboxEnumeration(parent_)},
      runtime_lock{runtime_lock_}, vtx_hle{new VtxHleGrey(!runtime_lock_, parent_)} {}

Builder::~Builder() = default;

SettingRow* Builder::BuildRow(Settings::BasicSetting* setting,
                              std::vector<std::function<void(bool)>>& apply_funcs,
                              QObject* row_parent, RequestType request, bool managed,
                              float multiplier, Settings::BasicSetting* other_setting,
                              const QString& suffix) const {
    if (IsAndroidOnly(*setting)) {
        return nullptr;
    }

    if (!Settings::IsConfiguringGlobal() && !setting->Switchable()) {
        return nullptr;
    }

    if (setting->Specialization() == Settings::Specialization::Paired) {
        LOG_DEBUG(Frontend, "\"{}\" has specialization Paired: ignoring", setting->GetLabel());
        return nullptr;
    }

    SettingRow* const row =
        new SettingRow(setting, *translations, *combobox_translations, row_parent, runtime_lock,
                       apply_funcs, request, managed, multiplier, other_setting, suffix);
    if (row->Valid()) {
        if (const auto* const entry = Settings::VtxHle::Find(setting->GetLabel())) {
            vtx_hle->Track(row, *entry);
        }
    }
    return row;
}

const ComboboxTranslationMap& Builder::ComboboxTranslations() const {
    return *combobox_translations;
}

VtxHleGrey& Builder::VtxHle() const {
    return *vtx_hle;
}

}
