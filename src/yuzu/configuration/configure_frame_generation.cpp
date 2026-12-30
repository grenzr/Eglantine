// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/configuration/configure_frame_generation.h"

#include <algorithm>
#include <array>
#include <utility>

#include <QQuickWidget>
#include <QUrl>
#include <QVariant>

#include "common/settings.h"
#include "core/core.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"

namespace {

std::array<u32, 7> DependentSettings() {
    return {Settings::values.frame_gen_type.Id(),
            Settings::values.frame_gen_multiplier.Id(),
            Settings::values.frame_gen_target_rate.Id(),
            Settings::values.frame_gen_flow_scale_auto.Id(),
            Settings::values.frame_gen_flow_scale.Id(),
            Settings::values.frame_gen_queue_target.Id(),
            Settings::values.frame_gen_dump_flow.Id()};
}

}

ConfigureFrameGeneration::ConfigureFrameGeneration(
    const Core::System& system_, std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
    const ConfigurationShared::Builder& builder, QWidget* parent)
    : QmlTab(std::move(group), parent), system{system_} {
    setAccessibleName(tr("Frame Generation"));

    for (auto* setting : Settings::values.linkage.by_category[Settings::Category::Renderer]) {
        if (!IsFrameGenerationSetting(setting->Id())) {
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
        row->SetSearchGroup(tr("Frame Generation"));
        row_list.push_back(row);
    }
    std::sort(row_list.begin(), row_list.end(),
              [](ConfigurationShared::SettingRow* lhs, ConfigurationShared::SettingRow* rhs) {
                  return lhs->Setting()->Id() < rhs->Setting()->Id();
              });

    ConfigurationShared::SettingRow* enabled = nullptr;
    ConfigurationShared::SettingRow* auto_flow = nullptr;
    ConfigurationShared::SettingRow* flow_scale = nullptr;
    for (auto* row : row_list) {
        const u32 id = row->Setting()->Id();
        if (id == Settings::values.frame_gen.Id()) {
            enabled = row;
        } else if (id == Settings::values.frame_gen_flow_scale_auto.Id()) {
            auto_flow = row;
        } else if (id == Settings::values.frame_gen_flow_scale.Id()) {
            flow_scale = row;
        }
    }
    const auto update_dependents = [this, enabled, auto_flow, flow_scale]() {
        const bool active = enabled != nullptr && enabled->checked();
        for (u32 id : DependentSettings()) {
            for (auto* row : row_list) {
                if (row->Setting()->Id() == id) {
                    row->setVisible(active);
                }
            }
        }
        if (flow_scale != nullptr && auto_flow != nullptr) {
            flow_scale->setControlEnabled(active && !auto_flow->checked());
        }
    };
    if (enabled != nullptr) {
        update_dependents();
        connect(enabled, &ConfigurationShared::SettingRow::checkedChanged, this,
                update_dependents);
    }
    if (auto_flow != nullptr) {
        connect(auto_flow, &ConfigurationShared::SettingRow::checkedChanged, this,
                update_dependents);
    }

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureFrameGeneration.qml")));
}

ConfigureFrameGeneration::~ConfigureFrameGeneration() = default;

bool ConfigureFrameGeneration::IsFrameGenerationSetting(u32 id) {
    if (id == Settings::values.frame_gen.Id()) {
        return true;
    }
    for (const u32 dependent : DependentSettings()) {
        if (id == dependent) {
            return true;
        }
    }
    return false;
}

void ConfigureFrameGeneration::ApplyConfiguration() {
    const bool is_powered_on = system.IsPoweredOn();
    for (const auto& func : apply_funcs) {
        func(is_powered_on);
    }
}

void ConfigureFrameGeneration::SetConfiguration() {}

QVariantList ConfigureFrameGeneration::rows() const {
    return ConfigurationShared::ToVariantList(row_list);
}
