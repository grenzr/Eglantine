// SPDX-FileCopyrightText: 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSlider>

#include "common/settings.h"
#include "core/core.h"
#include "frontend_common/config.h"
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
#include "input_common/drivers/switch2_native.h"
#endif
#include "ui_configure_input_per_game.h"
#include "yuzu/configuration/configure_input_per_game.h"
#include "yuzu/configuration/configure_switch2.h"
#include "yuzu/configuration/input_profiles.h"

ConfigureInputPerGame::ConfigureInputPerGame(Core::System& system_, QtConfig* config_,
                                             QWidget* parent)
    : QWidget(parent), ui(std::make_unique<Ui::ConfigureInputPerGame>()),
      profiles(std::make_unique<InputProfiles>()), system{system_}, config{config_} {
    ui->setupUi(this);
    const std::array labels = {
        ui->label_player_1, ui->label_player_2, ui->label_player_3, ui->label_player_4,
        ui->label_player_5, ui->label_player_6, ui->label_player_7, ui->label_player_8,
    };
    profile_comboboxes = {
        ui->profile_player_1, ui->profile_player_2, ui->profile_player_3, ui->profile_player_4,
        ui->profile_player_5, ui->profile_player_6, ui->profile_player_7, ui->profile_player_8,
    };

    Settings::values.players.SetGlobal(false);

    const auto& profile_names = profiles->GetInputProfileNames();
    const auto populate_profiles = [this, &profile_names](size_t player_index) {
        const auto previous_profile =
            Settings::values.players.GetValue()[player_index].profile_name;

        auto* const player_combobox = profile_comboboxes[player_index];
        player_combobox->addItem(tr("Use global input configuration"));

        for (size_t index = 0; index < profile_names.size(); ++index) {
            const auto& profile_name = profile_names[index];
            player_combobox->addItem(QString::fromStdString(profile_name));
            if (profile_name == previous_profile) {
                player_combobox->setCurrentIndex(static_cast<int>(index + 1));
            }
        }
    };
    for (size_t index = 0; index < profile_comboboxes.size(); ++index) {
        labels[index]->setText(tr("Player %1 profile").arg(index + 1));
        populate_profiles(index);
    }

#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    auto* sw2_group = new QGroupBox(tr("Switch 2 Per-Game Overrides"), this);
    auto* sw2_form = new QFormLayout(sw2_group);
    sw2_override_check = new QCheckBox(tr("Override Global Switch 2 Mouse && GL/GR/C Settings"),
                                       sw2_group);
    sw2_mouse_enable_check = new QCheckBox(tr("Enable Joy-Con 2 Optical Mouse"), sw2_group);
    sw2_mouse_hand_combo = new QComboBox(sw2_group);
    PopulateSwitch2MouseHandOverride(sw2_mouse_hand_combo);
    auto* sens_row = new QHBoxLayout;
    sw2_mouse_sens_slider = new QSlider(Qt::Horizontal, sw2_group);
    sw2_mouse_sens_slider->setRange(1, 1000);
    sw2_mouse_sens_label = new QLabel(QStringLiteral("1.00x"), sw2_group);
    sw2_mouse_sens_label->setMinimumWidth(40);
    sens_row->addWidget(sw2_mouse_sens_slider, 1);
    sens_row->addWidget(sw2_mouse_sens_label);
    sw2_gl_combo = new QComboBox(sw2_group);
    sw2_gr_combo = new QComboBox(sw2_group);
    sw2_c_combo = new QComboBox(sw2_group);
    PopulateSwitch2ExtraButtonActions(sw2_gl_combo);
    PopulateSwitch2ExtraButtonActions(sw2_gr_combo);
    PopulateSwitch2ExtraButtonActions(sw2_c_combo);

    sw2_form->addRow(sw2_override_check);
    sw2_form->addRow(sw2_mouse_enable_check);
    sw2_form->addRow(tr("Active Mouse Hand:"), sw2_mouse_hand_combo);
    sw2_form->addRow(tr("Mouse Sensitivity:"), sens_row);
    sw2_form->addRow(tr("GL Remap:"), sw2_gl_combo);
    sw2_form->addRow(tr("GR Remap:"), sw2_gr_combo);
    sw2_form->addRow(tr("C Remap:"), sw2_c_combo);
    ui->verticalLayout_2->addWidget(sw2_group);

    const bool has_custom = !Settings::values.sw2_mouse_enabled.UsingGlobal() ||
                            !Settings::values.sw2_mouse_hand_override.UsingGlobal() ||
                            !Settings::values.sw2_mouse_sensitivity.UsingGlobal() ||
                            !Settings::values.sw2_btn_gl_action.UsingGlobal() ||
                            !Settings::values.sw2_btn_gr_action.UsingGlobal() ||
                            !Settings::values.sw2_btn_c_action.UsingGlobal();
    sw2_override_check->setChecked(has_custom);
    sw2_mouse_enable_check->setChecked(Settings::values.sw2_mouse_enabled.GetValue());
    sw2_mouse_hand_combo->setCurrentIndex(
        std::clamp(Settings::values.sw2_mouse_hand_override.GetValue(), 0, 5));
    const int sens = std::clamp(Settings::values.sw2_mouse_sensitivity.GetValue(), 1, 1000);
    sw2_mouse_sens_slider->setValue(sens);
    sw2_mouse_sens_label->setText(
        QStringLiteral("%1x").arg(static_cast<double>(sens) / 100.0, 0, 'f', 2));
    sw2_gl_combo->setCurrentIndex(std::clamp(Settings::values.sw2_btn_gl_action.GetValue(), 0, 23));
    sw2_gr_combo->setCurrentIndex(std::clamp(Settings::values.sw2_btn_gr_action.GetValue(), 0, 23));
    sw2_c_combo->setCurrentIndex(std::clamp(Settings::values.sw2_btn_c_action.GetValue(), 0, 23));

    const auto update_enabled = [this](bool enabled) {
        sw2_mouse_enable_check->setEnabled(enabled);
        sw2_mouse_hand_combo->setEnabled(enabled);
        sw2_mouse_sens_slider->setEnabled(enabled);
        sw2_gl_combo->setEnabled(enabled);
        sw2_gr_combo->setEnabled(enabled);
        sw2_c_combo->setEnabled(enabled);
    };
    update_enabled(has_custom);
    connect(sw2_override_check, &QCheckBox::toggled, this, update_enabled);
    connect(sw2_mouse_sens_slider, &QSlider::valueChanged, this, [this](int val) {
        sw2_mouse_sens_label->setText(
            QStringLiteral("%1x").arg(static_cast<double>(val) / 100.0, 0, 'f', 2));
    });
#endif

    LoadConfiguration();
}

