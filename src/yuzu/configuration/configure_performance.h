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
                              const ConfigurationShared::Builder& builder,
                              const std::vector<VkDeviceInfo::Record>& records,
                              QWidget* parent = nullptr);
    ~ConfigureShaders() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList compilationRows() const;
    [[nodiscard]] QVariantList cacheRows() const;

    static bool IsShaderSetting(u32 id);

    static void SetUpMeshShaderMode(ConfigurationShared::Widget* widget,
                                    const std::vector<VkDeviceInfo::Record>& records,
                                    std::vector<std::function<void(bool)>>& apply_funcs);
    static void SetUpMeshShaderMode(ConfigurationShared::SettingRow* row,
                                    const std::vector<VkDeviceInfo::Record>& records,
                                    std::vector<std::function<void(bool)>>& apply_funcs);

private:
    const Core::System& system;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> compilation_rows;
    std::vector<ConfigurationShared::SettingRow*> cache_rows;
};

class ConfigureRam : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList generalRows READ generalRows CONSTANT)
    Q_PROPERTY(bool canConfigureJit READ canConfigureJit CONSTANT)
    Q_PROPERTY(QVariantList jitPresetOptions READ jitPresetOptions CONSTANT)
    Q_PROPERTY(int jitPresetIndex READ jitPresetIndex WRITE setJitPresetIndex NOTIFY jitPreviewChanged)
    Q_PROPERTY(int jitCustomSize READ jitCustomSize WRITE setJitCustomSize NOTIFY jitPreviewChanged)
    Q_PROPERTY(bool jitCustomVisible READ jitCustomVisible NOTIFY jitPreviewChanged)
    Q_PROPERTY(int jitCustomMinimum READ jitCustomMinimum CONSTANT)
    Q_PROPERTY(int jitCustomMaximum READ jitCustomMaximum CONSTANT)
    Q_PROPERTY(bool jitEditable READ jitEditable CONSTANT)
    Q_PROPERTY(QString jitBudgetText READ jitBudgetText NOTIFY jitPreviewChanged)
    Q_PROPERTY(QString jitBudgetToolTip READ jitBudgetToolTip NOTIFY jitPreviewChanged)
    Q_PROPERTY(QString jitPresetToolTip READ jitPresetToolTip CONSTANT)

public:
    explicit ConfigureRam(const Core::System& system_, const ConfigurationShared::Builder& builder,
                          QWidget* parent = nullptr);
    ~ConfigureRam() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList generalRows() const;
    [[nodiscard]] bool canConfigureJit() const;
    [[nodiscard]] QVariantList jitPresetOptions() const {
        return jit_preset_options_;
    }
    [[nodiscard]] int jitPresetIndex() const {
        return jit_preset_index_;
    }
    void setJitPresetIndex(int index);
    [[nodiscard]] int jitCustomSize() const {
        return jit_custom_size_;
    }
    void setJitCustomSize(int size);
    [[nodiscard]] bool jitCustomVisible() const {
        return jit_custom_visible_;
    }
    [[nodiscard]] int jitCustomMinimum() const;
    [[nodiscard]] int jitCustomMaximum() const;
    [[nodiscard]] bool jitEditable() const;
    [[nodiscard]] QString jitBudgetText() const {
        return jit_budget_text_;
    }
    [[nodiscard]] QString jitBudgetToolTip() const {
        return jit_budget_tooltip_;
    }
    [[nodiscard]] QString jitPresetToolTip() const;

signals:
    void jitPreviewChanged();

private:
    [[nodiscard]] u32 SelectedJitSizeMiB() const;
    void UpdateJitPreview();

    const Core::System& system;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> general_rows;
    QVariantList jit_preset_options_;
    std::vector<u32> jit_preset_values_;
    int jit_preset_index_{};
    int jit_custom_size_{512};
    bool jit_custom_visible_{};
    QString jit_budget_text_;
    QString jit_budget_tooltip_;
};
