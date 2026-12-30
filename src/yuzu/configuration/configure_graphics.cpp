// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_graphics.h"

#include <algorithm>
#include <array>
#include <unordered_map>
#include <utility>

#include <QColorDialog>
#include <QList>
#include <QQuickWidget>
#include <QShowEvent>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QVariantList>

#include "common/settings.h"
#include "core/core.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/configuration/configure_frame_generation.h"
#include "yuzu/configuration/nvidia_dlss_panel.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"
#include "yuzu/configuration/vtx_hle_grey.h"

#ifdef HAS_RESHADE
#include "yuzu/configuration/configure_post_processing.h"
#endif

ConfigureGraphics::ConfigureGraphics(
    const Core::System& system_, std::vector<VkDeviceInfo::Record>& records_,
    const std::function<void()>& expose_compute_option_,
    const std::function<void(Settings::AspectRatio, Settings::ResolutionSetup)>&
        update_aspect_ratio_,
    std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group_,
    const ConfigurationShared::Builder& builder, QWidget* parent)
    : QmlTab(std::move(group_), parent), system{system_}, records{records_},
      expose_compute_option{expose_compute_option_}, update_aspect_ratio{update_aspect_ratio_} {
    setAccessibleName(tr("Graphics"));

    vtx_hle_ = &builder.VtxHle();
    RetrieveVulkanDevices();

#ifdef EGLANTINE_STREAMLINE
    dlss_panel_ = new NvidiaDlssPanel(this);
#endif

    bg_color_ = QColor::fromRgb(Settings::values.bg_red.GetValue(),
                                Settings::values.bg_green.GetValue(),
                                Settings::values.bg_blue.GetValue());
    if (!Settings::IsConfiguringGlobal()) {
        bg_custom_ = !Settings::values.bg_red.UsingGlobal();
    }

    Setup(builder);

    if (vulkan_row_ != nullptr) {
        connect(vulkan_row_, &ConfigurationShared::SettingRow::currentIndexChanged, this, [this] {
            PopulateVSyncModeSelection(false);
        });
    }
    if (aspect_row_ != nullptr) {
        connect(aspect_row_, &ConfigurationShared::SettingRow::currentIndexChanged, this,
                &ConfigureGraphics::NotifyAspectRatioChanged);
    }
    if (resolution_row_ != nullptr) {
        connect(resolution_row_, &ConfigurationShared::SettingRow::currentIndexChanged, this,
                &ConfigureGraphics::NotifyAspectRatioChanged);
    }
    if (path_row_ != nullptr) {
        connect(path_row_, &ConfigurationShared::SettingRow::currentIndexChanged, this, [this] {
            UpdatePathOptions();
            UpdateVtxHle();
        });
    }
    if (dlss_row_ != nullptr) {
        connect(dlss_row_, &ConfigurationShared::SettingRow::checkedChanged, this,
                &ConfigureGraphics::UpdateDlssLayout);
    }

    if (vulkan_row_ != nullptr) {
        vulkan_row_->setEnabled(!system.IsPoweredOn());
    }
    UpdatePathOptions();
    UpdateVtxHle();
    PopulateVSyncModeSelection(false);
    UpdateDlssLayout();

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureGraphics.qml")));
}

ConfigureGraphics::~ConfigureGraphics() = default;

QVariantList ConfigureGraphics::apiRows() const {
    return ConfigurationShared::ToVariantList(api_rows_);
}

QVariantList ConfigureGraphics::pathRows() const {
    return ConfigurationShared::ToVariantList(path_rows_);
}

QVariantList ConfigureGraphics::displayRows() const {
    return ConfigurationShared::ToVariantList(display_rows_);
}

QVariantList ConfigureGraphics::upscalingRows() const {
    return ConfigurationShared::ToVariantList(upscaling_rows_);
}

QObject* ConfigureGraphics::dlssRow() const {
    return static_cast<QObject*>(dlss_row_);
}

QObject* ConfigureGraphics::postShaderRow() const {
    return static_cast<QObject*>(post_shader_row_);
}

void ConfigureGraphics::SetConfiguration() {}

