// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QWidget>
#include "qt_common/config/shared_translation.h"

namespace Settings {
class BasicSetting;
}

namespace ConfigurationShared {

class VtxHleGrey;
class SettingRow;

enum class RequestType {
    Default,
    ComboBox,
    SpinBox,
    Slider,
    ReverseSlider,
    LineEdit,
    HexEdit,
    DateTimeEdit,
    RadioGroup,
    MaxEnum,
};

constexpr float default_multiplier{1.f};
constexpr float default_float_multiplier{100.f};
static const QString default_suffix = QString();

class Builder {
public:
    explicit Builder(QWidget* parent, bool runtime_lock);
    ~Builder();

    SettingRow* BuildRow(Settings::BasicSetting* setting,
                         std::vector<std::function<void(bool)>>& apply_funcs, QObject* row_parent,
                         RequestType request = RequestType::Default, bool managed = true,
                         float multiplier = default_multiplier,
                         Settings::BasicSetting* other_setting = nullptr,
                         const QString& suffix = default_suffix) const;

    const ComboboxTranslationMap& ComboboxTranslations() const;

    VtxHleGrey& VtxHle() const;

private:
    std::unique_ptr<TranslationMap> translations;
    std::unique_ptr<ComboboxTranslationMap> combobox_translations;

    const bool runtime_lock;
    VtxHleGrey* vtx_hle;
};

}
