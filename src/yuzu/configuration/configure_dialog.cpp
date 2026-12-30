// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <memory>
#include <utility>
#include <array>
#include <span>
#include <QKeyEvent>
#include <QPalette>
#include <QQuickWidget>
#include <QResizeEvent>
#include <QScreen>
#include <QUrl>
#include "common/logging.h"
#include "common/settings.h"
#include "common/settings_enums.h"
#include "core/core.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/util/vk.h"
#include "yuzu/configuration/configure_applets.h"
#include "yuzu/configuration/configure_audio.h"
#include "yuzu/configuration/configure_cpu.h"
#include "yuzu/configuration/configure_debug_tab.h"
#include "yuzu/configuration/configure_dialog.h"
#include "yuzu/configuration/configure_filesystem.h"
#include "yuzu/configuration/configure_general.h"
#include "yuzu/configuration/configure_frame_generation.h"
#include "yuzu/configuration/configure_graphics.h"
#include "yuzu/configuration/configure_graphics_advanced.h"
#include "yuzu/configuration/configure_graphics_extensions.h"
#include "yuzu/configuration/configure_hotkeys.h"
#include "yuzu/configuration/configure_input.h"
#include "yuzu/configuration/configure_input_player.h"
#include "yuzu/configuration/configure_network.h"
#include "yuzu/configuration/configure_performance.h"
#include "yuzu/configuration/configure_profile_manager.h"
#include "yuzu/configuration/configure_search.h"
#include "yuzu/configuration/qml_tab.h"
#include "yuzu/configuration/settings_frame.h"
#include "yuzu/configuration/configure_system.h"
#include "yuzu/configuration/configure_ui.h"
#include "yuzu/configuration/configure_web.h"
#include "yuzu/hotkeys.h"

namespace SettingsPages {

#include "yuzu/configuration/settings_pages.inc"

}

using namespace SettingsPages;

ConfigureDialog::ConfigureDialog(QWidget* parent, HotkeyRegistry& registry_,
                                 InputCommon::InputSubsystem* input_subsystem,
                                 std::vector<VkDeviceInfo::Record>& vk_device_records,
                                 Core::System& system_, bool enable_web_config)
    : QDialog(parent), registry(registry_),
      system{system_},
      builder{std::make_unique<ConfigurationShared::Builder>(this, !system_.IsPoweredOn())},
      applets_tab{std::make_unique<ConfigureApplets>(system_, nullptr, *builder, this)},
      audio_tab{std::make_unique<ConfigureAudio>(system_, nullptr, *builder, this)},
      cpu_tab{std::make_unique<ConfigureCpu>(system_, nullptr, *builder, this)},
      debug_tab_tab{std::make_unique<ConfigureDebugTab>(system_, this)},
      filesystem_tab{std::make_unique<ConfigureFilesystem>(this)},
      general_tab{std::make_unique<ConfigureGeneral>(system_, nullptr, *builder, this)},
      graphics_advanced_tab{
          std::make_unique<ConfigureGraphicsAdvanced>(system_, nullptr, *builder, this)},
      graphics_extensions_tab{
          std::make_unique<ConfigureGraphicsExtensions>(system_, nullptr, *builder, this)},
      frame_gen_tab{std::make_unique<ConfigureFrameGeneration>(system_, nullptr, *builder, this)},
      ui_tab{std::make_unique<ConfigureUi>(system_, this)},
      graphics_tab{std::make_unique<ConfigureGraphics>(
          system_, vk_device_records, [&]() { graphics_advanced_tab->ExposeComputeOption(); },
          [this](Settings::AspectRatio ratio, Settings::ResolutionSetup setup) {
              ui_tab->UpdateScreenshotInfo(ratio, setup);
          },
          nullptr, *builder, this)},
      hotkeys_tab{std::make_unique<ConfigureHotkeys>(system_.HIDCore(), this)},
      input_tab{std::make_unique<ConfigureInput>(system_, this)},
      network_tab{std::make_unique<ConfigureNetwork>(system_, this)},
      performance_state{std::make_unique<Performance::State>()},
      performance_gpu_tab{
          std::make_unique<ConfigureGpu>(*performance_state, vk_device_records, this)},
      performance_shaders_tab{std::make_unique<ConfigureShaders>(
          system_, nullptr, *builder, vk_device_records, this)},
      profile_tab{std::make_unique<ConfigureProfileManager>(system_, this)},
      system_tab{std::make_unique<ConfigureSystem>(system_, nullptr, *builder, this)},
      web_tab{std::make_unique<ConfigureWeb>(this)} {
    Settings::SetConfiguringGlobal(true);

    input_tab->hide();

    web_tab->SetWebServiceConfigEnabled(enable_web_config);
    hotkeys_tab->Populate(registry);
    input_tab->setHotkeys(hotkeys_tab.get());

    input_tab->Initialize(input_subsystem);

    general_tab->SetResetCallback([&] { this->close(); });

    search = std::make_unique<SettingsSearch>(this);
    frame = new ConfigurationShared::SettingsFrame(
        this, nullptr, search.get(), profile_tab->SidebarSource(),
        profile_tab.get());
    connect(frame, &ConfigurationShared::SettingsFrame::applyRequested, this,
            &ConfigureDialog::HandleApplyButtonClicked);
    connect(frame, &ConfigurationShared::SettingsFrame::pageHovered, this,
            &ConfigurationShared::QmlTab::PreparePage);
    search->Attach(frame);

    SetConfiguration();
    PopulateSelectionList();
    frame->TrackDraftObject(ui_tab.get(), true);
    frame->TrackDraftObject(filesystem_tab.get(), true);
    frame->TrackDraftObject(input_tab.get(), true);
    for (auto* action : hotkeys_tab->findChildren<HotkeyAction*>()) {
        frame->TrackDraftObject(action, true);
    }
    frame->TrackDraftObject(web_tab.get(), true);
    frame->TrackDraftObject(network_tab.get(), true);
    frame->TrackDraftObject(debug_tab_tab.get(), true);
    frame->TrackDraftObject(debug_tab_tab->McpPage(), true);
    frame->SaveDraftBaseline();
    applied_settings = CaptureState();

    connect(ui_tab.get(), &ConfigureUi::LanguageChanged, this, &ConfigureDialog::OnLanguageChanged);
    connect(filesystem_tab.get(), &ConfigureFilesystem::ExternalContentDirsChanged, this,
            &ConfigureDialog::ExternalContentDirsChanged);
    connect(general_tab.get(), &ConfigureGeneral::OpenVersionManagerRequested, this, [this] {
        emit OpenVersionManagerRequested();
        accept();
    });
    connect(general_tab.get(), &ConfigureGeneral::LaunchExperimentalBuildRequested, this,
            [this](const QString& install_dir) {
                emit LaunchExperimentalBuildRequested(install_dir);
                accept();
            });

    setWindowTitle(tr("Eglantine Configuration"));
    frame->Select(0, 0);
    const QSize available = screen()->availableGeometry().size() - QSize{48, 64};
    resize(QSize{ConfigurationShared::SettingsFrame::DefaultWidth, 860}.boundedTo(available));
}

