// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <QStringList>
#include <QVariantList>

#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

namespace ConfigurationShared {
class Builder;
class SettingRow;
}

class ConfigureGeneral : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList rows READ rows CONSTANT)
    Q_PROPERTY(QStringList externalDirectories READ externalDirectories NOTIFY externalDirectoriesChanged)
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

    [[nodiscard]] QVariantList rows() const;
    [[nodiscard]] QStringList externalDirectories() const {
        return external_directories_;
    }
    [[nodiscard]] bool canReset() const;

    Q_INVOKABLE void addExternalContentDirectory();
    Q_INVOKABLE void removeExternalContentDirectory(int index);
    Q_INVOKABLE void resetDefaults();

signals:
    void ExternalContentDirsChanged();
    void OpenVersionManagerRequested();
    void LaunchExperimentalBuildRequested(const QString& install_dir);
    void externalDirectoriesChanged();

private:
    void Setup(const ConfigurationShared::Builder& builder);
    void UpdateExternalContentList();

    std::function<void()> reset_callback;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> row_list;
    QStringList external_directories_;

    const Core::System& system;

    std::unique_ptr<QWidget> updates_page;
};
