// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_general.h"

#include <algorithm>
#include <utility>

#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QQuickWidget>
#include <QUrl>
#include <QVariant>
#include <QVBoxLayout>
#ifdef ENABLE_UPDATE_CHECKER
#include <QComboBox>
#include <QGroupBox>
#include "common/scm_rev.h"
#include "frontend_common/update_checker.h"
#include "yuzu/configuration/experimental_builds_panel.h"
#include "yuzu/configuration/update_settings_panel.h"
#endif
#include "common/settings.h"
#include "core/core.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"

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

void ConfigureGeneral::SetConfiguration() {
    UpdateExternalContentList();
}

void ConfigureGeneral::Setup(const ConfigurationShared::Builder& builder) {
    std::vector<Settings::BasicSetting*> settings;
    for (auto* setting : UISettings::values.linkage.by_category[Settings::Category::UiGeneral]) {
        settings.push_back(setting);
    }

#ifdef ENABLE_UPDATE_CHECKER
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
    ConfigurationShared::Widget* channel_widget{};
    ConfigurationShared::Widget* variant_widget{};
    std::vector<QWidget*> update_hold;
#endif

    for (auto* setting : settings) {
        const bool is_update_channel = setting->Id() == UISettings::values.update_channel.Id();
        const bool is_update_variant = setting->Id() == UISettings::values.update_variant.Id();
        const bool is_update_setting = is_update_channel || is_update_variant ||
                                       setting->Id() == UISettings::values.check_for_updates.Id();
#ifdef ENABLE_UPDATE_CHECKER
        if (is_update_variant && Common::g_build_release_platform[0] == '\0') {
            continue;
        }
        if (is_update_setting) {
            auto* widget = builder.BuildWidget(setting, apply_funcs);
            if (widget == nullptr) {
                continue;
            }
            if (!widget->Valid()) {
                widget->deleteLater();
                continue;
            }
            if (is_update_channel) {
                channel_widget = widget;
                widget->setToolTip(widget->toolTip() + QStringLiteral("\n\n") +
                                   tr("Installed version: %1")
                                       .arg(QString::fromStdString(Common::BuildDisplayName())));
            } else if (is_update_variant) {
                variant_widget = widget;
            }
            update_hold.push_back(widget);
            continue;
        }
#else
        if (is_update_setting) {
            continue;
        }
#endif
        auto* row = builder.BuildRow(setting, apply_funcs, View());
        if (row == nullptr) {
            continue;
        }
        if (!row->Valid()) {
            row->deleteLater();
            continue;
        }
        row->SetSearchGroup(tr("General"));
        row_list.push_back(row);
    }

    std::sort(row_list.begin(), row_list.end(),
              [](ConfigurationShared::SettingRow* lhs, ConfigurationShared::SettingRow* rhs) {
                  return lhs->Setting()->Id() < rhs->Setting()->Id();
              });

#ifdef ENABLE_UPDATE_CHECKER
    updates_page = std::make_unique<QWidget>();
    auto* const updates_layout = new QVBoxLayout(updates_page.get());
    auto* const updates_group = new QGroupBox(tr("Updates"), updates_page.get());
    auto* const updates_group_layout = new QVBoxLayout(updates_group);
    for (QWidget* widget : update_hold) {
        updates_group_layout->addWidget(widget);
    }
    const auto choice = [channel_widget, variant_widget] {
        const auto selected = [](ConfigurationShared::Widget* widget, auto fallback) {
            using Enum = decltype(fallback);
            return widget && widget->combobox && widget->combobox->currentIndex() >= 0
                       ? static_cast<Enum>(widget->combobox->currentData().toUInt())
                       : fallback;
        };
        return UpdateSettingsPanel::Choice{
            selected(channel_widget, UISettings::values.update_channel.GetValue()),
            selected(variant_widget, UISettings::values.update_variant.GetValue())};
    };
    updates_group_layout->addWidget(new UpdateSettingsPanel(choice, updates_group));
    updates_layout->addWidget(updates_group);
    auto* const experimental = new ExperimentalBuildsPanel(updates_page.get());
    connect(experimental, &ExperimentalBuildsPanel::OpenVersionManagerRequested, this,
            &ConfigureGeneral::OpenVersionManagerRequested);
    connect(experimental, &ExperimentalBuildsPanel::LaunchRequested, this,
            &ConfigureGeneral::LaunchExperimentalBuildRequested);
    updates_layout->addWidget(experimental);
    updates_layout->addStretch();
    updates_page->setAccessibleName(tr("Updates"));
#endif
}

QWidget* ConfigureGeneral::UpdatesPage() const {
    return updates_page.get();
}

void ConfigureGeneral::SetResetCallback(std::function<void()> callback) {
    reset_callback = std::move(callback);
}

void ConfigureGeneral::ResetDefaults() {
    const auto answer = QMessageBox::question(
        this, tr("Eglantine"),
        tr("This reset all settings and remove all per-game configurations. This will not delete "
           "game directories, profiles, or input profiles. Proceed?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer == QMessageBox::No) {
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
    const auto previous_channel = UISettings::values.update_channel.GetValue();
    for (const auto& func : apply_funcs) {
        func(powered_on);
    }
    if (UISettings::values.update_channel.GetValue() != previous_channel) {
        UISettings::values.skipped_update.SetValue({});
    }

    std::vector<std::string> new_dirs;
    new_dirs.reserve(static_cast<size_t>(external_directories_.size()));
    for (const QString& dir : external_directories_) {
        new_dirs.push_back(dir.toStdString());
    }
    if (new_dirs != Settings::values.external_content_dirs) {
        Settings::values.external_content_dirs = std::move(new_dirs);
        emit ExternalContentDirsChanged();
    }
}

void ConfigureGeneral::UpdateExternalContentList() {
    QStringList dirs;
    dirs.reserve(static_cast<qsizetype>(Settings::values.external_content_dirs.size()));
    for (const auto& dir : Settings::values.external_content_dirs) {
        dirs.push_back(QString::fromStdString(dir));
    }
    if (dirs == external_directories_) {
        return;
    }
    external_directories_ = std::move(dirs);
    emit externalDirectoriesChanged();
}

void ConfigureGeneral::addExternalContentDirectory() {
    const QString dir_path = QFileDialog::getExistingDirectory(
        this, tr("Select External Content Directory..."), QString());
    if (dir_path.isEmpty()) {
        return;
    }
    QString normalized_path = QDir::toNativeSeparators(dir_path);
    if (!normalized_path.endsWith(QDir::separator())) {
        normalized_path.append(QDir::separator());
    }
    if (external_directories_.contains(normalized_path)) {
        QMessageBox::information(this, tr("Directory Already Added"),
                                 tr("This directory is already in the list."));
        return;
    }
    external_directories_.append(normalized_path);
    emit externalDirectoriesChanged();
}

void ConfigureGeneral::removeExternalContentDirectory(int index) {
    if (index < 0 || index >= external_directories_.size()) {
        return;
    }
    external_directories_.removeAt(index);
    emit externalDirectoriesChanged();
}

void ConfigureGeneral::resetDefaults() {
    ResetDefaults();
}

QVariantList ConfigureGeneral::rows() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(row_list.size()));
    for (auto* row : row_list) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(row)));
    }
    return list;
}

bool ConfigureGeneral::canReset() const {
    return Settings::IsConfiguringGlobal();
}