void ConfigureGraphics::Setup(const ConfigurationShared::Builder& builder) {
    std::unordered_map<u32, ConfigurationShared::SettingRow*> built;
    std::vector<u32> remaining_ids;

    for (auto* setting : Settings::values.linkage.by_category[Settings::Category::Renderer]) {
        if (setting->Id() == Settings::values.renderer_backend.Id() ||
            ConfigureFrameGeneration::IsFrameGenerationSetting(setting->Id())) {
            continue;
        }
#ifdef _WIN32
        if (setting->Id() == Settings::values.fullscreen_mode.Id()) {
            continue;
        }
#endif
#ifndef HAS_RESHADE
        if (setting->Id() == Settings::values.post_shader_enabled.Id()) {
            continue;
        }
#endif
#ifndef EGLANTINE_STREAMLINE
        if (setting->Id() == Settings::values.nvidia_dlss.Id() ||
            setting->Id() == Settings::values.nvidia_dlss_quality.Id()) {
            continue;
        }
#endif

        auto* row = [&]() {
            if (setting->Id() == Settings::values.fsr_sharpening_slider.Id()) {
                return builder.BuildRow(
                    setting, apply_funcs, View(), ConfigurationShared::RequestType::ReverseSlider,
                    true, 0.5f, nullptr,
                    tr("%", "FSR/SGSR sharpening percentage (e.g. 50%)"));
            }
            return builder.BuildRow(setting, apply_funcs, View());
        }();
        if (row == nullptr) {
            continue;
        }
        if (!row->Valid()) {
            row->deleteLater();
            continue;
        }

        const u32 id = setting->Id();
        if (id == Settings::values.vulkan_device.Id()) {
            vulkan_row_ = row;
        } else if (id == Settings::values.vsync_mode.Id()) {
            vsync_row_ = row;
        } else if (id == Settings::values.aspect_ratio.Id()) {
            aspect_row_ = row;
        } else if (id == Settings::values.resolution_setup.Id()) {
            resolution_row_ = row;
        } else if (id == Settings::values.scaling_filter.Id()) {
            scaling_row_ = row;
        } else if (id == Settings::values.anti_aliasing.Id()) {
            anti_aliasing_row_ = row;
        } else if (id == Settings::values.graphics_path.Id()) {
            path_row_ = row;
        } else if (id == Settings::values.nvn_in_pass_queries.Id()) {
            hle_only_rows_[0] = row;
        } else if (id == Settings::values.nvn_pipeline_library.Id()) {
            hle_only_rows_[1] = row;
        } else if (id == Settings::values.nvn_sync_diet.Id()) {
            hle_only_rows_[2] = row;
        } else if (id == Settings::values.nvn_shader_refresh.Id()) {
            hle_only_rows_[3] = row;
#ifdef HAS_RESHADE
        } else if (id == Settings::values.post_shader_enabled.Id()) {
            post_shader_row_ = row;
#endif
#ifdef EGLANTINE_STREAMLINE
        } else if (id == Settings::values.nvidia_dlss.Id()) {
            dlss_row_ = row;
        } else if (id == Settings::values.nvidia_dlss_quality.Id()) {
            dlss_quality_row_ = row;
#endif
        }

        built.emplace(id, row);
        remaining_ids.push_back(id);
    }

    if (vulkan_row_ != nullptr) {
        QStringList texts;
        QList<u32> values;
        for (size_t i = 0; i < vulkan_devices.size(); ++i) {
            texts.push_back(vulkan_devices[i]);
            values.push_back(static_cast<u32>(i));
        }
        int selected = Settings::values.vulkan_device.GetValue();
        if (texts.isEmpty()) {
            selected = -1;
        } else {
            selected = std::clamp(selected, 0, static_cast<int>(texts.size()) - 1);
        }
        vulkan_row_->SetCustomOptions(texts, values, selected);
    }

    const QString api_group = tr("Vulkan");
    const std::array api_order{
        Settings::values.vulkan_device.Id(),
        Settings::values.use_asynchronous_gpu_emulation.Id(),
    };
    for (const u32 id : api_order) {
        ConfigurationShared::TakeSettingRow(built, id, api_rows_, api_group);
    }

    const QString path_group = tr("Switch 2 Graphics Path");
    const std::array path_order{
        Settings::values.graphics_path.Id(),
        Settings::values.nvn_in_pass_queries.Id(),
        Settings::values.nvn_pipeline_library.Id(),
        Settings::values.nvn_sync_diet.Id(),
        Settings::values.nvn_shader_refresh.Id(),
    };
    for (const u32 id : path_order) {
        ConfigurationShared::TakeSettingRow(built, id, path_rows_, path_group);
    }

    const QString display_group = tr("Display & Resolution");
    const std::array display_order{
        Settings::values.resolution_setup.Id(),
        Settings::values.nx2_render_target.Id(),
        Settings::values.aspect_ratio.Id(),
        Settings::values.vsync_mode.Id(),
        Settings::values.fullscreen_mode.Id(),
        Settings::values.fullscreen_on_launch.Id(),
    };
    for (const u32 id : display_order) {
        ConfigurationShared::TakeSettingRow(built, id, display_rows_, display_group);
    }
    AddSearchItem(tr("Background Color"), display_group,
                  tr("Renderer letterbox and clear background color"));

    const QString upscaling_group = tr("Upscaling & Post-Processing");
    const std::array upscaling_order{
        Settings::values.upscaler.Id(),
        Settings::values.nvidia_dlss.Id(),
        Settings::values.nvidia_dlss_quality.Id(),
        Settings::values.scaling_filter.Id(),
        Settings::values.fsr_sharpening_slider.Id(),
        Settings::values.anti_aliasing.Id(),
        Settings::values.post_shader_enabled.Id(),
    };
    for (const u32 id : upscaling_order) {
        ConfigurationShared::TakeSettingRow(built, id, upscaling_rows_, upscaling_group);
    }

    for (const u32 id : remaining_ids) {
        ConfigurationShared::TakeSettingRow(built, id, upscaling_rows_, upscaling_group);
    }
}

