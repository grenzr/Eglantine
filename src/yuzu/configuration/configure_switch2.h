// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QTableWidget;
class QTimer;

namespace Core::HID {
class HIDCore;
}

QString ToggleSwitch2JoyConJoinSplit(Core::HID::HIDCore& hid_core);
QStringList Switch2ExtraButtonActionLabels();
QStringList Switch2MouseHandOverrideLabels();
void PopulateSwitch2ExtraButtonActions(QComboBox* combo);
void PopulateSwitch2MouseHandOverride(QComboBox* combo);

class ConfigureSwitch2 final : public QDialog {
    Q_OBJECT

public:
    explicit ConfigureSwitch2(QWidget* parent, Core::HID::HIDCore& hid_core_);
    ~ConfigureSwitch2() override;

    void ApplyConfiguration();

private:
    void LoadConfiguration();
    void RestoreDefaults();
    void RefreshLiveDevices();
    void ApplyButtonPreset(int preset_index);
    void UpdateChordEnabledState();

    Core::HID::HIDCore& hid_core;
    QTimer* refresh_timer{};

    QPushButton* scan_btn_{};
    QCheckBox* auto_connect_check{};
    QComboBox* ble_backend_combo{};
    QCheckBox* sleep_on_exit_check{};
    QComboBox* inactivity_sleep_combo{};
    QTableWidget* devices_table{};
    QLabel* pair_status_label{};
    QLabel* diag_status_label{};

    QComboBox* mouse_stab_combo{};
    QCheckBox* mouse_1000hz_check{};
    QSlider* mouse_liftoff_slider{};
    QSpinBox* mouse_liftoff_spin{};

    QComboBox* gyro_mode_combo{};
    QCheckBox* horizon_lock_check{};
    QSlider* soft_dz_slider{};
    QSpinBox* soft_dz_spin{};
    QCheckBox* djg_enabled_check{};
    QComboBox* djg_dom_combo{};
    QComboBox* djg_trigger_combo{};
    QLabel* cal_status_label{};

    QComboBox* btn_preset_combo{};
    QComboBox* gl_chord_combo{};
    QComboBox* gr_chord_combo{};
    QComboBox* c_chord_combo{};

    QSlider* stick_dz_slider{};
    QSpinBox* stick_dz_spin{};
    QSlider* weak_boost_slider{};
    QSpinBox* weak_boost_spin{};
    QSlider* jc2_gain_slider{};
    QSpinBox* jc2_gain_spin{};
    QSlider* pro2_gain_slider{};
    QSpinBox* pro2_gain_spin{};
};
