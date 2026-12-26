// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <vector>

#include <QVariantList>

#include "common/common_types.h"
#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

namespace ConfigurationShared {
class Builder;
class SettingRow;
}

class ConfigureSystem : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList systemRows READ systemRows CONSTANT)
    Q_PROPERTY(QVariantList coreRows READ coreRows CONSTANT)
    Q_PROPERTY(QString localeWarning READ localeWarning NOTIFY localeWarningChanged)

public:
    explicit ConfigureSystem(Core::System& system_,
                             std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
                             const ConfigurationShared::Builder& builder,
                             QWidget* parent = nullptr);
    ~ConfigureSystem() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList systemRows() const;
    [[nodiscard]] QVariantList coreRows() const;
    [[nodiscard]] QString localeWarning() const {
        return locale_warning_;
    }

signals:
    void localeWarningChanged();

private:
    void Setup(const ConfigurationShared::Builder& builder);
    void UpdateLocaleWarning();
    void UpdateRtcTime();
    void OnRtcEnabledChanged();
    void OnRtcDateChanged();
    void RestoreRtc();

    Core::System& system;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> system_rows_;
    std::vector<ConfigurationShared::SettingRow*> core_rows_;
    ConfigurationShared::SettingRow* region_row_{};
    ConfigurationShared::SettingRow* language_row_{};
    ConfigurationShared::SettingRow* rtc_row_{};
    QString locale_warning_;
    s64 rtc_offset_{};
    bool rtc_using_global_{true};
    bool updating_rtc_{};
};
