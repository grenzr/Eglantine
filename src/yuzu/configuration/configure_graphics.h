// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <functional>
#include <vector>

#include <QColor>
#include <QString>
#include <QVariantList>
#include <vulkan/vulkan_core.h>

#include "common/common_types.h"
#include "common/settings_enums.h"
#include "qt_common/util/vk.h"
#include "yuzu/configuration/qml_tab.h"

class QObject;
class QShowEvent;

namespace Core {
class System;
}

namespace ConfigurationShared {
class Builder;
class SettingRow;
class VtxHleGrey;
}

class ConfigureGraphics : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList apiRows READ apiRows CONSTANT)
    Q_PROPERTY(QVariantList pathRows READ pathRows CONSTANT)
    Q_PROPERTY(QVariantList graphicsRows READ graphicsRows CONSTANT)
    Q_PROPERTY(QVariantList displayRows READ displayRows CONSTANT)
    Q_PROPERTY(QColor backgroundColor READ backgroundColor NOTIFY backgroundColorChanged)
    Q_PROPERTY(bool backgroundColorCustom READ backgroundColorCustom
                   NOTIFY backgroundColorCustomChanged)
    Q_PROPERTY(QObject* dlssPanel READ dlssPanel CONSTANT)
    Q_PROPERTY(QObject* dlssRow READ dlssRow CONSTANT)
    Q_PROPERTY(QObject* postShaderRow READ postShaderRow CONSTANT)

public:
    explicit ConfigureGraphics(
        const Core::System& system_, std::vector<VkDeviceInfo::Record>& records,
        const std::function<void()>& expose_compute_option,
        const std::function<void(Settings::AspectRatio, Settings::ResolutionSetup)>&
            update_aspect_ratio,
        std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
        const ConfigurationShared::Builder& builder, QWidget* parent = nullptr);
    ~ConfigureGraphics() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList apiRows() const;
    [[nodiscard]] QVariantList pathRows() const;
    [[nodiscard]] QVariantList graphicsRows() const;
    [[nodiscard]] QVariantList displayRows() const;
    [[nodiscard]] QColor backgroundColor() const {
        return bg_color_;
    }
    [[nodiscard]] bool backgroundColorCustom() const {
        return bg_custom_;
    }
    [[nodiscard]] QObject* dlssPanel() const {
        return dlss_panel_;
    }
    [[nodiscard]] QObject* dlssRow() const;
    [[nodiscard]] QObject* postShaderRow() const;

    Q_INVOKABLE void chooseBackgroundColor();
    Q_INVOKABLE void restoreBackgroundColor();
    Q_INVOKABLE void configurePostProcessing();

signals:
    void backgroundColorChanged();
    void backgroundColorCustomChanged();

private:
    void showEvent(QShowEvent* event) override;

    void Setup(const ConfigurationShared::Builder& builder);
    void PopulateVSyncModeSelection(bool use_setting);
    void UpdateBackgroundColor(const QColor& color);
    void SetBackgroundCustom(bool custom);
    void UpdateAPILayout();
    void UpdatePathOptions();
    void UpdateVtxHle();
    void UpdateDlssLayout();
    void UpdateDeviceSelection(int device);
    void RetrieveVulkanDevices();
    void NotifyAspectRatioChanged();

    [[nodiscard]] QString TranslateVSyncMode(VkPresentModeKHR mode,
                                             Settings::RendererBackend backend) const;
    [[nodiscard]] Settings::RendererBackend GetCurrentGraphicsBackend() const;

    const Core::System& system;
    std::vector<VkDeviceInfo::Record>& records;
    const std::function<void()>& expose_compute_option;
    const std::function<void(Settings::AspectRatio, Settings::ResolutionSetup)>
        update_aspect_ratio;
    std::vector<std::function<void(bool)>> apply_funcs;

    std::vector<QString> vulkan_devices;
    std::vector<std::vector<VkPresentModeKHR>> device_present_modes;
    ConfigurationShared::VtxHleGrey* vtx_hle_{};

    std::vector<ConfigurationShared::SettingRow*> api_rows_;
    std::vector<ConfigurationShared::SettingRow*> path_rows_;
    std::vector<ConfigurationShared::SettingRow*> graphics_rows_;
    std::vector<ConfigurationShared::SettingRow*> display_rows_;
    ConfigurationShared::SettingRow* api_row_{};
    ConfigurationShared::SettingRow* vulkan_row_{};
    ConfigurationShared::SettingRow* path_row_{};
    ConfigurationShared::SettingRow* vsync_row_{};
    ConfigurationShared::SettingRow* aspect_row_{};
    ConfigurationShared::SettingRow* resolution_row_{};
    ConfigurationShared::SettingRow* scaling_row_{};
    ConfigurationShared::SettingRow* anti_aliasing_row_{};
    ConfigurationShared::SettingRow* dlss_row_{};
    ConfigurationShared::SettingRow* dlss_quality_row_{};
    ConfigurationShared::SettingRow* post_shader_row_{};
    std::array<ConfigurationShared::SettingRow*, 4> hle_only_rows_{};
    QObject* dlss_panel_{};
    QColor bg_color_;
    u32 vulkan_device_{};
    bool bg_custom_{};
    bool vsync_populated_{};
};
