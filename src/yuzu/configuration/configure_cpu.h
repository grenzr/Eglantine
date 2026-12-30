// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <QVariantList>

#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

namespace ConfigurationShared {
class Builder;
class SettingRow;
}

class ConfigureCpu : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList cpuRows READ cpuRows CONSTANT)
    Q_PROPERTY(QVariantList memoryRows READ memoryRows CONSTANT)

public:
    explicit ConfigureCpu(const Core::System& system_,
                          std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
                          const ConfigurationShared::Builder& builder, QWidget* parent = nullptr);
    ~ConfigureCpu() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList cpuRows() const;
    [[nodiscard]] QVariantList memoryRows() const;

private:
    void Setup(const ConfigurationShared::Builder& builder);

    const Core::System& system;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> cpu_rows_;
    std::vector<ConfigurationShared::SettingRow*> memory_rows_;
};
