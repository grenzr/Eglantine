// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_graphics_extensions.h"

#include <algorithm>
#include <utility>

#include <QQuickWidget>
#include <QUrl>
#include <QVariant>

#include "common/settings.h"
#include "core/core.h"
#include "yuzu/configuration/configure_performance.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"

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

ConfigureGraphicsExtensions::ConfigureGraphicsExtensions(
    const Core::System& system_, std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
    const ConfigurationShared::Builder& builder, QWidget* parent)
    : QmlTab(std::move(group), parent), system{system_} {
    setAccessibleName(tr("Extras"));
    Setup(builder);
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureGraphicsExtensions.qml")));
}

ConfigureGraphicsExtensions::~ConfigureGraphicsExtensions() = default;

void ConfigureGraphicsExtensions::SetConfiguration() {}

void ConfigureGraphicsExtensions::Setup(const ConfigurationShared::Builder& builder) {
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
        row->SetSearchGroup(tr("Vulkan Extensions"));
        extension_rows.push_back(row);
#ifdef __APPLE__
        if (setting->Id() == Settings::values.dyna_state.Id()) {
            row->setEnabled(false);
            row->SetToolTipText(tr("Extended Dynamic State is disabled on macOS due to MoltenVK "
                                   "compatibility issues that cause black screens."));
        }
#endif
    }
    std::sort(extension_rows.begin(), extension_rows.end(),
              [](ConfigurationShared::SettingRow* lhs, ConfigurationShared::SettingRow* rhs) {
                  return lhs->Setting()->Id() < rhs->Setting()->Id();
              });

    for (auto* setting :
         Settings::values.linkage.by_category[Settings::Category::RendererHacks]) {
        if (Settings::IsConfiguringGlobal() &&
            ConfigureShaders::IsShaderSetting(setting->Id())) {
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
        row->SetSearchGroup(tr("Hacks"));
        hack_rows.push_back(row);
    }
    std::sort(hack_rows.begin(), hack_rows.end(),
              [](ConfigurationShared::SettingRow* lhs, ConfigurationShared::SettingRow* rhs) {
                  return lhs->Setting()->Id() < rhs->Setting()->Id();
              });
}

void ConfigureGraphicsExtensions::ApplyConfiguration() {
    const bool is_powered_on = system.IsPoweredOn();
    for (const auto& func : apply_funcs) {
        func(is_powered_on);
    }
}

QVariantList ConfigureGraphicsExtensions::extensionRows() const {
    return ToVariantList(extension_rows);
}

QVariantList ConfigureGraphicsExtensions::hackRows() const {
    return ToVariantList(hack_rows);
}
