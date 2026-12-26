// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <map>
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

    Q_PROPERTY(QVariantList accuracyRows READ accuracyRows CONSTANT)
    Q_PROPERTY(QVariantList backendRows READ backendRows CONSTANT)
    Q_PROPERTY(QVariantList generalRows READ generalRows CONSTANT)
    Q_PROPERTY(QVariantList unsafeRows READ unsafeRows CONSTANT)
    Q_PROPERTY(bool showBackend READ showBackend CONSTANT)
    Q_PROPERTY(bool unsafeVisible READ unsafeVisible NOTIFY unsafeVisibleChanged)

public:
    explicit ConfigureCpu(const Core::System& system_,
                          std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
                          const ConfigurationShared::Builder& builder, QWidget* parent = nullptr);
    ~ConfigureCpu() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList accuracyRows() const;
    [[nodiscard]] QVariantList backendRows() const;
    [[nodiscard]] QVariantList generalRows() const;
    [[nodiscard]] QVariantList unsafeRows() const;
    [[nodiscard]] bool showBackend() const;
    [[nodiscard]] bool unsafeVisible() const {
        return unsafe_visible_;
    }

signals:
    void unsafeVisibleChanged();

private:
    void Setup(const ConfigurationShared::Builder& builder);
    void UpdateGroup();

    const Core::System& system;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> accuracy_rows;
    std::vector<ConfigurationShared::SettingRow*> backend_rows;
    std::vector<ConfigurationShared::SettingRow*> general_rows;
    std::vector<ConfigurationShared::SettingRow*> unsafe_rows;
    ConfigurationShared::SettingRow* accuracy_row_{};
    ConfigurationShared::SettingRow* backend_row_{};
    bool unsafe_visible_{};
};