void ConfigureGraphics::PopulateVSyncModeSelection(bool use_setting) {
    if (vsync_row_ == nullptr) {
        return;
    }

    const auto backend = Settings::values.renderer_backend.GetValue();
    if (backend == Settings::RendererBackend::Null) {
        vsync_row_->setControlEnabled(false);
        return;
    }
    vsync_row_->setControlEnabled(true);

    const auto current_setting =
        vsync_populated_ && !use_setting
            ? static_cast<Settings::VSyncMode>(vsync_row_->currentOptionValue())
            : Settings::values.vsync_mode.GetValue();
    const VkPresentModeKHR current_mode = VSyncSettingToMode(current_setting);

    const int device = vulkan_row_ != nullptr ? vulkan_row_->currentIndex() : -1;
    const std::vector<VkPresentModeKHR>& present_modes =
        device >= 0 && static_cast<size_t>(device) < device_present_modes.size()
            ? device_present_modes[static_cast<size_t>(device)]
            : default_present_modes;

    QStringList texts;
    QList<u32> values;
    int selected_index = -1;
    int index = 0;
    for (const auto present_mode : present_modes) {
        const auto mode_name = TranslateVSyncMode(present_mode);
        if (mode_name.isEmpty()) {
            continue;
        }
        texts.push_back(mode_name);
        values.push_back(static_cast<u32>(PresentModeToSetting(present_mode)));
        if (present_mode == current_mode) {
            selected_index = index;
        }
        ++index;
    }
    if (selected_index < 0 && !texts.isEmpty()) {
        selected_index = 0;
    }
    vsync_row_->SetCustomOptions(texts, values, selected_index);
    vsync_populated_ = true;

    if (!Settings::IsConfiguringGlobal()) {
        vsync_row_->SetRestoreEnabled(true);
    }
}

void ConfigureGraphics::UpdateBackgroundColor(const QColor& color) {
    if (bg_color_ == color) {
        return;
    }
    bg_color_ = color;
    emit backgroundColorChanged();
}

void ConfigureGraphics::SetBackgroundCustom(bool custom) {
    if (bg_custom_ == custom) {
        return;
    }
    bg_custom_ = custom;
    emit backgroundColorCustomChanged();
}

void ConfigureGraphics::chooseBackgroundColor() {
    const QColor color = QColorDialog::getColor(bg_color_, this);
    if (!color.isValid()) {
        return;
    }
    UpdateBackgroundColor(color);
    if (!Settings::IsConfiguringGlobal()) {
        SetBackgroundCustom(true);
    }
}

void ConfigureGraphics::restoreBackgroundColor() {
    if (Settings::IsConfiguringGlobal()) {
        return;
    }
    const int red = Settings::values.bg_red.GetValue(true);
    const int green = Settings::values.bg_green.GetValue(true);
    const int blue = Settings::values.bg_blue.GetValue(true);
    UpdateBackgroundColor(QColor::fromRgb(red, green, blue));
    SetBackgroundCustom(false);
}

void ConfigureGraphics::configurePostProcessing() {
#ifdef HAS_RESHADE
    ConfigurePostProcessing dialog(this);
    dialog.exec();
#endif
}

void ConfigureGraphics::UpdatePathOptions() {
    if (path_row_ == nullptr) {
        return;
    }
    const bool hle =
        path_row_->currentOptionValue() == static_cast<u32>(Settings::GraphicsPath::Hle);
    for (auto* row : hle_only_rows_) {
        if (row != nullptr) {
            row->setVisible(hle);
        }
    }
}

void ConfigureGraphics::UpdateVtxHle() {
    if (vtx_hle_ == nullptr || path_row_ == nullptr) {
        return;
    }
    vtx_hle_->SetPathSelection(
        static_cast<Settings::GraphicsPath>(path_row_->currentOptionValue()));
}