ConfigureDialog::~ConfigureDialog() {
    delete frame;
    frame = nullptr;
}

void ConfigureDialog::SetConfiguration() {}

void ConfigureDialog::ApplyConfiguration() {
    general_tab->ApplyConfiguration();
    ui_tab->ApplyConfiguration();
    system_tab->ApplyConfiguration();
    profile_tab->ApplyConfiguration();
    filesystem_tab->ApplyConfiguration();
    input_tab->ApplyConfiguration();
    hotkeys_tab->ApplyConfiguration(registry);
    cpu_tab->ApplyConfiguration();
    graphics_tab->ApplyConfiguration();
    graphics_advanced_tab->ApplyConfiguration();
    graphics_extensions_tab->ApplyConfiguration();
    frame_gen_tab->ApplyConfiguration();
    performance_state->Apply();
    performance_shaders_tab->ApplyConfiguration();
    audio_tab->ApplyConfiguration();
    debug_tab_tab->ApplyConfiguration();
    web_tab->ApplyConfiguration();
    network_tab->ApplyConfiguration();
    applets_tab->ApplyConfiguration();
    system.ApplySettings();
    Settings::LogSettings();

    Settings::SettingsSnapshot current = CaptureState();
    const Settings::RestartChanges changes = Settings::CompareSettings(applied_settings, current);
    applied_settings = std::move(current);
    frame->SaveDraftBaseline();
    ConfigurationShared::RequestRestart(this, changes, system.IsPoweredOn());
}

Settings::SettingsSnapshot ConfigureDialog::CaptureState() const {
    Settings::SettingsSnapshot snapshot =
        Settings::CaptureSettings({&Settings::values.linkage, &UISettings::values.linkage});
    Settings::CaptureSettingValue(snapshot, "nx2_switches", performance_state->Fingerprint(),
                                  Settings::RestartRequirement::Emulator);
    return snapshot;
}

void ConfigureDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        RetranslateUI();
    } else if (event->type() == QEvent::PaletteChange ||
               event->type() == QEvent::ApplicationPaletteChange) {
        if (frame != nullptr) {
            frame->RefreshPalette();
        }
    }

    QDialog::changeEvent(event);
}

void ConfigureDialog::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        event->accept();
        if (qobject_cast<QQuickWidget*>(focusWidget()) == nullptr) {
            accept();
        }
        return;
    }
    QDialog::keyPressEvent(event);
}

void ConfigureDialog::resizeEvent(QResizeEvent* event) {
    QDialog::resizeEvent(event);
    if (frame != nullptr) {
        frame->UpdateSearchPopup();
    }
}

void ConfigureDialog::RetranslateUI() {
    if (frame == nullptr) {
        return;
    }
    setWindowTitle(tr("Eglantine Configuration"));
    frame->Retranslate();
    PopulateSelectionList();
}

void ConfigureDialog::HandleApplyButtonClicked() {
    UISettings::values.configuration_applied = true;
    ApplyConfiguration();
    emit SaveSettingsRequested();
}

void ConfigureDialog::PopulateSelectionList() {
    const auto pages_of = [this](SettingsPage page) -> QList<QWidget*> {
        switch (page) {
        case SettingsPage::General:
            return {general_tab.get()};
        case SettingsPage::Updates:
            if (QWidget* const updates_page = general_tab->UpdatesPage()) {
                return {updates_page};
            }
            return {};
        case SettingsPage::Hotkeys:
            return {hotkeys_tab.get()};
        case SettingsPage::Ui:
            return {ui_tab.get()};
        case SettingsPage::Web:
            return {web_tab.get()};
        case SettingsPage::Debug:
            return {debug_tab_tab.get()};
        case SettingsPage::Mcp:
            if (QWidget* const mcp_page = debug_tab_tab->McpPage()) {
                return {mcp_page};
            }
            return {};
        case SettingsPage::System:
            return {system_tab.get()};
        case SettingsPage::Profiles:
            return {profile_tab.get()};
        case SettingsPage::Network:
            return {network_tab.get()};
        case SettingsPage::Filesystem:
            return {filesystem_tab.get()};
        case SettingsPage::Applets:
            return {applets_tab.get()};
        case SettingsPage::Cpu:
            return {cpu_tab.get()};
        case SettingsPage::Graphics:
            return {graphics_tab.get()};
        case SettingsPage::GraphicsAdvanced:
            return {graphics_advanced_tab.get()};
        case SettingsPage::GraphicsExtensions:
            return {graphics_extensions_tab.get()};
        case SettingsPage::FrameGeneration:
            return {frame_gen_tab.get()};
        case SettingsPage::Gpu:
            return {performance_gpu_tab.get()};
        case SettingsPage::Shaders:
            return {performance_shaders_tab.get()};
        case SettingsPage::Audio:
            return {audio_tab.get()};
        case SettingsPage::Controls:
            return input_tab->GetSubTabs();
        case SettingsPage::Addons:
        case SettingsPage::Tweaks:
        case SettingsPage::GameInfo:
        case SettingsPage::InputProfiles:
        case SettingsPage::GalaxyMouse:
            break;
        }
        return {};
    };

    std::vector<ConfigurationShared::SettingsFrame::Category> categories;
    std::vector<SettingsSearch::Page> search_pages;
    for (const SettingsCategoryInfo& info : settings_categories) {
        const int row = static_cast<int>(categories.size());
        ConfigurationShared::SettingsFrame::Category category{
            tr(info.label), {}, QString::fromUtf8(info.icon), info.separator};
        for (const SettingsPage page_id : info.pages) {
            for (QWidget* page : pages_of(page_id)) {
                const int index = static_cast<int>(category.tabs.size());
                if (page == profile_tab.get()) {
                    profiles_category = row;
                    profiles_index = index;
                }
                category.tabs.push_back({page->accessibleName(), page});
                search_pages.push_back({row, index, category.name, page->accessibleName(), page});
            }
        }
        categories.push_back(std::move(category));
    }
    frame->SetCategories(std::move(categories));
    if (search) {
        search->SetPages(std::move(search_pages));
    }
}

void ConfigureDialog::SelectProfilesTab() {
    frame->Select(profiles_category, profiles_index);
}

void ConfigureDialog::OnLanguageChanged(const QString& locale) {
    emit LanguageChanged(locale);
    ApplyConfiguration();
    RetranslateUI();
    SetConfiguration();
}
