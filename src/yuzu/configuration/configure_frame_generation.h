// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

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

class ConfigureFrameGeneration : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList rows READ rows CONSTANT)

public:
    explicit ConfigureFrameGeneration(
        const Core::System& system_, std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
        const ConfigurationShared::Builder& builder, QWidget* parent = nullptr);
    ~ConfigureFrameGeneration() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    static bool IsFrameGenerationSetting(u32 id);

    [[nodiscard]] QVariantList rows() const;

private:
    const Core::System& system;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> row_list;
};
