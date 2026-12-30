// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_cpu.h"

#include <utility>

#include <QQuickWidget>
#include <QUrl>
#include <QVariant>

#include "common/settings.h"
#include "core/core.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"

ConfigureCpu::ConfigureCpu(const Core::System& system_,
                           std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
                           const ConfigurationShared::Builder& builder, QWidget* parent)
    : QmlTab(std::move(group), parent), system{system_} {
    setAccessibleName(tr("CPU & Memory"));
    Setup(builder);
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureCpu.qml")));
}

ConfigureCpu::~ConfigureCpu() = default;

void ConfigureCpu::SetConfiguration() {}

void ConfigureCpu::Setup(const ConfigurationShared::Builder& builder) {
    const auto add_row = [&](Settings::BasicSetting* setting,
                             std::vector<ConfigurationShared::SettingRow*>& dest,
                             const QString& group) {
        auto* row = builder.BuildRow(setting, apply_funcs, View());
        if (row == nullptr) {
            return;
        }
        if (!row->Valid()) {
            row->deleteLater();
            return;
        }
        row->SetSearchGroup(group);
        dest.push_back(row);
    };

    const QString cpu_group = tr("CPU");
#if defined(HAS_NCE) || defined(HAS_SCARLETNX)
    add_row(&Settings::values.cpu_backend, cpu_rows_, cpu_group);
#endif
#ifdef HAS_SCARLETNX
    add_row(&Settings::values.scarletnx_aot, cpu_rows_, cpu_group);
#endif
    add_row(&Settings::values.prefer_3d_vcache, cpu_rows_, cpu_group);
    add_row(&Settings::values.cpu_clock, cpu_rows_, cpu_group);

    const QString memory_group = tr("Clocks & Memory");
    add_row(&Settings::values.gpu_clock, memory_rows_, memory_group);
    add_row(&Settings::values.memory_layout_mode, memory_rows_, memory_group);
    for (auto* const setting :
         Settings::values.linkage.by_category[Settings::Category::RendererMemory]) {
        add_row(setting, memory_rows_, memory_group);
    }
}

void ConfigureCpu::ApplyConfiguration() {
    const bool is_powered_on = system.IsPoweredOn();
    for (const auto& apply_func : apply_funcs) {
        apply_func(is_powered_on);
    }
}

QVariantList ConfigureCpu::cpuRows() const {
    return ConfigurationShared::ToVariantList(cpu_rows_);
}

QVariantList ConfigureCpu::memoryRows() const {
    return ConfigurationShared::ToVariantList(memory_rows_);
}
