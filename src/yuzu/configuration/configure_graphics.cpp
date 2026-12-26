// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_graphics.h"

#include <algorithm>
#include <map>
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

namespace {

QVariantList ToVariantList(const std::vector<ConfigurationShared::SettingRow*>& rows) {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(rows.size()));
    for (auto* row : rows) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(row)));
    }
    return list;
}

}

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

    if (api_row_ != nullptr) {
        connect(api_row_, &ConfigurationShared::SettingRow::currentIndexChanged, this, [this] {
            UpdateAPILayout();
            PopulateVSyncModeSelection(false);
        });
        connect(api_row_, &ConfigurationShared::SettingRow::customizedChanged, this, [this] {
            UpdateAPILayout();
            PopulateVSyncModeSelection(false);
        });
    }
    if (vulkan_row_ != nullptr) {
        connect(vulkan_row_, &ConfigurationShared::SettingRow::currentIndexChanged, this, [this] {
            UpdateDeviceSelection(vulkan_row_->currentIndex());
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

    if (api_row_ != nullptr && UISettings::values.has_broken_vulkan) {
        api_row_->setEnabled(false);
    }

    UpdatePathOptions();
    UpdateAPILayout();
    PopulateVSyncModeSelection(false);
    UpdateDlssLayout();

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureGraphics.qml")));
}

ConfigureGraphics::~ConfigureGraphics() = default;

QVariantList ConfigureGraphics::apiRows() const {
    return ToVariantList(api_rows_);
}

QVariantList ConfigureGraphics::pathRows() const {
    return ToVariantList(path_rows_);
}

QVariantList ConfigureGraphics::graphicsRows() const {
    return ToVariantList(graphics_rows_);
}

QVariantList ConfigureGraphics::displayRows() const {
    return ToVariantList(display_rows_);
}

QObject* ConfigureGraphics::dlssRow() const {
    return static_cast<QObject*>(dlss_row_);
}

QObject* ConfigureGraphics::postShaderRow() const {
    return static_cast<QObject*>(post_shader_row_);
}

void ConfigureGraphics::SetConfiguration() {}

void ConfigureGraphics::Setup(const ConfigurationShared::Builder& builder) {
    std::map<u32, ConfigurationShared::SettingRow*> hold_graphics;
    std::map<u32, ConfigurationShared::SettingRow*> hold_display;
    std::map<u32, ConfigurationShared::SettingRow*> hold_path;

    const auto is_path_setting = [](u32 id) {
        return id == Settings::values.graphics_path.Id() ||
               id == Settings::values.nvn_in_pass_queries.Id() ||
               id == Settings::values.nvn_pipeline_library.Id() ||
               id == Settings::values.nvn_sync_diet.Id() ||
               id == Settings::values.nvn_shader_refresh.Id();
    };

    for (auto* setting : Settings::values.linkage.by_category[Settings::Category::Renderer]) {
        if (ConfigureFrameGeneration::IsFrameGenerationSetting(setting->Id())) {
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

        if (setting->Id() == Settings::values.renderer_backend.Id()) {
            api_row_ = row;
            row->SetSearchGroup(tr("API Settings"));
        } else if (setting->Id() == Settings::values.vulkan_device.Id()) {
            vulkan_row_ = row;
            row->SetSearchGroup(tr("API Settings"));
        } else if (setting->Id() == Settings::values.vsync_mode.Id()) {
            vsync_row_ = row;
            row->SetSearchGroup(tr("Graphics Settings"));
            hold_graphics.emplace(setting->Id(), row);
        } else if (setting->Id() == Settings::values.aspect_ratio.Id()) {
            aspect_row_ = row;
            row->SetSearchGroup(tr("Graphics Settings"));
            hold_graphics.emplace(setting->Id(), row);
        } else if (setting->Id() == Settings::values.resolution_setup.Id()) {
            resolution_row_ = row;
            row->SetSearchGroup(tr("Graphics Settings"));
            hold_graphics.emplace(setting->Id(), row);
        } else if (setting->Id() == Settings::values.nx2_render_target.Id()) {
            row->SetSearchGroup(tr("Graphics Settings"));
            hold_graphics.emplace(setting->Id(), row);
#ifdef HAS_RESHADE
        } else if (setting->Id() == Settings::values.post_shader_enabled.Id()) {
            post_shader_row_ = row;
            row->SetSearchGroup(tr("Graphics Settings"));
            hold_graphics.emplace(setting->Id(), row);
#endif
#ifdef EGLANTINE_STREAMLINE
        } else if (setting->Id() == Settings::values.nvidia_dlss.Id()) {
            dlss_row_ = row;
            row->SetSearchGroup(tr("Graphics Settings"));
            hold_graphics.emplace(setting->Id(), row);
        } else if (setting->Id() == Settings::values.nvidia_dlss_quality.Id()) {
            dlss_quality_row_ = row;
            row->SetSearchGroup(tr("Graphics Settings"));
            hold_graphics.emplace(setting->Id(), row);
#endif
        } else if (setting->Id() == Settings::values.fullscreen_mode.Id() ||
                   setting->Id() == Settings::values.fullscreen_on_launch.Id()) {
            row->SetSearchGroup(tr("Display"));
            hold_display.emplace(setting->Id(), row);
        } else if (setting->Id() == Settings::values.scaling_filter.Id()) {
            scaling_row_ = row;
            row->SetSearchGroup(tr("Graphics Settings"));
            hold_graphics.emplace(setting->Id(), row);
        } else if (setting->Id() == Settings::values.anti_aliasing.Id()) {
            anti_aliasing_row_ = row;
            row->SetSearchGroup(tr("Graphics Settings"));
            hold_graphics.emplace(setting->Id(), row);
        } else if (is_path_setting(setting->Id())) {
            row->SetSearchGroup(tr("Graphics Path"));
            hold_path.emplace(setting->Id(), row);
            if (setting->Id() == Settings::values.graphics_path.Id()) {
                path_row_ = row;
            } else if (setting->Id() == Settings::values.nvn_in_pass_queries.Id()) {
                hle_only_rows_[0] = row;
            } else if (setting->Id() == Settings::values.nvn_pipeline_library.Id()) {
                hle_only_rows_[1] = row;
            } else if (setting->Id() == Settings::values.nvn_sync_diet.Id()) {
                hle_only_rows_[2] = row;
            } else if (setting->Id() == Settings::values.nvn_shader_refresh.Id()) {
                hle_only_rows_[3] = row;
            }
        } else {
            row->SetSearchGroup(tr("Graphics Settings"));
            hold_graphics.emplace(setting->Id(), row);
        }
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

    if (api_row_ != nullptr) {
        api_rows_.push_back(api_row_);
    }
    if (vulkan_row_ != nullptr) {
        api_rows_.push_back(vulkan_row_);
    }
    for (const auto& [id, row] : hold_path) {
        path_rows_.push_back(row);
    }
    for (const auto& [id, row] : hold_graphics) {
        graphics_rows_.push_back(row);
    }
    for (const auto& [id, row] : hold_display) {
        display_rows_.push_back(row);
    }
}

void ConfigureGraphics::PopulateVSyncModeSelection(bool use_setting) {
    if (vsync_row_ == nullptr) {
        return;
    }

    const Settings::RendererBackend backend = GetCurrentGraphicsBackend();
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
        backend == Settings::RendererBackend::Vulkan && device >= 0 &&
                static_cast<size_t>(device) < device_present_modes.size()
            ? device_present_modes[static_cast<size_t>(device)]
            : default_present_modes;

    QStringList texts;
    QList<u32> values;
    int selected_index = -1;
    int index = 0;
    for (const auto present_mode : present_modes) {
        const auto mode_name = TranslateVSyncMode(present_mode, backend);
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
        const Settings::VSyncMode global_vsync_mode = Settings::values.vsync_mode.GetValue(true);
        const bool is_gl = backend == Settings::RendererBackend::OpenGL_GLSL ||
                           backend == Settings::RendererBackend::OpenGL_GLASM ||
                           backend == Settings::RendererBackend::OpenGL_SPIRV;
        vsync_row_->SetRestoreEnabled(
            (is_gl && (global_vsync_mode == Settings::VSyncMode::Immediate ||
                       global_vsync_mode == Settings::VSyncMode::Fifo)) ||
            backend == Settings::RendererBackend::Vulkan);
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

void ConfigureGraphics::UpdateAPILayout() {
    if (api_row_ == nullptr) {
        return;
    }

    const bool runtime_lock = !system.IsPoweredOn();
    const bool need_global =
        !Settings::IsConfiguringGlobal() && !api_row_->customized();
    vulkan_device_ = Settings::values.vulkan_device.GetValue(need_global);

    if (vulkan_row_ != nullptr) {
        vulkan_row_->setEnabled(!need_global && runtime_lock);
        const bool is_vulkan = GetCurrentGraphicsBackend() == Settings::RendererBackend::Vulkan;
        vulkan_row_->setVisible(is_vulkan);
        if (is_vulkan && static_cast<int>(vulkan_device_) < vulkan_row_->options().size()) {
            vulkan_row_->SetOptionValueProgrammatic(vulkan_device_);
        }
    }

    UpdateVtxHle();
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
        static_cast<Settings::GraphicsPath>(path_row_->currentOptionValue()),
        GetCurrentGraphicsBackend() == Settings::RendererBackend::Vulkan);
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
            const int index =
                scaling_row_->OptionIndexForValue(static_cast<u32>(Settings::ScalingFilter::Bilinear));
            if (index >= 0) {
                scaling_row_->SetOptionIndexProgrammatic(index);
            }
        }
    }
    if (anti_aliasing_row_ != nullptr) {
        anti_aliasing_row_->setControlEnabled(!checked);
        if (checked) {
            const int index =
                anti_aliasing_row_->OptionIndexForValue(static_cast<u32>(Settings::AntiAliasing::None));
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

void ConfigureGraphics::UpdateDeviceSelection(int device) {
    if (device == -1) {
        return;
    }
    if (GetCurrentGraphicsBackend() == Settings::RendererBackend::Vulkan) {
        vulkan_device_ = static_cast<u32>(device);
    }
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

    Settings::values.vulkan_device.SetGlobal(true);
    if (Settings::IsConfiguringGlobal() || api_row_->customized()) {
        const auto backend = static_cast<Settings::RendererBackend>(api_row_->currentOptionValue());
        if (backend == Settings::RendererBackend::Vulkan) {
            Settings::values.vulkan_device.SetGlobal(Settings::IsConfiguringGlobal());
            const int device = vulkan_row_ != nullptr ? vulkan_row_->currentIndex() : 0;
            Settings::values.vulkan_device.SetValue(static_cast<u32>(std::max(0, device)));
        }
    }
}

QString ConfigureGraphics::TranslateVSyncMode(VkPresentModeKHR mode,
                                              Settings::RendererBackend backend) const {
    switch (mode) {
    case VK_PRESENT_MODE_IMMEDIATE_KHR:
        return (backend == Settings::RendererBackend::OpenGL_GLSL ||
                backend == Settings::RendererBackend::OpenGL_GLASM ||
                backend == Settings::RendererBackend::OpenGL_SPIRV)
                   ? tr("Off")
                   : QStringLiteral("Immediate (%1)").arg(tr("VSync Off"));
    case VK_PRESENT_MODE_MAILBOX_KHR:
        return QStringLiteral("Mailbox (%1)").arg(tr("Recommended"));
    case VK_PRESENT_MODE_FIFO_KHR:
        return (backend == Settings::RendererBackend::OpenGL_GLSL ||
                backend == Settings::RendererBackend::OpenGL_GLASM ||
                backend == Settings::RendererBackend::OpenGL_SPIRV)
                   ? tr("On")
                   : QStringLiteral("FIFO (%1)").arg(tr("VSync On"));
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

Settings::RendererBackend ConfigureGraphics::GetCurrentGraphicsBackend() const {
    const auto selected_backend = api_row_ != nullptr
                                     ? static_cast<Settings::RendererBackend>(
                                           api_row_->currentOptionValue())
                                     : Settings::values.renderer_backend.GetValue();

    if (selected_backend == Settings::RendererBackend::Vulkan &&
        UISettings::values.has_broken_vulkan) {
        return Settings::RendererBackend::OpenGL_GLSL;
    }
    return selected_backend;
}
