// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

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

class ConfigureApplets : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList rows READ rows CONSTANT)

public:
    explicit ConfigureApplets(Core::System& system_,
                              std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
                              const ConfigurationShared::Builder& builder,
                              QWidget* parent = nullptr);
    ~ConfigureApplets() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList rows() const;

private:
    void Setup(const ConfigurationShared::Builder& builder);

    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> row_list;
    Core::System& system;
};
