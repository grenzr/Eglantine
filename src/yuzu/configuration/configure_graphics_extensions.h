// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <functional>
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

class ConfigureGraphicsExtensions : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList extensionRows READ extensionRows CONSTANT)
    Q_PROPERTY(QVariantList unswizzleRows READ unswizzleRows CONSTANT)
    Q_PROPERTY(QVariantList hackRows READ hackRows CONSTANT)

public:
    explicit ConfigureGraphicsExtensions(
        const Core::System& system_, std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
        const ConfigurationShared::Builder& builder, QWidget* parent = nullptr);
    ~ConfigureGraphicsExtensions() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList extensionRows() const;
    [[nodiscard]] QVariantList unswizzleRows() const;
    [[nodiscard]] QVariantList hackRows() const;

private:
    void Setup(const ConfigurationShared::Builder& builder);
    void UpdateUnswizzleControls();

    const Core::System& system;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> extension_rows;
    std::vector<ConfigurationShared::SettingRow*> unswizzle_rows;
    std::vector<ConfigurationShared::SettingRow*> hack_rows;
    ConfigurationShared::SettingRow* unswizzle_enabled_row_{};
    std::array<ConfigurationShared::SettingRow*, 3> unswizzle_sub_rows_{};
};