void ConfigureInputPerGame::ApplyConfiguration() {
    LoadConfiguration();
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    if (sw2_override_check != nullptr) {
        const bool use_global = !sw2_override_check->isChecked();
        Settings::values.sw2_mouse_enabled.SetGlobal(use_global);
        Settings::values.sw2_mouse_hand_override.SetGlobal(use_global);
        Settings::values.sw2_mouse_sensitivity.SetGlobal(use_global);
        Settings::values.sw2_btn_gl_action.SetGlobal(use_global);
        Settings::values.sw2_btn_gr_action.SetGlobal(use_global);
        Settings::values.sw2_btn_c_action.SetGlobal(use_global);
        if (!use_global) {
            Settings::values.sw2_mouse_enabled.SetValue(sw2_mouse_enable_check->isChecked());
            Settings::values.sw2_mouse_hand_override.SetValue(
                std::clamp(sw2_mouse_hand_combo->currentIndex(), 0, 5));
            Settings::values.sw2_mouse_sensitivity.SetValue(
                std::clamp(sw2_mouse_sens_slider->value(), 1, 1000));
            Settings::values.sw2_btn_gl_action.SetValue(
                std::clamp(sw2_gl_combo->currentIndex(), 0, 23));
            Settings::values.sw2_btn_gr_action.SetValue(
                std::clamp(sw2_gr_combo->currentIndex(), 0, 23));
            Settings::values.sw2_btn_c_action.SetValue(
                std::clamp(sw2_c_combo->currentIndex(), 0, 23));
        }
        InputCommon::ApplySwitch2LiveSettings();
    }
#endif
    SaveConfiguration();
}

void ConfigureInputPerGame::LoadConfiguration() {
    static constexpr size_t HANDHELD_INDEX = 8;

    auto& hid_core = system.HIDCore();
    for (size_t player_index = 0; player_index < profile_comboboxes.size(); ++player_index) {
        Settings::values.players.SetGlobal(false);

        auto* emulated_controller = hid_core.GetEmulatedControllerByIndex(player_index);
        auto* const player_combobox = profile_comboboxes[player_index];

        const auto selection_index = player_combobox->currentIndex();
        if (selection_index == 0) {
            Settings::values.players.GetValue()[player_index].profile_name = "";
            if (player_index == 0) {
                Settings::values.players.GetValue()[HANDHELD_INDEX] = {};
            }
            Settings::values.players.SetGlobal(true);
            emulated_controller->ReloadFromSettings();
            continue;
        }
        const auto profile_name = player_combobox->itemText(selection_index).toStdString();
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
