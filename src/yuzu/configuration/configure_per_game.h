// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <set>
#include <string>
#include <vector>

#include <QDialog>
#include <QList>

#include "configuration/shared_widget.h"
#include "core/file_sys/vfs/vfs_types.h"
#include "frontend_common/config.h"
#include "qt_common/config/qt_config.h"
#include "qt_common/config/shared_translation.h"
#include "qt_common/util/vk.h"
#include "yuzu/configuration/configuration_shared.h"

namespace Core {
class System;
}

namespace InputCommon {
class InputSubsystem;
}

class ConfigurePerGameAddons;
class ConfigureAudio;
class ConfigureCpu;
class ConfigureFrameGeneration;
class ConfigureGraphics;
class ConfigureGraphicsAdvanced;
class ConfigureGraphicsExtensions;
class ConfigureInputPerGame;
class ConfigureShaders;
class ConfigureSystem;
class ConfigureNetwork;
class ConfigurePerGameTweaks;
class ConfigureGalaxyMouse;
class ConfigureApplets;

class QKeyEvent;
class QResizeEvent;
class ImageStoreProvider;
class QQuickWidget;
class SettingsSearch;

namespace ConfigurationShared {
class QmlTab;
class SettingsFrame;
}

class ConfigurePerGame : public QDialog {
    Q_OBJECT

    Q_PROPERTY(QString gameName MEMBER game_name NOTIFY infoChanged)
    Q_PROPERTY(QString titleId MEMBER title_id_text NOTIFY infoChanged)
    Q_PROPERTY(QString fileName MEMBER file_name_text NOTIFY infoChanged)
    Q_PROPERTY(QString format MEMBER format_text NOTIFY infoChanged)
    Q_PROPERTY(QString version MEMBER version_text NOTIFY infoChanged)
    Q_PROPERTY(QString size MEMBER size_text NOTIFY infoChanged)
    Q_PROPERTY(QString developer MEMBER developer_text NOTIFY infoChanged)
    Q_PROPERTY(QString iconSource MEMBER icon_source NOTIFY infoChanged)

public:
    explicit ConfigurePerGame(QWidget* parent, u64 title_id_, const std::string& file_name,
                              std::vector<VkDeviceInfo::Record>& vk_device_records,
                              Core::System& system_);
    ~ConfigurePerGame() override;

    void ApplyConfiguration();

    void LoadFromFile(FileSys::VirtualFile file_);

signals:
    void RestartEmulatorRequested();
    void RestartGameRequested();
    void infoChanged();

private:
    void changeEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void OnPageChanged();
    void SetIcon(const std::vector<u8>& bytes);
    void RetranslateUI();

    void HandleApplyButtonClicked();

    void LoadConfiguration();

    void BuildSettingTabs();
    void AddTabs();
    void ApplySettingTabs();
    [[nodiscard]] Settings::SettingsSnapshot CaptureState() const;
    void ApplyRecommendedSettings(const std::set<std::string>& keys);

    FileSys::VirtualFile file;
    u64 title_id;

    std::unique_ptr<SettingsSearch> search;
    ConfigurationShared::SettingsFrame* frame{};
    ImageStoreProvider* sidebar_icon_store{};
    ImageStoreProvider* details_icon_store{};
    bool rebuilding_tabs{};
    QWidget* last_page{};
    int icon_revision{};
    QString game_name;
    QString title_id_text;
    QString file_name_text;
    QString format_text;
    QString version_text;
    QString size_text;
    QString developer_text;
    QString icon_source;

    std::unique_ptr<QtConfig> game_config;

    Core::System& system;
    Settings::SettingsSnapshot applied_settings;
    std::unique_ptr<ConfigurationShared::Builder> builder;
    std::shared_ptr<std::vector<ConfigurationShared::Tab*>> tab_group;

    std::unique_ptr<ConfigurePerGameAddons> addons_tab;
    std::unique_ptr<ConfigurationShared::QmlTab> info_tab;
    std::unique_ptr<ConfigureAudio> audio_tab;
    std::unique_ptr<ConfigureCpu> cpu_tab;
    std::unique_ptr<ConfigureFrameGeneration> frame_gen_tab;
    std::unique_ptr<ConfigureGraphicsAdvanced> graphics_advanced_tab;
    std::unique_ptr<ConfigureGraphicsExtensions> graphics_extensions_tab;
    std::unique_ptr<ConfigureGraphics> graphics_tab;
    std::unique_ptr<ConfigureShaders> shaders_tab;
    std::unique_ptr<ConfigureInputPerGame> input_tab;
    std::unique_ptr<ConfigureSystem> system_tab;
    std::unique_ptr<ConfigureNetwork> network_tab;
    std::unique_ptr<ConfigureApplets> applets_tab;
    std::unique_ptr<ConfigurePerGameTweaks> tweaks_tab;
    std::unique_ptr<ConfigureGalaxyMouse> galaxy_mouse_tab;

    std::vector<VkDeviceInfo::Record>& vk_device_records;
};
