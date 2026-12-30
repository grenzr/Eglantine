// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/configuration/configure_updates.h"

#include <QQuickWidget>
#include <QUrl>

#include "common/scm_rev.h"
#include "common/settings.h"
#include "core/core.h"
#include "frontend_common/update_checker.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/configuration/experimental_builds_panel.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"
#include "yuzu/configuration/update_settings_panel.h"

ConfigureUpdates::ConfigureUpdates(const Core::System& system_,
                                   const ConfigurationShared::Builder& builder, QWidget* parent)
    : QmlTab(nullptr, parent), system{system_} {
    setAccessibleName(tr("Updates"));

    auto& channel = UISettings::values.update_channel;
    if (channel.GetValue() == Settings::UpdateChannel::Unset ||
        channel.GetValue() == Settings::UpdateChannel::ReleaseCandidate) {
        channel.SetValue(UpdateChecker::BuildChannel() == UpdateChecker::Channel::Daily
                             ? Settings::UpdateChannel::Daily
                             : Settings::UpdateChannel::Stable);
    }
    if (UISettings::values.update_variant.GetValue() == Settings::UpdateVariant::Auto) {
        UISettings::values.update_variant.SetValue(UpdateChecker::ThisBuildVariant());
    }

    for (auto* setting : UISettings::values.linkage.by_category[Settings::Category::UiGeneral]) {
        const bool is_channel = setting->Id() == UISettings::values.update_channel.Id();
        const bool is_variant = setting->Id() == UISettings::values.update_variant.Id();
        const bool is_check = setting->Id() == UISettings::values.check_for_updates.Id();
        if (!is_channel && !is_variant && !is_check) {
            continue;
        }
        if (is_variant && Common::g_build_release_platform[0] == '\0') {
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
        row->SetSearchGroup(tr("Updates"));
        if (is_channel) {
            channel_row = row;
            row->AppendToolTip(QStringLiteral("\n\n") +
                               tr("Installed version: %1")
                                   .arg(QString::fromStdString(Common::BuildDisplayName())));
        } else if (is_variant) {
            variant_row = row;
        }
        row_list.push_back(row);
    }

    update_panel = new UpdateSettingsPanel(
        [this] {
            const auto selected = [](ConfigurationShared::SettingRow* row, auto fallback) {
                using Enum = decltype(fallback);
                return row && row->currentIndex() >= 0
                           ? static_cast<Enum>(row->currentOptionValue())
                           : fallback;
            };
            return UpdateSettingsPanel::Choice{
                selected(channel_row, UISettings::values.update_channel.GetValue()),
                selected(variant_row, UISettings::values.update_variant.GetValue())};
        },
        this);

    experimental_panel = new ExperimentalBuildsPanel(this);
    connect(experimental_panel, &ExperimentalBuildsPanel::OpenVersionManagerRequested, this,
            &ConfigureUpdates::OpenVersionManagerRequested);
    connect(experimental_panel, &ExperimentalBuildsPanel::LaunchRequested, this,
            &ConfigureUpdates::LaunchExperimentalBuildRequested);

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureUpdates.qml")));
}

ConfigureUpdates::~ConfigureUpdates() = default;

void ConfigureUpdates::ApplyConfiguration() {
    const bool powered_on = system.IsPoweredOn();
    const auto previous_channel = UISettings::values.update_channel.GetValue();
    for (const auto& func : apply_funcs) {
        func(powered_on);
    }
    if (UISettings::values.update_channel.GetValue() != previous_channel) {
        UISettings::values.skipped_update.SetValue({});
    }
}

void ConfigureUpdates::SetConfiguration() {}

QVariantList ConfigureUpdates::rows() const {
    return ConfigurationShared::ToVariantList(row_list);
}

QObject* ConfigureUpdates::updates() const {
    return update_panel;
}

QObject* ConfigureUpdates::experimental() const {
    return experimental_panel;
}
