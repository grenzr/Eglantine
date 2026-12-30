// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>

#include <QEvent>
#include <QUrl>
#include <QVariantMap>

#include "common/settings.h"
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#include "hid_core/hid_types.h"
#include "input_common/drivers/renhdrum_pad.h"
#include "yuzu/configuration/configure_hd_rumble.h"
#include "yuzu/configuration/configure_vibration.h"

namespace {
constexpr int MinStrength = 1;
constexpr int MaxStrength = 150;
}

ConfigureVibration::ConfigureVibration(QWidget* parent, Core::HID::HIDCore& hid_core_)
    : QmlDialog(parent), hid_core{hid_core_} {
    setObjectName(QStringLiteral("ConfigureVibration"));
    setWindowTitle(tr("Configure Vibration"));

    const auto& players_settings = Settings::values.players.GetValue();
    for (std::size_t i = 0; i < NUM_PLAYERS; ++i) {
        vibration_enabled[i] = players_settings[i].vibration_enabled;
        vibration_strength[i] =
            std::clamp(players_settings[i].vibration_strength, MinStrength, MaxStrength);
    }

    for (std::size_t i = 0; i < NUM_PLAYERS; ++i) {
        auto controller = hid_core.GetEmulatedControllerByIndex(i);
        Core::HID::ControllerUpdateCallback engine_callback{
            .on_change = [this,
                          i](Core::HID::ControllerTriggerType type) { VibrateController(type, i); },
            .is_npad_service = false,
        };
        controller_callback_key[i] = controller->SetCallback(engine_callback);
    }

    accurate_vibration = Settings::values.enable_accurate_vibrations.GetValue();
    hd_rumble_from_config = hdRumbleBuilt() && Settings::values.hd_rumble_enabled.GetValue();
    hd_rumble = hd_rumble_from_config;

    if (hdRumbleBuilt()) {
        connect(this, &QDialog::rejected, this, [this] {
            Settings::values.hd_rumble_enabled.SetValue(hd_rumble_from_config);
        });
    }

    Expose(QStringLiteral("vibration"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ConfigureVibration.qml")});
}

ConfigureVibration::~ConfigureVibration() {
    StopVibrations();

    for (std::size_t i = 0; i < NUM_PLAYERS; ++i) {
        auto controller = hid_core.GetEmulatedControllerByIndex(i);
        controller->DeleteCallback(controller_callback_key[i]);
    }
}

QVariantList ConfigureVibration::players() const {
    QVariantList list;
    for (std::size_t i = 0; i < NUM_PLAYERS; ++i) {
        list.append(QVariantMap{
            {QStringLiteral("enabled"), vibration_enabled[i]},
            {QStringLiteral("strength"), vibration_strength[i].load()},
        });
    }
    return list;
}

void ConfigureVibration::setPlayerEnabled(int player_index, bool enabled) {
    if (player_index < 0 || player_index >= static_cast<int>(NUM_PLAYERS)) {
        return;
    }
    auto& current = vibration_enabled[static_cast<std::size_t>(player_index)];
    if (current == enabled) {
        return;
    }
    current = enabled;
    emit playersChanged();
}

void ConfigureVibration::setPlayerStrength(int player_index, int strength) {
    if (player_index < 0 || player_index >= static_cast<int>(NUM_PLAYERS)) {
        return;
    }
    strength = std::clamp(strength, MinStrength, MaxStrength);
    auto& current = vibration_strength[static_cast<std::size_t>(player_index)];
    if (current.load() == strength) {
        return;
    }
    current = strength;
    emit playersChanged();
}

void ConfigureVibration::setAccurateVibration(bool value) {
    if (accurate_vibration == value) {
        return;
    }
    accurate_vibration = value;
    emit settingsChanged();
}

bool ConfigureVibration::accurateVibrationEditable() const {
    return Settings::IsConfiguringGlobal();
}

bool ConfigureVibration::hdRumbleBuilt() const {
    return InputCommon::IsRenHDrumBuilt();
}

void ConfigureVibration::setHdRumble(bool value) {
    if (!hdRumbleBuilt() || hd_rumble == value) {
        return;
    }
    hd_rumble = value;
    emit settingsChanged();
    Settings::values.hd_rumble_enabled.SetValue(value);
    if (value) {
        ShowRenHDrumNoControllerWarningOnce(this);
    }
}

void ConfigureVibration::openHdRumbleSettings() {
    ConfigureHdRumble dialog(hid_core, this);
    if (dialog.exec() == QDialog::Accepted) {
        dialog.ApplyConfiguration();
    }
}

void ConfigureVibration::ApplyConfiguration() {
    auto& players_settings = Settings::values.players.GetValue();

    for (std::size_t i = 0; i < NUM_PLAYERS; ++i) {
        players_settings[i].vibration_enabled = vibration_enabled[i];
        players_settings[i].vibration_strength = vibration_strength[i];
    }

    Settings::values.enable_accurate_vibrations.SetValue(accurate_vibration);
}

void ConfigureVibration::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        setWindowTitle(tr("Configure Vibration"));
    }
    QmlDialog::changeEvent(event);
}

void ConfigureVibration::VibrateController(Core::HID::ControllerTriggerType type,
                                           std::size_t player_index) {
    if (type != Core::HID::ControllerTriggerType::Button) {
        return;
    }

    auto& player = Settings::values.players.GetValue()[player_index];
    auto controller = hid_core.GetEmulatedControllerByIndex(player_index);
    const int strength = vibration_strength[player_index];
    const auto& buttons = controller->GetButtonsValues();

    const bool button_is_pressed =
        std::any_of(buttons.begin(), buttons.end(), [](const auto& button) { return button.value; });

    if (!button_is_pressed) {
        StopVibrations();
        return;
    }

    const bool old_vibration_enabled = player.vibration_enabled;
    const int old_vibration_strength = player.vibration_strength;
    player.vibration_enabled = true;
    player.vibration_strength = strength;

    const Core::HID::VibrationValue vibration{
        .low_amplitude = 1.0f,
        .low_frequency = 160.0f,
        .high_amplitude = 1.0f,
        .high_frequency = 320.0f,
    };
    controller->SetVibration(Core::HID::DeviceIndex::Left, vibration);
    controller->SetVibration(Core::HID::DeviceIndex::Right, vibration);

    player.vibration_enabled = old_vibration_enabled;
    player.vibration_strength = old_vibration_strength;
}

void ConfigureVibration::StopVibrations() {
    for (std::size_t i = 0; i < NUM_PLAYERS; ++i) {
        auto controller = hid_core.GetEmulatedControllerByIndex(i);
        controller->SetVibration(Core::HID::DeviceIndex::Left, Core::HID::DEFAULT_VIBRATION_VALUE);
        controller->SetVibration(Core::HID::DeviceIndex::Right, Core::HID::DEFAULT_VIBRATION_VALUE);
    }
}
