// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_graphics_advanced.h"

#include <array>
#include <unordered_map>
#include <utility>

#include <QQuickWidget>
#include <QUrl>
#include <QVariant>

#include "common/game_presets.h"
#include "common/settings.h"
#include "core/core.h"
#include "yuzu/configuration/configure_performance.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"

ConfigureGraphicsAdvanced::ConfigureGraphicsAdvanced(
    const Core::System& system_, std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
    const ConfigurationShared::Builder& builder, QWidget* parent)
    : QmlTab(std::move(group), parent), system{system_} {
    setAccessibleName(tr("Advanced"));
    Setup(builder);
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureGraphicsAdvanced.qml")));
}

ConfigureGraphicsAdvanced::~ConfigureGraphicsAdvanced() = default;

void ConfigureGraphicsAdvanced::SetConfiguration() {}

void ConfigureGraphicsAdvanced::Setup(const ConfigurationShared::Builder& builder) {
    std::unordered_map<u32, ConfigurationShared::SettingRow*> built;
    std::vector<u32> remaining_ids;

    for (auto* setting :
         Settings::values.linkage.by_category[Settings::Category::RendererAdvanced]) {
        if (ConfigureShaders::IsShaderSetting(setting->Id())) {
            continue;
        }
        if (Settings::IsGameTweak(setting->GetLabel())) {
            continue;
        }
        auto* row =
            setting->Id() == Settings::values.driver_shader_cache_size.Id()
                ? builder.BuildRow(setting, apply_funcs, View(),
                                   ConfigurationShared::RequestType::SpinBox, true, 1.0f, nullptr,
                                   tr(" GiB"))
                : builder.BuildRow(setting, apply_funcs, View());
        if (row == nullptr) {
            continue;
        }
        if (!row->Valid()) {
            row->deleteLater();
            continue;
        }
        if (setting->Id() == Settings::values.enable_compute_pipelines.Id()) {
            compute_row_ = row;
        }
        built.emplace(setting->Id(), row);
        remaining_ids.push_back(setting->Id());
    }

    const QString accuracy_group = tr("Accuracy & Synchronization");
    const std::array accuracy_order{
        Settings::values.gpu_accuracy.Id(),
        Settings::values.dma_accuracy.Id(),
        Settings::values.gpu_fence_behavior.Id(),
        Settings::values.use_reactive_flushing.Id(),
        Settings::values.sync_memory_operations.Id(),
        Settings::values.barrier_feedback_loops.Id(),
        Settings::values.enable_buffer_history.Id(),
    };
    for (const u32 id : accuracy_order) {
        ConfigurationShared::TakeSettingRow(built, id, accuracy_rows_, accuracy_group);
    }

    const QString texture_group = tr("Textures & Filtering");
    const std::array texture_order{
        Settings::values.max_anisotropy.Id(),
        Settings::values.accelerate_astc.Id(),
        Settings::values.astc_recompression.Id(),
        Settings::values.nvn_smart_bc.Id(),
    };
    for (const u32 id : texture_order) {
        ConfigurationShared::TakeSettingRow(built, id, texture_rows_, texture_group);
    }

    const QString video_group = tr("Video & Frame Pacing");
    const std::array video_order{
        Settings::values.nvdec_emulation.Id(),
        Settings::values.use_video_framerate.Id(),
        Settings::values.frame_pacing_mode.Id(),
    };
    for (const u32 id : video_order) {
        ConfigurationShared::TakeSettingRow(built, id, video_rows_, video_group);
    }

    const QString vram_group = tr("VRAM & Compatibility");
    const std::array vram_order{
        Settings::values.vram_usage_mode.Id(),
        Settings::values.vram_reserve_mib.Id(),
        Settings::values.renderer_force_max_clock.Id(),
        Settings::values.force_maxwell_vertex.Id(),
        Settings::values.enable_compute_pipelines.Id(),
    };
    for (const u32 id : vram_order) {
        ConfigurationShared::TakeSettingRow(built, id, vram_rows_, vram_group);
    }

    for (const u32 id : remaining_ids) {
        ConfigurationShared::TakeSettingRow(built, id, vram_rows_, vram_group);
    }

    if (compute_row_ != nullptr) {
        compute_row_->setVisible(false);
    }
}

void ConfigureGraphicsAdvanced::ApplyConfiguration() {
    const bool is_powered_on = system.IsPoweredOn();
    for (const auto& func : apply_funcs) {
        func(is_powered_on);
    }
}

void ConfigureGraphicsAdvanced::ExposeComputeOption() {
    if (compute_row_ != nullptr) {
        compute_row_->setVisible(true);
    }
}

QVariantList ConfigureGraphicsAdvanced::accuracyRows() const {
    return ConfigurationShared::ToVariantList(accuracy_rows_);
}

QVariantList ConfigureGraphicsAdvanced::textureRows() const {
    return ConfigurationShared::ToVariantList(texture_rows_);
}

QVariantList ConfigureGraphicsAdvanced::videoRows() const {
    return ConfigurationShared::ToVariantList(video_rows_);
}

QVariantList ConfigureGraphicsAdvanced::vramRows() const {
    return ConfigurationShared::ToVariantList(vram_rows_);
}
