// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_system.h"

#include <array>
#include <chrono>
#include <map>
#include <utility>

#include <QQuickWidget>
#include <QUrl>
#include <QVariant>

#include "common/settings.h"
#include "core/core.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"

namespace {

constexpr std::array<u32, 7> LOCALE_BLOCKLIST{
    0b0100011100001100000,
    0b0000001101001100100,
    0b0100110100001000010,
    0b0100110100001000010,
    0b0000000000000000000,
    0b0100111100001000000,
    0b0100111100001000000,
};

bool IsValidLocale(u32 region_index, u32 language_index) {
    if (region_index >= LOCALE_BLOCKLIST.size()) {
        return false;
    }
    return ((LOCALE_BLOCKLIST.at(region_index) >> language_index) & 1) == 0;
}

QVariantList ToVariantList(const std::vector<ConfigurationShared::SettingRow*>& rows) {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(rows.size()));
    for (auto* row : rows) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(row)));
    }
    return list;
}

}

ConfigureSystem::ConfigureSystem(Core::System& system_,
                                 std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group_,
                                 const ConfigurationShared::Builder& builder, QWidget* parent)
    : QmlTab(std::move(group_), parent), system{system_} {
    setAccessibleName(tr("System"));

    if (!Settings::IsConfiguringGlobal()) {
        rtc_using_global_ = Settings::values.custom_rtc_offset.UsingGlobal() &&
                            Settings::values.custom_rtc_enabled.UsingGlobal();
    }
    rtc_offset_ = Settings::values.custom_rtc_offset.GetValue();

    Setup(builder);
    SetConfiguration();
    UpdateRtcTime();
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureSystem.qml")));
}

ConfigureSystem::~ConfigureSystem() = default;

