// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <vector>

#include <QVariantList>

#include "qt_common/util/vk.h"
#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

namespace ConfigurationShared {
class Builder;
class SettingRow;
}

class ConfigureGraphicsAdvanced : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList rows READ rows CONSTANT)

public:
    explicit ConfigureGraphicsAdvanced(
        const Core::System& system_, std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
        const ConfigurationShared::Builder& builder, QWidget* parent = nullptr);
    ~ConfigureGraphicsAdvanced() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    void ExposeComputeOption();
    void SetUpMeshShaderMode(const std::vector<VkDeviceInfo::Record>& records);

    [[nodiscard]] QVariantList rows() const;

private:
    void Setup(const ConfigurationShared::Builder& builder);

    const Core::System& system;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> row_list;
    ConfigurationShared::SettingRow* compute_row_{};
    ConfigurationShared::SettingRow* mesh_shader_mode{};
};