void ConfigureGraphics::UpdateDlssLayout() {
    if (dlss_row_ == nullptr) {
        return;
    }
    const bool checked = dlss_row_->checked();
    if (dlss_quality_row_ != nullptr) {
        dlss_quality_row_->setControlEnabled(checked);
    }
    if (scaling_row_ != nullptr) {
        scaling_row_->setControlEnabled(!checked);
        if (checked) {
            const int index = scaling_row_->OptionIndexForValue(
                static_cast<u32>(Settings::ScalingFilter::Bilinear));
            if (index >= 0) {
                scaling_row_->SetOptionIndexProgrammatic(index);
            }
        }
    }
    if (anti_aliasing_row_ != nullptr) {
        anti_aliasing_row_->setControlEnabled(!checked);
        if (checked) {
            const int index = anti_aliasing_row_->OptionIndexForValue(
                static_cast<u32>(Settings::AntiAliasing::None));
            if (index >= 0) {
                anti_aliasing_row_->SetOptionIndexProgrammatic(index);
            }
        }
    }
#ifdef EGLANTINE_STREAMLINE
    if (dlss_panel_ != nullptr) {
        static_cast<NvidiaDlssPanel*>(dlss_panel_)->Refresh();
    }
#endif
}

void ConfigureGraphics::NotifyAspectRatioChanged() {
    if (aspect_row_ == nullptr || resolution_row_ == nullptr) {
        return;
    }
    const auto ratio = static_cast<Settings::AspectRatio>(aspect_row_->currentOptionValue());
    const auto setup = static_cast<Settings::ResolutionSetup>(resolution_row_->currentOptionValue());
    update_aspect_ratio(ratio, setup);
}

void ConfigureGraphics::showEvent(QShowEvent* event) {
    if (vtx_hle_ != nullptr) {
        vtx_hle_->Refresh();
    }
#ifdef EGLANTINE_STREAMLINE
    if (dlss_panel_ != nullptr) {
        static_cast<NvidiaDlssPanel*>(dlss_panel_)->Refresh();
    }
#endif
    QWidget::showEvent(event);
}

void ConfigureGraphics::ApplyConfiguration() {
    const bool powered_on = system.IsPoweredOn();
    for (const auto& func : apply_funcs) {
        func(powered_on);
    }

    if (Settings::IsConfiguringGlobal()) {
        Settings::values.bg_red.SetValue(static_cast<u8>(bg_color_.red()));
        Settings::values.bg_green.SetValue(static_cast<u8>(bg_color_.green()));
        Settings::values.bg_blue.SetValue(static_cast<u8>(bg_color_.blue()));
    } else {
        const bool using_global = !bg_custom_;
        Settings::values.bg_red.SetGlobal(using_global);
        Settings::values.bg_green.SetGlobal(using_global);
        Settings::values.bg_blue.SetGlobal(using_global);
        if (!using_global) {
            Settings::values.bg_red.SetValue(static_cast<u8>(bg_color_.red()));
            Settings::values.bg_green.SetValue(static_cast<u8>(bg_color_.green()));
            Settings::values.bg_blue.SetValue(static_cast<u8>(bg_color_.blue()));
        }
    }

    if (!powered_on && vulkan_row_ != nullptr) {
        auto& device = Settings::values.vulkan_device;
        const bool global = Settings::IsConfiguringGlobal();
        device.SetGlobal(global || !vulkan_row_->customized());
        if ((global || vulkan_row_->customized()) && vulkan_row_->currentIndex() >= 0) {
            device.SetValue(vulkan_row_->currentOptionValue());
        }
    }
}

QString ConfigureGraphics::TranslateVSyncMode(VkPresentModeKHR mode) const {
    switch (mode) {
    case VK_PRESENT_MODE_IMMEDIATE_KHR:
        return QStringLiteral("Immediate (%1)").arg(tr("VSync Off"));
    case VK_PRESENT_MODE_MAILBOX_KHR:
        return QStringLiteral("Mailbox (%1)").arg(tr("Recommended"));
    case VK_PRESENT_MODE_FIFO_KHR:
        return QStringLiteral("FIFO (%1)").arg(tr("VSync On"));
    case VK_PRESENT_MODE_FIFO_RELAXED_KHR:
        return QStringLiteral("FIFO Relaxed");
    default:
        return {};
    }
}

void ConfigureGraphics::RetrieveVulkanDevices() {
    vulkan_devices.clear();
    vulkan_devices.reserve(records.size());
    device_present_modes.clear();
    device_present_modes.reserve(records.size());
    for (const auto& record : records) {
        vulkan_devices.push_back(QString::fromStdString(record.name));
        device_present_modes.push_back(record.vsync_support);

        if (record.has_broken_compute) {
            expose_compute_option();
        }
    }
}