void ConfigureSystem::Setup(const ConfigurationShared::Builder& builder) {
    std::map<u32, ConfigurationShared::SettingRow*> core_hold{};
    std::map<u32, ConfigurationShared::SettingRow*> system_hold{};

    std::vector<Settings::BasicSetting*> settings;
    const auto push = [&settings](const auto& list) {
        for (auto* setting : list) {
            settings.push_back(setting);
        }
    };
    push(Settings::values.linkage.by_category[Settings::Category::Core]);
    push(Settings::values.linkage.by_category[Settings::Category::System]);

    for (auto* setting : settings) {
        if (setting->Id() == Settings::values.use_docked_mode.Id() &&
            Settings::IsConfiguringGlobal()) {
            continue;
        }
        if (setting->Id() == Settings::values.custom_rtc_offset.Id()) {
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

        if (setting->Id() == Settings::values.region_index.Id()) {
            region_row_ = row;
            connect(row, &ConfigurationShared::SettingRow::currentIndexChanged, this,
                    &ConfigureSystem::UpdateLocaleWarning);
        }
        if (setting->Id() == Settings::values.language_index.Id()) {
            language_row_ = row;
            connect(row, &ConfigurationShared::SettingRow::currentIndexChanged, this,
                    &ConfigureSystem::UpdateLocaleWarning);
        }
        if (setting->Id() == Settings::values.custom_rtc.Id()) {
            rtc_row_ = row;
        }

        switch (setting->GetCategory()) {
        case Settings::Category::Core:
            row->SetSearchGroup(tr("Core"));
            core_hold.emplace(setting->Id(), row);
            break;
        case Settings::Category::System:
            row->SetSearchGroup(tr("System"));
            system_hold.emplace(setting->Id(), row);
            break;
        default:
            row->deleteLater();
            break;
        }
    }

    for (const auto& [id, row] : system_hold) {
        system_rows_.push_back(row);
    }
    for (const auto& [id, row] : core_hold) {
        core_rows_.push_back(row);
    }

    if (rtc_row_ != nullptr) {
        connect(rtc_row_, &ConfigurationShared::SettingRow::otherCheckedChanged, this,
                &ConfigureSystem::OnRtcEnabledChanged);
        connect(rtc_row_, &ConfigurationShared::SettingRow::dateTimeSecondsChanged, this,
                &ConfigureSystem::OnRtcDateChanged);
        if (!Settings::IsConfiguringGlobal()) {
            rtc_row_->EnableRestore();
            rtc_row_->SetRestoreHandler([this] { RestoreRtc(); });
            rtc_row_->SetCustomized(!rtc_using_global_);
        }
    }
}

void ConfigureSystem::UpdateLocaleWarning() {
    QString warning;
    if (region_row_ != nullptr && language_row_ != nullptr) {
        const auto region_index = static_cast<u32>(region_row_->currentIndex());
        const auto language_index = static_cast<u32>(language_row_->currentIndex());
        if (!IsValidLocale(region_index, language_index)) {
            warning = tr("Warning: \"%1\" is not a valid language for region \"%2\"")
                          .arg(language_row_->currentOptionText(),
                               region_row_->currentOptionText());
        }
    }
    if (locale_warning_ == warning) {
        return;
    }
    locale_warning_ = warning;
    emit localeWarningChanged();
}

void ConfigureSystem::UpdateRtcTime() {
    if (rtc_row_ == nullptr) {
        return;
    }

    const auto posix_time = std::chrono::system_clock::now().time_since_epoch();
    const s64 current_time_s =
        std::chrono::duration_cast<std::chrono::seconds>(posix_time).count();
    s64 target_time = current_time_s;
    if (rtc_row_->otherChecked()) {
        target_time += rtc_offset_;
    }
    if (target_time < 0) {
        target_time = 0;
    }

    updating_rtc_ = true;
    rtc_row_->SetDateTimeSecondsProgrammatic(target_time);
    updating_rtc_ = false;
}

void ConfigureSystem::OnRtcEnabledChanged() {
    if (updating_rtc_ || rtc_row_ == nullptr) {
        return;
    }
    if (!Settings::IsConfiguringGlobal()) {
        rtc_using_global_ = false;
    }
    UpdateRtcTime();
}

void ConfigureSystem::OnRtcDateChanged() {
    if (updating_rtc_ || rtc_row_ == nullptr || !rtc_row_->otherChecked()) {
        return;
    }
    const auto now_s = std::chrono::duration_cast<std::chrono::seconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                           .count();
    const auto selected_s = static_cast<s64>(rtc_row_->dateTimeSeconds());
    rtc_offset_ = selected_s - now_s;
    if (!Settings::IsConfiguringGlobal()) {
        rtc_using_global_ = false;
    }
}

void ConfigureSystem::RestoreRtc() {
    if (Settings::IsConfiguringGlobal() || rtc_row_ == nullptr) {
        return;
    }
    rtc_using_global_ = true;
    rtc_offset_ = Settings::values.custom_rtc_offset.GetValue(true);
    const bool global_enabled = Settings::values.custom_rtc_enabled.GetValue(true);
    updating_rtc_ = true;
    rtc_row_->setOtherChecked(global_enabled);
    updating_rtc_ = false;
    UpdateRtcTime();
}

void ConfigureSystem::SetConfiguration() {
    UpdateLocaleWarning();
}

void ConfigureSystem::ApplyConfiguration() {
    const bool powered_on = system.IsPoweredOn();
    for (const auto& func : apply_funcs) {
        func(powered_on);
    }

    if (Settings::IsConfiguringGlobal()) {
        Settings::values.custom_rtc_offset.SetValue(rtc_offset_);
    } else {
        Settings::values.custom_rtc.SetGlobal(rtc_using_global_);
        Settings::values.custom_rtc_offset.SetGlobal(rtc_using_global_);
        if (!rtc_using_global_) {
            Settings::values.custom_rtc_offset.SetValue(rtc_offset_);
        }
    }

    UpdateRtcTime();
}

QVariantList ConfigureSystem::systemRows() const {
    return ToVariantList(system_rows_);
}

QVariantList ConfigureSystem::coreRows() const {
    return ToVariantList(core_rows_);
}
