// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_graphics_extensions.h"

#include <array>
#include <unordered_map>
#include <utility>

#include <QQuickWidget>
#include <QUrl>
#include <QVariant>

#include "common/settings.h"
#include "core/core.h"
#include "yuzu/configuration/configure_performance.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"

ConfigureGraphicsExtensions::ConfigureGraphicsExtensions(
    const Core::System& system_, std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
    const ConfigurationShared::Builder& builder, QWidget* parent)
    : QmlTab(std::move(group), parent), system{system_} {
    setAccessibleName(tr("Hacks & Extensions"));
    Setup(builder);
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureGraphicsExtensions.qml")));
}

ConfigureGraphicsExtensions::~ConfigureGraphicsExtensions() = default;

void ConfigureGraphicsExtensions::SetConfiguration() {}

void ConfigureGraphicsExtensions::Setup(const ConfigurationShared::Builder& builder) {
    std::unordered_map<u32, ConfigurationShared::SettingRow*> ext_built;
    std::vector<u32> ext_ids;

    for (auto* setting :
         Settings::values.linkage.by_category[Settings::Category::RendererExtensions]) {
        auto* row = [&]() {
            if (setting->Id() == Settings::values.sample_shading.Id()) {
                return builder.BuildRow(
                    setting, apply_funcs, View(), ConfigurationShared::RequestType::Slider, true,
                    1.0f, nullptr, tr("%", "Sample Shading percentage (e.g. 50%)"));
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
#ifdef __APPLE__
        if (setting->Id() == Settings::values.dyna_state.Id()) {
            row->setEnabled(false);
            row->SetToolTipText(tr("Extended Dynamic State is disabled on macOS due to MoltenVK "
                                   "compatibility issues that cause black screens."));
        }
#endif
        ext_built.emplace(setting->Id(), row);
        ext_ids.push_back(setting->Id());
    }

    const auto take_from = [](auto& map, u32 id,
                              std::vector<ConfigurationShared::SettingRow*>& dest,
                              const QString& group) {
        const auto it = map.find(id);
        if (it == map.end()) {
            return static_cast<ConfigurationShared::SettingRow*>(nullptr);
        }
        auto* row = it->second;
        row->SetSearchGroup(group);
        dest.push_back(row);
        map.erase(it);
        return row;
    };

    const QString ext_group = tr("Vulkan Extensions");
    const std::array ext_order{
        Settings::values.dyna_state.Id(),
        Settings::values.vertex_input_dynamic_state.Id(),
        Settings::values.sample_shading.Id(),
    };
    for (const u32 id : ext_order) {
        take_from(ext_built, id, extension_rows, ext_group);
    }
    for (const u32 id : ext_ids) {
        take_from(ext_built, id, extension_rows, ext_group);
    }

    std::unordered_map<u32, ConfigurationShared::SettingRow*> hack_built;
    std::vector<u32> hack_ids;

    for (auto* setting :
         Settings::values.linkage.by_category[Settings::Category::RendererHacks]) {
        if (ConfigureShaders::IsShaderSetting(setting->Id())) {
            continue;
        }
        auto* row = builder.BuildRow(setting, apply_funcs, View());
        if (row == nullptr) {
            continue;
        }
        if (!row->Valid()) {
            row->deleteLater();
            continue;
        }
        hack_built.emplace(setting->Id(), row);
        hack_ids.push_back(setting->Id());
    }

    const QString unswizzle_group = tr("GPU Unswizzle");
    unswizzle_enabled_row_ = take_from(hack_built, Settings::values.gpu_unswizzle_enabled.Id(),
                                       unswizzle_rows, unswizzle_group);
    unswizzle_sub_rows_[0] = take_from(hack_built, Settings::values.gpu_unswizzle_texture_size.Id(),
                                       unswizzle_rows, unswizzle_group);
    unswizzle_sub_rows_[1] = take_from(hack_built, Settings::values.gpu_unswizzle_stream_size.Id(),
                                       unswizzle_rows, unswizzle_group);
    unswizzle_sub_rows_[2] = take_from(hack_built, Settings::values.gpu_unswizzle_chunk_size.Id(),
                                       unswizzle_rows, unswizzle_group);

    if (unswizzle_enabled_row_ != nullptr) {
        connect(unswizzle_enabled_row_, &ConfigurationShared::SettingRow::checkedChanged, this,
                &ConfigureGraphicsExtensions::UpdateUnswizzleControls);
        UpdateUnswizzleControls();
    }

    const QString hacks_group = tr("Hacks");
    const std::array hack_order{
        Settings::values.skip_cpu_inner_invalidation.Id(),
        Settings::values.async_presentation.Id(),
        Settings::values.fix_bloom_effects.Id(),
    };
    for (const u32 id : hack_order) {
        take_from(hack_built, id, hack_rows, hacks_group);
    }
    for (const u32 id : hack_ids) {
        take_from(hack_built, id, hack_rows, hacks_group);
    }
}

void ConfigureGraphicsExtensions::UpdateUnswizzleControls() {
    if (unswizzle_enabled_row_ == nullptr) {
        return;
    }
    const bool enabled = unswizzle_enabled_row_->checked();
    for (auto* row : unswizzle_sub_rows_) {
        if (row != nullptr) {
            row->setControlEnabled(enabled);
        }
    }
}

void ConfigureGraphicsExtensions::ApplyConfiguration() {
    const bool is_powered_on = system.IsPoweredOn();
    for (const auto& func : apply_funcs) {
        func(is_powered_on);
    }
}

QVariantList ConfigureGraphicsExtensions::extensionRows() const {
    return ConfigurationShared::ToVariantList(extension_rows);
}

QVariantList ConfigureGraphicsExtensions::unswizzleRows() const {
    return ConfigurationShared::ToVariantList(unswizzle_rows);
}

QVariantList ConfigureGraphicsExtensions::hackRows() const {
    return ConfigurationShared::ToVariantList(hack_rows);
}
