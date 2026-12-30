// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QWidget>

#include "qt_common/util/vk.h"
#include "yuzu/configuration/configuration_shared.h"
#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

namespace ConfigurationShared {
class Builder;
class SettingRow;
class Widget;
}

namespace Performance {

enum class Platform { Nvidia, Amd, Intel, MacOs };

[[nodiscard]] const VkDeviceInfo::Record* PrimaryDevice(
    const std::vector<VkDeviceInfo::Record>& records);

class State : public QObject {
    Q_OBJECT

public:
    explicit State(QObject* parent = nullptr);

    [[nodiscard]] bool IsEnabled(const std::string& line) const;
    void SetEnabled(const std::string& line, bool enabled);
    void Apply() const;
    [[nodiscard]] std::string Fingerprint() const;
    [[nodiscard]] static std::filesystem::path SwitchFilePath();
    [[nodiscard]] static bool CreateSwitchFile();

signals:
    void Changed();

private:
    std::set<std::string> enabled;
};

class VendorPage : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList features READ features NOTIFY featuresChanged)
    Q_PROPERTY(QString warning READ warning CONSTANT)
    Q_PROPERTY(QString warningDetail READ warningDetail CONSTANT)
    Q_PROPERTY(QString footerToolTip READ footerToolTip CONSTANT)

public:
    explicit VendorPage(Platform platform, State& state,
                        const std::vector<VkDeviceInfo::Record>& records,
                        QObject* parent = nullptr);
    ~VendorPage() override;

    [[nodiscard]] QVariantList features() const {
        return feature_list_;
    }
    [[nodiscard]] QString warning() const {
        return warning_;
    }
    [[nodiscard]] QString warningDetail() const {
        return warning_detail_;
    }
    [[nodiscard]] QString footerToolTip() const {
        return footer_tooltip_;
    }

    Q_INVOKABLE void setFeatureEnabled(int index, bool enabled);
    Q_INVOKABLE void selectRecommended();
    Q_INVOKABLE void selectNone();

signals:
    void featuresChanged();

private:
    struct Row {
        std::string line;
        QString title;
        QString status;
        QString tooltip;
        bool warn{};
        bool recommended{};
        bool unsupported{};
        bool checked{};
    };

    void Refresh();
    void RebuildFeatureList();

    State& state;
    std::vector<Row> rows;
    std::vector<std::string> recommended_lines;
    QVariantList feature_list_;
    QString warning_;
    QString warning_detail_;
    QString footer_tooltip_;
};

}

class ConfigureGpu : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList vendorOptions READ vendorOptions CONSTANT)
    Q_PROPERTY(QVariantList pages READ pages CONSTANT)
    Q_PROPERTY(int currentVendorIndex READ currentVendorIndex WRITE setCurrentVendorIndex NOTIFY currentVendorIndexChanged)
    Q_PROPERTY(QString openSwitchesToolTip READ openSwitchesToolTip CONSTANT)

public:
    explicit ConfigureGpu(Performance::State& state,
                          const std::vector<VkDeviceInfo::Record>& records,
                          QWidget* parent = nullptr);
    ~ConfigureGpu() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList vendorOptions() const {
        return vendor_options_;
    }
    [[nodiscard]] QVariantList pages() const;
    [[nodiscard]] int currentVendorIndex() const {
        return current_vendor_index_;
    }
    void setCurrentVendorIndex(int index);
    [[nodiscard]] QString openSwitchesToolTip() const {
        return open_switches_tooltip_;
    }

    Q_INVOKABLE void openSwitchesFile();

signals:
    void currentVendorIndexChanged();

private:
    Performance::State& state;
    std::vector<Performance::VendorPage*> page_models;
    QVariantList vendor_options_;
    QString open_switches_tooltip_;
    int current_vendor_index_{};
};

class ConfigureShaders : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList compilationRows READ compilationRows CONSTANT)
    Q_PROPERTY(QVariantList cacheRows READ cacheRows CONSTANT)

public:
    explicit ConfigureShaders(const Core::System& system_,
                              std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
                              const ConfigurationShared::Builder& builder,
                              const std::vector<VkDeviceInfo::Record>& records,
                              QWidget* parent = nullptr);
    ~ConfigureShaders() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList compilationRows() const;
    [[nodiscard]] QVariantList cacheRows() const;

    static bool IsShaderSetting(u32 id);

    static void SetUpMeshShaderMode(ConfigurationShared::SettingRow* row,
                                    const std::vector<VkDeviceInfo::Record>& records,
                                    std::vector<std::function<void(bool)>>& apply_funcs);

private:
    const Core::System& system;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> compilation_rows;
    std::vector<ConfigurationShared::SettingRow*> cache_rows;
};
