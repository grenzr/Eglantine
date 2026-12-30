// SPDX-FileCopyrightText: 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>

#include <QUrl>

#include "common/settings.h"
#include "core/core.h"
#include "frontend_common/config.h"
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#include "yuzu/configuration/configure_input_per_game.h"
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
#include "input_common/drivers/switch2_native.h"
#endif
#include "yuzu/configuration/configure_switch2.h"
#include "yuzu/configuration/input_profiles.h"

ConfigureInputPerGame::ConfigureInputPerGame(Core::System& system_, QtConfig* config_,
                                             QWidget* parent)
    : QmlPanel(parent), profiles(std::make_unique<InputProfiles>()), system{system_},
      config{config_} {
    setObjectName(QStringLiteral("ConfigureInputPerGame"));
    setAccessibleName(tr("Input Profiles"));
    Settings::values.players.SetGlobal(false);

    profile_options.append(tr("Use global input configuration"));
    const auto& profile_names = profiles->GetInputProfileNames();
    for (const auto& profile_name : profile_names) {
        profile_options.append(QString::fromStdString(profile_name));
    }
    for (std::size_t player_index = 0; player_index < PlayerCount; ++player_index) {
        const auto& previous_profile =
            Settings::values.players.GetValue()[player_index].profile_name;
        for (std::size_t index = 0; index < profile_names.size(); ++index) {
            if (profile_names[index] == previous_profile) {
                selected[player_index] = static_cast<int>(index + 1);
            }
        }
    }

    sw2_mouse_hand_options_ = Switch2MouseHandOverrideLabels();
    sw2_action_options_ = Switch2ExtraButtonActionLabels();
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    sw2_override_ = !Settings::values.sw2_mouse_enabled.UsingGlobal() ||
                    !Settings::values.sw2_mouse_hand_override.UsingGlobal() ||
                    !Settings::values.sw2_mouse_sensitivity.UsingGlobal() ||
                    !Settings::values.sw2_btn_gl_action.UsingGlobal() ||
                    !Settings::values.sw2_btn_gr_action.UsingGlobal() ||
                    !Settings::values.sw2_btn_c_action.UsingGlobal();
    sw2_mouse_enabled_ = Settings::values.sw2_mouse_enabled.GetValue();
    sw2_mouse_hand_ = std::clamp(Settings::values.sw2_mouse_hand_override.GetValue(), 0, 5);
    sw2_mouse_sensitivity_ =
        std::clamp(Settings::values.sw2_mouse_sensitivity.GetValue(), 1, 1000);
    sw2_gl_action_ = std::clamp(Settings::values.sw2_btn_gl_action.GetValue(), 0, 23);
    sw2_gr_action_ = std::clamp(Settings::values.sw2_btn_gr_action.GetValue(), 0, 23);
    sw2_c_action_ = std::clamp(Settings::values.sw2_btn_c_action.GetValue(), 0, 23);
#endif

    LoadConfiguration();

    Expose(QStringLiteral("perGameInput"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ConfigureInputPerGame.qml")});
}

ConfigureInputPerGame::~ConfigureInputPerGame() = default;

QVariantList ConfigureInputPerGame::selections() const {
    QVariantList list;
    for (const int index : selected) {
        list.append(index);
    }
    return list;
}

bool ConfigureInputPerGame::sw2Available() const {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    return true;
#else
    return false;
#endif
}

QVariantMap ConfigureInputPerGame::sw2Settings() const {
    return {
        {QStringLiteral("mouseEnabled"), sw2_mouse_enabled_},
        {QStringLiteral("mouseHand"), sw2_mouse_hand_},
        {QStringLiteral("mouseSensitivity"), sw2_mouse_sensitivity_},
        {QStringLiteral("glAction"), sw2_gl_action_},
        {QStringLiteral("grAction"), sw2_gr_action_},
        {QStringLiteral("cAction"), sw2_c_action_},
    };
}

void ConfigureInputPerGame::setSw2Override(bool override) {
    if (sw2_override_ == override) {
        return;
    }
    sw2_override_ = override;
    emit sw2Changed();
}

void ConfigureInputPerGame::setSw2Int(const QString& key, int value) {
    if (key == QStringLiteral("mouseHand")) {
        value = std::clamp(value, 0, 5);
        if (sw2_mouse_hand_ == value) {
            return;
        }
        sw2_mouse_hand_ = value;
    } else if (key == QStringLiteral("mouseSensitivity")) {
        value = std::clamp(value, 1, 1000);
        if (sw2_mouse_sensitivity_ == value) {
            return;
        }
        sw2_mouse_sensitivity_ = value;
    } else if (key == QStringLiteral("glAction")) {
        value = std::clamp(value, 0, 23);
        if (sw2_gl_action_ == value) {
            return;
        }
        sw2_gl_action_ = value;
    } else if (key == QStringLiteral("grAction")) {
        value = std::clamp(value, 0, 23);
        if (sw2_gr_action_ == value) {
            return;
        }
        sw2_gr_action_ = value;
    } else if (key == QStringLiteral("cAction")) {
        value = std::clamp(value, 0, 23);
        if (sw2_c_action_ == value) {
            return;
        }
        sw2_c_action_ = value;
    } else {
        return;
    }
    emit sw2Changed();
}

void ConfigureInputPerGame::setSw2Bool(const QString& key, bool value) {
    if (key != QStringLiteral("mouseEnabled") || sw2_mouse_enabled_ == value) {
        return;
    }
    sw2_mouse_enabled_ = value;
    emit sw2Changed();
}

void ConfigureInputPerGame::setSelection(int player_index, int option_index) {
    if (player_index < 0 || player_index >= static_cast<int>(PlayerCount) || option_index < 0 ||
        option_index >= profile_options.size()) {
        return;
    }
    auto& current = selected[static_cast<std::size_t>(player_index)];
    if (current == option_index) {
        return;
    }
    current = option_index;
    emit selectionsChanged();
}

void ConfigureInputPerGame::ApplyConfiguration() {
    LoadConfiguration();
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    const bool use_global = !sw2_override_;
    Settings::values.sw2_mouse_enabled.SetGlobal(use_global);
    Settings::values.sw2_mouse_hand_override.SetGlobal(use_global);
    Settings::values.sw2_mouse_sensitivity.SetGlobal(use_global);
    Settings::values.sw2_btn_gl_action.SetGlobal(use_global);
    Settings::values.sw2_btn_gr_action.SetGlobal(use_global);
    Settings::values.sw2_btn_c_action.SetGlobal(use_global);
    if (!use_global) {
        Settings::values.sw2_mouse_enabled.SetValue(sw2_mouse_enabled_);
        Settings::values.sw2_mouse_hand_override.SetValue(sw2_mouse_hand_);
        Settings::values.sw2_mouse_sensitivity.SetValue(sw2_mouse_sensitivity_);
        Settings::values.sw2_btn_gl_action.SetValue(sw2_gl_action_);
        Settings::values.sw2_btn_gr_action.SetValue(sw2_gr_action_);
        Settings::values.sw2_btn_c_action.SetValue(sw2_c_action_);
    }
    InputCommon::ApplySwitch2LiveSettings();
#endif
    SaveConfiguration();
}

void ConfigureInputPerGame::LoadConfiguration() {
    static constexpr size_t HANDHELD_INDEX = 8;

    auto& hid_core = system.HIDCore();
    for (size_t player_index = 0; player_index < PlayerCount; ++player_index) {
        Settings::values.players.SetGlobal(false);

        auto* emulated_controller = hid_core.GetEmulatedControllerByIndex(player_index);
        const auto selection_index = selected[player_index];
        if (selection_index == 0) {
            Settings::values.players.GetValue()[player_index].profile_name = "";
            if (player_index == 0) {
                Settings::values.players.GetValue()[HANDHELD_INDEX] = {};
            }
            Settings::values.players.SetGlobal(true);
            emulated_controller->ReloadFromSettings();
            continue;
        }
        const auto profile_name = profile_options.value(selection_index).toStdString();
        if (profile_name.empty()) {
            continue;
        }
        auto& player = Settings::values.players.GetValue()[player_index];
        player.profile_name = profile_name;
        profiles->LoadProfile(profile_name, player_index);
        player.connected = true;

        emulated_controller->ReloadFromSettings();

        if (player_index > 0) {
            continue;
        }
        auto& handheld_player = Settings::values.players.GetValue()[HANDHELD_INDEX];
        auto* handheld_controller = hid_core.GetEmulatedController(Core::HID::NpadIdType::Handheld);
        if (player.controller_type == Settings::ControllerType::Handheld) {
            handheld_player = player;
        } else {
            handheld_player = {};
        }
        handheld_controller->ReloadFromSettings();
    }
}

void ConfigureInputPerGame::SaveConfiguration() {
    Settings::values.players.SetGlobal(false);

    config->ClearControlPlayerValues();
    for (size_t index = 0; index < Settings::values.players.GetValue().size(); ++index) {
        config->SaveQtControlPlayerValues(index);
    }
}
