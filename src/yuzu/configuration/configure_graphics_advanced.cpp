// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_graphics_advanced.h"

#include <algorithm>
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
    for (auto* setting :
         Settings::values.linkage.by_category[Settings::Category::RendererAdvanced]) {
        if (Settings::IsConfiguringGlobal() &&
            ConfigureShaders::IsShaderSetting(setting->Id())) {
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
        row->SetSearchGroup(tr("Advanced Graphics Settings"));
        row_list.push_back(row);
        if (setting->Id() == Settings::values.enable_compute_pipelines.Id()) {
            compute_row_ = row;
        }
        if (setting->Id() == Settings::values.mesh_shader_mode.Id()) {
            mesh_shader_mode = row;
        }
    }

    std::sort(row_list.begin(), row_list.end(),
              [](ConfigurationShared::SettingRow* lhs, ConfigurationShared::SettingRow* rhs) {
                  return lhs->Setting()->Id() < rhs->Setting()->Id();
              });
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

void ConfigureGraphicsAdvanced::SetUpMeshShaderMode(
    const std::vector<VkDeviceInfo::Record>& records) {
    ConfigureShaders::SetUpMeshShaderMode(mesh_shader_mode, records, apply_funcs);
}

void ConfigureGraphicsAdvanced::ExposeComputeOption() {
    if (compute_row_ != nullptr) {
        compute_row_->setVisible(true);
    }
}

QVariantList ConfigureGraphicsAdvanced::rows() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(row_list.size()));
    for (auto* row : row_list) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(row)));
    }
    return list;
}
