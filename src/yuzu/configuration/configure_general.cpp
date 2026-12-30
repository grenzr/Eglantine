// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_general.h"

#include <array>
#include <unordered_map>
#include <utility>

#include <QQuickWidget>
#include <QUrl>
#include <QVariant>
#ifdef ENABLE_UPDATE_CHECKER
#include "yuzu/configuration/configure_updates.h"
#endif
#include "common/settings.h"
#include "core/core.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"
#include "yuzu/util/qml_message_box.h"

ConfigureGeneral::ConfigureGeneral(const Core::System& system_,
                                   std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
                                   const ConfigurationShared::Builder& builder, QWidget* parent)
    : QmlTab(std::move(group), parent), system{system_} {
    setAccessibleName(tr("General"));
    Setup(builder);
    SetConfiguration();
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureGeneral.qml")));
}

ConfigureGeneral::~ConfigureGeneral() = default;

void ConfigureGeneral::SetConfiguration() {}

void ConfigureGeneral::Setup(const ConfigurationShared::Builder& builder) {
    std::unordered_map<u32, ConfigurationShared::SettingRow*> built;
    std::vector<u32> remaining_ids;

    for (auto* setting : UISettings::values.linkage.by_category[Settings::Category::UiGeneral]) {
        if (setting->Id() == UISettings::values.update_channel.Id() ||
            setting->Id() == UISettings::values.update_variant.Id() ||
            setting->Id() == UISettings::values.check_for_updates.Id() ||
            setting->Id() == UISettings::values.custom_window_decoration.Id()) {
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
        built.emplace(setting->Id(), row);
        remaining_ids.push_back(setting->Id());
    }

    const QString behavior_group = tr("Behavior & Startup");
    const std::array behavior_order{
        UISettings::values.confirm_before_stopping.Id(),
        UISettings::values.pause_when_in_background.Id(),
        UISettings::values.hide_mouse.Id(),
        UISettings::values.select_user_on_boot.Id(),
        UISettings::values.start_in_home_menu.Id(),
        UISettings::values.quickstart_completed.Id(),
    };
    for (const u32 id : behavior_order) {
        ConfigurationShared::TakeSettingRow(built, id, behavior_rows_, behavior_group);
    }

    const QString platform_group = tr("Platform & Migration");
    ConfigurationShared::TakeSettingRow(built, UISettings::values.enable_gamemode.Id(), platform_rows_, platform_group);
#ifdef __unix__
    ConfigurationShared::TakeSettingRow(built, UISettings::values.gui_force_x11.Id(), platform_rows_, platform_group);
#endif
    ConfigurationShared::TakeSettingRow(built, UISettings::values.check_legacy_paths.Id(), platform_rows_, platform_group);

    for (const u32 id : remaining_ids) {
        ConfigurationShared::TakeSettingRow(built, id, behavior_rows_, behavior_group);
    }

    if (canReset()) {
        AddSearchItem(tr("Reset All Settings"), tr("Reset"),
                      tr("Reset all global and per-game settings back to defaults."));
    }

#ifdef ENABLE_UPDATE_CHECKER
    updates_page = std::make_unique<ConfigureUpdates>(system, builder);
    connect(updates_page.get(), &ConfigureUpdates::OpenVersionManagerRequested, this,
            &ConfigureGeneral::OpenVersionManagerRequested);
    connect(updates_page.get(), &ConfigureUpdates::LaunchExperimentalBuildRequested, this,
            &ConfigureGeneral::LaunchExperimentalBuildRequested);
#endif
}

QWidget* ConfigureGeneral::UpdatesPage() const {
#ifdef ENABLE_UPDATE_CHECKER
    return updates_page.get();
#else
    return nullptr;
#endif
}

void ConfigureGeneral::SetResetCallback(std::function<void()> callback) {
    reset_callback = std::move(callback);
}

void ConfigureGeneral::ResetDefaults() {
    const auto answer = QmlMessageBox::question(
        this, tr("Eglantine"),
        tr("This reset all settings and remove all per-game configurations. This will not delete "
           "game directories, profiles, or input profiles. Proceed?"),
        QmlMessageBox::Yes | QmlMessageBox::No, QmlMessageBox::No);
    if (answer == QmlMessageBox::No) {
        return;
    }
    UISettings::values.reset_to_defaults = true;
    UISettings::values.is_game_list_reload_pending.exchange(true);
    if (reset_callback) {
        reset_callback();
    }
}

void ConfigureGeneral::ApplyConfiguration() {
    const bool powered_on = system.IsPoweredOn();
    for (const auto& func : apply_funcs) {
        func(powered_on);
    }
#ifdef ENABLE_UPDATE_CHECKER
    updates_page->ApplyConfiguration();
#endif
}

void ConfigureGeneral::resetDefaults() {
    ResetDefaults();
}

QVariantList ConfigureGeneral::behaviorRows() const {
    return ConfigurationShared::ToVariantList(behavior_rows_);
}

QVariantList ConfigureGeneral::platformRows() const {
    return ConfigurationShared::ToVariantList(platform_rows_);
}

bool ConfigureGeneral::canReset() const {
    return Settings::IsConfiguringGlobal();
}
