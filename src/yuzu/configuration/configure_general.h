// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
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

class ConfigureUpdates;

class ConfigureGeneral : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList behaviorRows READ behaviorRows CONSTANT)
    Q_PROPERTY(QVariantList platformRows READ platformRows CONSTANT)
    Q_PROPERTY(bool canReset READ canReset CONSTANT)

public:
    explicit ConfigureGeneral(const Core::System& system_,
                              std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
                              const ConfigurationShared::Builder& builder,
                              QWidget* parent = nullptr);
    ~ConfigureGeneral() override;

    void SetResetCallback(std::function<void()> callback);
    void ResetDefaults();
    void ApplyConfiguration() override;
    void SetConfiguration() override;
    [[nodiscard]] QWidget* UpdatesPage() const;

    [[nodiscard]] QVariantList behaviorRows() const;
    [[nodiscard]] QVariantList platformRows() const;
    [[nodiscard]] bool canReset() const;

    Q_INVOKABLE void resetDefaults();

signals:
    void OpenVersionManagerRequested();
    void LaunchExperimentalBuildRequested(const QString& install_dir);

private:
    void Setup(const ConfigurationShared::Builder& builder);

    std::function<void()> reset_callback;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> behavior_rows_;
    std::vector<ConfigurationShared::SettingRow*> platform_rows_;

    const Core::System& system;

#ifdef ENABLE_UPDATE_CHECKER
    std::unique_ptr<ConfigureUpdates> updates_page;
#endif
};
