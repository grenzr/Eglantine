// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <vector>

#include <QObject>
#include <QVariantList>

#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

namespace ConfigurationShared {
class Builder;
class SettingRow;
}

class ExperimentalBuildsPanel;
class UpdateSettingsPanel;

class ConfigureUpdates : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList rows READ rows CONSTANT)
    Q_PROPERTY(QObject* updates READ updates CONSTANT)
    Q_PROPERTY(QObject* experimental READ experimental CONSTANT)

public:
    explicit ConfigureUpdates(const Core::System& system_,
                              const ConfigurationShared::Builder& builder,
                              QWidget* parent = nullptr);
    ~ConfigureUpdates() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList rows() const;
    [[nodiscard]] QObject* updates() const;
    [[nodiscard]] QObject* experimental() const;

signals:
    void OpenVersionManagerRequested();
    void LaunchExperimentalBuildRequested(const QString& install_dir);

private:
    const Core::System& system;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> row_list;
    ConfigurationShared::SettingRow* channel_row{};
    ConfigurationShared::SettingRow* variant_row{};
    UpdateSettingsPanel* update_panel{};
    ExperimentalBuildsPanel* experimental_panel{};
};
