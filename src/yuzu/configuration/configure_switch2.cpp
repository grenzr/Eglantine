// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/configuration/configure_switch2.h"

#include <algorithm>
#include <array>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "common/settings.h"
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#include "hid_core/hid_types.h"
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
#include "input_common/drivers/switch2_dsp.h"
#include "input_common/drivers/switch2_native.h"
#include "sw2_input_bridge.h"
#endif

namespace {

#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
struct ChordOption {
    const char* label;
    u32 mask;
};

constexpr std::array<ChordOption, 6> kChordOptions{{
    {"None", 0u},
    {"L + R", SW2_BTN_L | SW2_BTN_R},
    {"ZL + ZR", SW2_BTN_ZL | SW2_BTN_ZR},
    {"A + B", SW2_BTN_A | SW2_BTN_B},
    {"X + Y", SW2_BTN_X | SW2_BTN_Y},
    {"Plus + Minus", SW2_BTN_PLUS | SW2_BTN_MINUS},
}};

int ChordIndexForMask(u32 mask) {
    for (std::size_t i = 0; i < kChordOptions.size(); ++i) {
        if (kChordOptions[i].mask == mask) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

u32 ChordMaskForIndex(int index) {
    if (index >= 0 && static_cast<std::size_t>(index) < kChordOptions.size()) {
        return kChordOptions[static_cast<std::size_t>(index)].mask;
    }
    return 0u;
}
#endif

void PopulateChordCombo(QComboBox* combo) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    for (const auto& opt : kChordOptions) {
        combo->addItem(QString::fromUtf8(opt.label));
    }
#else
    combo->addItem(QObject::tr("None"));
#endif
}

QHBoxLayout* MakeSliderRow(QSlider*& slider, QSpinBox*& spin, int min_v, int max_v,
                           const QString& suffix) {
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    slider = new QSlider(Qt::Horizontal);
    slider->setRange(min_v, max_v);
    spin = new QSpinBox;
    spin->setRange(min_v, max_v);
    if (!suffix.isEmpty()) {
        spin->setSuffix(suffix);
    }
    QObject::connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
    QObject::connect(spin, qOverload<int>(&QSpinBox::valueChanged), slider, &QSlider::setValue);
    row->addWidget(slider, 1);
    row->addWidget(spin);
    return row;
}

}

QStringList Switch2ExtraButtonActionLabels() {
    return {
        QObject::tr("Native Switch 2 Button"),
        QObject::tr("A"),
        QObject::tr("B"),
        QObject::tr("X"),
        QObject::tr("Y"),
        QObject::tr("L"),
        QObject::tr("R"),
        QObject::tr("ZL"),
        QObject::tr("ZR"),
        QObject::tr("Plus (+)"),
        QObject::tr("Minus (-)"),
        QObject::tr("Left Stick Click"),
        QObject::tr("Right Stick Click"),
        QObject::tr("D-Pad Up"),
        QObject::tr("D-Pad Down"),
        QObject::tr("D-Pad Left"),
        QObject::tr("D-Pad Right"),
        QObject::tr("SL"),
        QObject::tr("SR"),
        QObject::tr("Custom Chord / Macro"),
        QObject::tr("DJG Trigger"),
        QObject::tr("Mouse Sensitivity Cycle"),
        QObject::tr("Right-Only Mouse Overlay"),
        QObject::tr("L/R Mouse Override Toggle"),
    };
}

void PopulateSwitch2ExtraButtonActions(QComboBox* combo) {
    combo->addItems(Switch2ExtraButtonActionLabels());
}

QStringList Switch2MouseHandOverrideLabels() {
    return {
        QObject::tr("Auto (Dual / Surface Detect)"),
        QObject::tr("Force Right Joy-Con 2"),
        QObject::tr("Force Left Joy-Con 2"),
        QObject::tr("Swap Left/Right Mouse"),
        QObject::tr("Right-Only Hybrid"),
        QObject::tr("Off"),
    };
}

void PopulateSwitch2MouseHandOverride(QComboBox* combo) {
    combo->addItems(Switch2MouseHandOverrideLabels());
}

QString ToggleSwitch2JoyConJoinSplit(Core::HID::HIDCore& hid_core) {
    auto* p1 = hid_core.GetEmulatedController(Core::HID::NpadIdType::Player1);
    auto* p2 = hid_core.GetEmulatedController(Core::HID::NpadIdType::Player2);
    if (p1 == nullptr || p2 == nullptr) {
        return QObject::tr("Unable to access Player 1 / Player 2 controllers.");
    }

    const auto p1_style = p1->GetNpadStyleIndex();
    const bool currently_split = p1_style == Core::HID::NpadStyleIndex::JoyconLeft &&
                                 p2->IsConnected() &&
                                 p2->GetNpadStyleIndex() == Core::HID::NpadStyleIndex::JoyconRight;

    if (currently_split) {
        p2->Disconnect();
        p1->SetNpadStyleIndex(Core::HID::NpadStyleIndex::JoyconDual);
        p1->Connect();
        p1->SaveCurrentConfig();
        p2->SaveCurrentConfig();
        return QObject::tr("Joy-Con 2 joined into one controller for Player 1.");
    }

    p1->SetNpadStyleIndex(Core::HID::NpadStyleIndex::JoyconLeft);
    p1->Connect();
    p2->SetNpadStyleIndex(Core::HID::NpadStyleIndex::JoyconRight);
    p2->Connect();
    p1->SaveCurrentConfig();
    p2->SaveCurrentConfig();
    return QObject::tr("Joy-Con 2 split: Left is Player 1, Right is Player 2.");
}

ConfigureSwitch2::ConfigureSwitch2(QWidget* parent, Core::HID::HIDCore& hid_core_)
    : QDialog(parent), hid_core{hid_core_} {
    setWindowTitle(tr("Switch 2 Controller Settings"));
    setMinimumSize(700, 600);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(10);

    auto* content = new QWidget;
    auto* content_layout = new QVBoxLayout(content);
    content_layout->setSpacing(10);

    auto* power_group = new QGroupBox(tr("Connection and Power"));
    auto* power_layout = new QVBoxLayout(power_group);
    auto* dev_btn_row = new QHBoxLayout;
    scan_btn_ = new QPushButton(tr("Find Controllers"));
    scan_btn_->setToolTip(tr("Search for Switch 2 controllers in pairing mode."));
    auto* sleep_btn = new QPushButton(tr("Put Controllers to Sleep"));
    auto_connect_check = new QCheckBox(tr("Reconnect controllers when Eglantine starts"));
    dev_btn_row->addWidget(scan_btn_);
    dev_btn_row->addWidget(sleep_btn);
    dev_btn_row->addWidget(auto_connect_check, 1);
    power_layout->addLayout(dev_btn_row);

    auto* power_backend_form = new QFormLayout;
#ifdef _WIN32
    ble_backend_combo = new QComboBox;
    ble_backend_combo->addItems({tr("Standard (recommended)"),
                                 tr("Dedicated USB Bluetooth adapter (advanced)")});
    power_backend_form->addRow(tr("Windows Bluetooth method:"), ble_backend_combo);
#endif

    auto* sleep_row = new QHBoxLayout;
    sleep_on_exit_check = new QCheckBox(tr("Put controllers to sleep when Eglantine closes"));
    inactivity_sleep_combo = new QComboBox;
    inactivity_sleep_combo->addItems(
        {tr("Never"), tr("5 minutes"), tr("10 minutes"), tr("15 minutes"), tr("30 minutes")});
    sleep_row->addWidget(sleep_on_exit_check, 1);
    sleep_row->addWidget(new QLabel(tr("Sleep after inactivity:")));
    sleep_row->addWidget(inactivity_sleep_combo);
    power_backend_form->addRow(sleep_row);
    power_layout->addLayout(power_backend_form);

    pair_status_label = new QLabel(tr("Controllers appear here when connected."));
    power_layout->addWidget(pair_status_label);

    diag_status_label = new QLabel;
    diag_status_label->setVisible(false);

    devices_table = new QTableWidget(0, 4);
    devices_table->setHorizontalHeaderLabels(
        {tr("Controller"), tr("Connection"), tr("Battery"), tr("Status")});
    devices_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    devices_table->setSelectionMode(QAbstractItemView::NoSelection);
    devices_table->verticalHeader()->setVisible(false);
    devices_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    devices_table->setMinimumHeight(110);
    power_layout->addWidget(devices_table);
    content_layout->addWidget(power_group);

    auto* mouse_group = new QGroupBox(tr("Joy-Con 2 Mouse"));
    auto* mouse_form = new QFormLayout(mouse_group);
    mouse_1000hz_check = new QCheckBox(tr("Smooth mouse movement"));
    mouse_form->addRow(mouse_1000hz_check);

    mouse_stab_combo = new QComboBox;
    mouse_stab_combo->addItems({tr("Off (raw)"), tr("Balanced"), tr("Maximum smoothing")});
    mouse_form->addRow(tr("Movement stabilizer:"), mouse_stab_combo);

    mouse_liftoff_slider = nullptr;
    mouse_liftoff_spin = nullptr;
    auto* liftoff_row = MakeSliderRow(mouse_liftoff_slider, mouse_liftoff_spin, 100, 2500, {});
    mouse_liftoff_slider->setToolTip(tr("How far you lift the Joy-Con before the pointer stops."));
    mouse_form->addRow(tr("Lift-off distance:"), liftoff_row);
    content_layout->addWidget(mouse_group);

    auto* gyro_group = new QGroupBox(tr("Motion and Gyro"));
    auto* gyro_form = new QFormLayout(gyro_group);
    gyro_mode_combo = new QComboBox;
    gyro_mode_combo->addItems({tr("Standard gyro"), tr("Enhanced (uses compass, less drift)")});
    gyro_form->addRow(tr("Gyro mode:"), gyro_mode_combo);

    horizon_lock_check = new QCheckBox(tr("Keep motion level horizontally"));
    gyro_form->addRow(horizon_lock_check);
    gyro_form->addRow(tr("Ignore tiny motion:"),
                      MakeSliderRow(soft_dz_slider, soft_dz_spin, 0, 50, {}));

    djg_enabled_check = new QCheckBox(tr("Combine both Joy-Con 2 motion sensors"));
    gyro_form->addRow(djg_enabled_check);
    djg_dom_combo = new QComboBox;
    djg_dom_combo->addItems({tr("Left"), tr("Right"), tr("Equal")});
    gyro_form->addRow(tr("Main Joy-Con:"), djg_dom_combo);
    djg_trigger_combo = new QComboBox;
    djg_trigger_combo->addItems(
        {tr("Change main Joy-Con"), tr("Switch motion source"), tr("Toggle one Joy-Con")});
    gyro_form->addRow(tr("Shortcut button action:"), djg_trigger_combo);

    auto* cal_row = new QHBoxLayout;
    auto* cal_gyro_btn = new QPushButton(tr("Calibrate Gyro"));
    cal_gyro_btn->setToolTip(tr("Hold the controller still for 2 seconds."));
    auto* cal_mag_btn = new QPushButton(tr("Calibrate Compass"));
    cal_mag_btn->setToolTip(tr("Move the controller in a figure-8 for 7 seconds."));
    cal_row->addWidget(cal_gyro_btn);
    cal_row->addWidget(cal_mag_btn);
    gyro_form->addRow(cal_row);
    cal_status_label = new QLabel(tr("Calibration status: Idle"));
    gyro_form->addRow(cal_status_label);
    content_layout->addWidget(gyro_group);

    auto* btn_group = new QGroupBox(tr("GL, GR and C Buttons"));
    auto* btn_form = new QFormLayout(btn_group);
    btn_preset_combo = new QComboBox;
    btn_preset_combo->addItems(
        {tr("Default"), tr("Shooter"), tr("Action"), tr("Mouse-focused")});
    btn_form->addRow(tr("Preset:"), btn_preset_combo);

    gl_chord_combo = new QComboBox;
    gr_chord_combo = new QComboBox;
    c_chord_combo = new QComboBox;
    PopulateChordCombo(gl_chord_combo);
    PopulateChordCombo(gr_chord_combo);
    PopulateChordCombo(c_chord_combo);
    btn_form->addRow(tr("Custom chord for GL:"), gl_chord_combo);
    btn_form->addRow(tr("Custom chord for GR:"), gr_chord_combo);
    btn_form->addRow(tr("Custom chord for C:"), c_chord_combo);
    content_layout->addWidget(btn_group);

    auto* stick_rumble_group = new QGroupBox(tr("Joysticks and Vibration"));
    auto* sr_layout = new QVBoxLayout(stick_rumble_group);
    auto* sr_form = new QFormLayout;
    sr_form->addRow(tr("Stick deadzone:"),
                    MakeSliderRow(stick_dz_slider, stick_dz_spin, 0, 20, QStringLiteral("%")));
    sr_form->addRow(
        tr("Light vibration boost:"),
        MakeSliderRow(weak_boost_slider, weak_boost_spin, 0, 100, QStringLiteral("%")));
    sr_form->addRow(
        tr("Joy-Con 2 vibration strength:"),
        MakeSliderRow(jc2_gain_slider, jc2_gain_spin, 0, 150, QStringLiteral("%")));
    sr_form->addRow(
        tr("Pro Controller 2 vibration strength:"),
        MakeSliderRow(pro2_gain_slider, pro2_gain_spin, 0, 150, QStringLiteral("%")));
    sr_layout->addLayout(sr_form);

    sr_layout->addWidget(new QLabel(tr("Test vibration:")));
    auto* rumble_test_row = new QHBoxLayout;
    auto add_test_btn = [&](const QString& label, int kind_val) {
        auto* btn = new QPushButton(label);
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
        connect(btn, &QPushButton::clicked, this, [kind_val] {
            InputCommon::RunSwitch2RumbleTest(static_cast<InputCommon::Sw2RumbleTestKind>(kind_val));
        });
#else
        btn->setEnabled(false);
#endif
        rumble_test_row->addWidget(btn);
    };
    add_test_btn(tr("Check All"), 6);
    add_test_btn(tr("Left"), 0);
    add_test_btn(tr("Right"), 1);
    add_test_btn(tr("Pro Controller"), 2);
    add_test_btn(tr("Both"), 3);
    add_test_btn(tr("1-Up"), 4);
    add_test_btn(tr("Coin"), 5);
    auto* stop_rumble_btn = new QPushButton(tr("Stop"));
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    connect(stop_rumble_btn, &QPushButton::clicked, this,
            [] { InputCommon::StopSwitch2RumbleAll(); });
#else
    stop_rumble_btn->setEnabled(false);
#endif
    rumble_test_row->addWidget(stop_rumble_btn);
    sr_layout->addLayout(rumble_test_row);
    content_layout->addWidget(stick_rumble_group);
    content_layout->addStretch(1);

    auto* scroll = new QScrollArea;
    scroll->setWidget(content);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    root->addWidget(scroll, 1);

    auto* footer = new QHBoxLayout;
    auto* defaults_btn = new QPushButton(tr("Restore Defaults"));
    auto* button_box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    footer->addWidget(defaults_btn);
    footer->addStretch(1);
    footer->addWidget(button_box);
    root->addLayout(footer);

    connect(scan_btn_, &QPushButton::clicked, this, [this] {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
        if (InputCommon::IsSwitch2Scanning()) {
            InputCommon::StopSwitch2ActiveScan();
        } else {
            const int scan_mode = std::clamp(Settings::values.sw2_ble_scan_mode.GetValue(), 0, 2);
            InputCommon::TriggerSwitch2ActiveScan(scan_mode == 2 ? 0u : 45000u);
        }
        RefreshLiveDevices();
#endif
    });
    connect(sleep_btn, &QPushButton::clicked, this, [this] {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
        InputCommon::SleepSwitch2Controllers();
        pair_status_label->setText(tr("Put connected Switch 2 controllers to sleep."));
#endif
    });
    connect(cal_gyro_btn, &QPushButton::clicked, this, [this] {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
        InputCommon::StartSwitch2GyroCalibration();
        cal_status_label->setText(tr("Calibration status: Keep controllers stationary for 2 s..."));
#endif
    });
    connect(cal_mag_btn, &QPushButton::clicked, this, [this] {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
        InputCommon::StartSwitch2MagCalibration();
        cal_status_label->setText(
            tr("Calibration status: Move controllers in Figure-8 for 7 s..."));
#endif
    });
    connect(btn_preset_combo, qOverload<int>(&QComboBox::activated), this,
            &ConfigureSwitch2::ApplyButtonPreset);

    const auto live_apply = [this] { ApplyConfiguration(); };
    connect(auto_connect_check, &QCheckBox::toggled, this, live_apply);
    if (ble_backend_combo != nullptr) {
        connect(ble_backend_combo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                live_apply);
    }
    connect(sleep_on_exit_check, &QCheckBox::toggled, this, live_apply);
    connect(inactivity_sleep_combo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            live_apply);
    connect(mouse_stab_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, live_apply);
    connect(mouse_1000hz_check, &QCheckBox::toggled, this, live_apply);
    connect(mouse_liftoff_spin, qOverload<int>(&QSpinBox::valueChanged), this, live_apply);
    connect(gyro_mode_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, live_apply);
    connect(horizon_lock_check, &QCheckBox::toggled, this, live_apply);
    connect(soft_dz_spin, qOverload<int>(&QSpinBox::valueChanged), this, live_apply);
    connect(djg_enabled_check, &QCheckBox::toggled, this, live_apply);
    connect(djg_dom_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, live_apply);
    connect(djg_trigger_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, live_apply);
    connect(gl_chord_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, live_apply);
    connect(gr_chord_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, live_apply);
    connect(c_chord_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, live_apply);
    connect(stick_dz_spin, qOverload<int>(&QSpinBox::valueChanged), this, live_apply);
    connect(weak_boost_spin, qOverload<int>(&QSpinBox::valueChanged), this, live_apply);
    connect(jc2_gain_spin, qOverload<int>(&QSpinBox::valueChanged), this, live_apply);
    connect(pro2_gain_spin, qOverload<int>(&QSpinBox::valueChanged), this, live_apply);

    connect(defaults_btn, &QPushButton::clicked, this, &ConfigureSwitch2::RestoreDefaults);
    connect(button_box, &QDialogButtonBox::accepted, this, [this] {
        ApplyConfiguration();
        accept();
    });
    connect(button_box, &QDialogButtonBox::rejected, this, &QDialog::reject);

    LoadConfiguration();

    refresh_timer = new QTimer(this);
    connect(refresh_timer, &QTimer::timeout, this, &ConfigureSwitch2::RefreshLiveDevices);
    refresh_timer->start(500);
    RefreshLiveDevices();
}

ConfigureSwitch2::~ConfigureSwitch2() = default;

void ConfigureSwitch2::LoadConfiguration() {
    QSignalBlocker b1(auto_connect_check);
    QSignalBlocker b1b(ble_backend_combo);
    QSignalBlocker b1c(sleep_on_exit_check);
    QSignalBlocker b1d(inactivity_sleep_combo);
    QSignalBlocker b5(mouse_stab_combo);
    QSignalBlocker b6(mouse_1000hz_check);
    QSignalBlocker b7(mouse_liftoff_spin);
    QSignalBlocker b8(gyro_mode_combo);
    QSignalBlocker b9(horizon_lock_check);
    QSignalBlocker b10(soft_dz_spin);
    QSignalBlocker b11(djg_enabled_check);
    QSignalBlocker b12(djg_dom_combo);
    QSignalBlocker b13(djg_trigger_combo);
    QSignalBlocker b14(btn_preset_combo);
    QSignalBlocker b16(gl_chord_combo);
    QSignalBlocker b18(gr_chord_combo);
    QSignalBlocker b20(c_chord_combo);
    QSignalBlocker b21(stick_dz_spin);
    QSignalBlocker b21b(weak_boost_spin);
    QSignalBlocker b22(jc2_gain_spin);
    QSignalBlocker b23(pro2_gain_spin);

    auto_connect_check->setChecked(Settings::values.sw2_auto_connect.GetValue());
    if (ble_backend_combo != nullptr) {
        ble_backend_combo->setCurrentIndex(
            std::clamp(Settings::values.sw2_ble_backend.GetValue(), 0, 1));
    }
    sleep_on_exit_check->setChecked(Settings::values.sw2_sleep_on_exit.GetValue());
    const int inact = Settings::values.sw2_inactivity_sleep_min.GetValue();
    const int inact_idx =
        (inact <= 0) ? 0 : (inact <= 5) ? 1 : (inact <= 10) ? 2 : (inact <= 15) ? 3 : 4;
    inactivity_sleep_combo->setCurrentIndex(inact_idx);

    mouse_stab_combo->setCurrentIndex(
        std::clamp(Settings::values.sw2_mouse_stabilizer.GetValue(), 0, 2));
    mouse_1000hz_check->setChecked(Settings::values.sw2_mouse_smoothing_1000hz.GetValue());
    mouse_liftoff_spin->setValue(
        std::clamp(Settings::values.sw2_mouse_liftoff_threshold.GetValue(), 100, 2500));
    mouse_liftoff_slider->setValue(mouse_liftoff_spin->value());

    gyro_mode_combo->setCurrentIndex(std::clamp(Settings::values.sw2_gyro_mode.GetValue(), 0, 1));
    horizon_lock_check->setChecked(Settings::values.sw2_gyro_horizon_lock.GetValue());
    soft_dz_spin->setValue(std::clamp(Settings::values.sw2_gyro_soft_deadzone.GetValue(), 0, 50));
    soft_dz_slider->setValue(soft_dz_spin->value());
    djg_enabled_check->setChecked(Settings::values.sw2_djg_enabled.GetValue());
    djg_dom_combo->setCurrentIndex(
        std::clamp(Settings::values.sw2_djg_dominant_side.GetValue(), 0, 2));
    djg_trigger_combo->setCurrentIndex(
        std::clamp(Settings::values.sw2_djg_trigger_action.GetValue(), 0, 2));

    btn_preset_combo->setCurrentIndex(std::clamp(Settings::values.sw2_btn_preset.GetValue(), 0, 3));
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    gl_chord_combo->setCurrentIndex(ChordIndexForMask(Settings::values.sw2_btn_gl_chord.GetValue()));
    gr_chord_combo->setCurrentIndex(ChordIndexForMask(Settings::values.sw2_btn_gr_chord.GetValue()));
    c_chord_combo->setCurrentIndex(ChordIndexForMask(Settings::values.sw2_btn_c_chord.GetValue()));
#endif

    stick_dz_spin->setValue(std::clamp(Settings::values.sw2_stick_deadzone.GetValue(), 0, 20));
    stick_dz_slider->setValue(stick_dz_spin->value());
    weak_boost_spin->setValue(
        std::clamp(Settings::values.switch2_rumble_weak_boost.GetValue(), 0, 100));
    weak_boost_slider->setValue(weak_boost_spin->value());
    jc2_gain_spin->setValue(
        std::clamp(Settings::values.switch2_jc2_rumble_strength.GetValue(), 0, 150));
    jc2_gain_slider->setValue(jc2_gain_spin->value());
    pro2_gain_spin->setValue(
        std::clamp(Settings::values.switch2_pro2_rumble_strength.GetValue(), 0, 150));
    pro2_gain_slider->setValue(pro2_gain_spin->value());

    UpdateChordEnabledState();
}

void ConfigureSwitch2::ApplyConfiguration() {
    Settings::values.sw2_auto_connect.SetValue(auto_connect_check->isChecked());
    if (ble_backend_combo != nullptr) {
        Settings::values.sw2_ble_backend.SetValue(ble_backend_combo->currentIndex());
    }
    Settings::values.sw2_sleep_on_exit.SetValue(sleep_on_exit_check->isChecked());
    static constexpr std::array<int, 5> kInactivityMinutes{0, 5, 10, 15, 30};
    Settings::values.sw2_inactivity_sleep_min.SetValue(
        kInactivityMinutes[static_cast<std::size_t>(
            std::clamp(inactivity_sleep_combo->currentIndex(), 0, 4))]);
    Settings::values.sw2_mouse_stabilizer.SetValue(mouse_stab_combo->currentIndex());
    Settings::values.sw2_mouse_smoothing_1000hz.SetValue(mouse_1000hz_check->isChecked());
    Settings::values.sw2_mouse_liftoff_threshold.SetValue(mouse_liftoff_spin->value());

    Settings::values.sw2_gyro_mode.SetValue(gyro_mode_combo->currentIndex());
    Settings::values.sw2_gyro_horizon_lock.SetValue(horizon_lock_check->isChecked());
    Settings::values.sw2_gyro_soft_deadzone.SetValue(soft_dz_spin->value());
    Settings::values.sw2_djg_enabled.SetValue(djg_enabled_check->isChecked());
    Settings::values.sw2_djg_dominant_side.SetValue(djg_dom_combo->currentIndex());
    Settings::values.sw2_djg_trigger_action.SetValue(djg_trigger_combo->currentIndex());

    Settings::values.sw2_btn_preset.SetValue(btn_preset_combo->currentIndex());
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    Settings::values.sw2_btn_gl_chord.SetValue(ChordMaskForIndex(gl_chord_combo->currentIndex()));
    Settings::values.sw2_btn_gr_chord.SetValue(ChordMaskForIndex(gr_chord_combo->currentIndex()));
    Settings::values.sw2_btn_c_chord.SetValue(ChordMaskForIndex(c_chord_combo->currentIndex()));
#endif

    Settings::values.sw2_stick_deadzone.SetValue(stick_dz_spin->value());
    Settings::values.switch2_rumble_weak_boost.SetValue(std::clamp(weak_boost_spin->value(), 0, 100));
    Settings::values.switch2_jc2_rumble_strength.SetValue(
        std::clamp(jc2_gain_spin->value(), 0, 150));
    Settings::values.switch2_pro2_rumble_strength.SetValue(
        std::clamp(pro2_gain_spin->value(), 0, 150));

#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::ApplySwitch2LiveSettings();
#endif
}

void ConfigureSwitch2::RestoreDefaults() {
    auto_connect_check->setChecked(true);
    if (ble_backend_combo != nullptr) {
        ble_backend_combo->setCurrentIndex(0);
    }
    sleep_on_exit_check->setChecked(true);
    inactivity_sleep_combo->setCurrentIndex(3);
    mouse_stab_combo->setCurrentIndex(1);
    mouse_1000hz_check->setChecked(true);
    mouse_liftoff_spin->setValue(1000);
    gyro_mode_combo->setCurrentIndex(1);
    horizon_lock_check->setChecked(false);
    soft_dz_spin->setValue(0);
    djg_enabled_check->setChecked(false);
    djg_dom_combo->setCurrentIndex(1);
    djg_trigger_combo->setCurrentIndex(0);
    btn_preset_combo->setCurrentIndex(0);
    ApplyButtonPreset(0);
    stick_dz_spin->setValue(5);
    weak_boost_spin->setValue(0);
    jc2_gain_spin->setValue(100);
    pro2_gain_spin->setValue(100);
    ApplyConfiguration();
}

void ConfigureSwitch2::ApplyButtonPreset(int preset_index) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    const auto cfg = InputCommon::Sw2ExtraButtonMapper::ConfigForPreset(
        static_cast<InputCommon::Sw2ButtonPreset>(std::clamp(preset_index, 0, 3)));
    Settings::values.sw2_btn_gl_action.SetValue(static_cast<int>(cfg.gl_action));
    Settings::values.sw2_btn_gr_action.SetValue(static_cast<int>(cfg.gr_action));
    Settings::values.sw2_btn_c_action.SetValue(static_cast<int>(cfg.c_action));
    gl_chord_combo->setCurrentIndex(ChordIndexForMask(cfg.gl_chord_mask));
    gr_chord_combo->setCurrentIndex(ChordIndexForMask(cfg.gr_chord_mask));
    c_chord_combo->setCurrentIndex(ChordIndexForMask(cfg.c_chord_mask));
    UpdateChordEnabledState();
    ApplyConfiguration();
#else
    (void)preset_index;
#endif
}

void ConfigureSwitch2::UpdateChordEnabledState() {
    gl_chord_combo->setEnabled(Settings::values.sw2_btn_gl_action.GetValue() == 19);
    gr_chord_combo->setEnabled(Settings::values.sw2_btn_gr_action.GetValue() == 19);
    c_chord_combo->setEnabled(Settings::values.sw2_btn_c_action.GetValue() == 19);
}

void ConfigureSwitch2::RefreshLiveDevices() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    const auto infos = InputCommon::GetSwitch2DeviceInfos();
    devices_table->setRowCount(static_cast<int>(infos.size()));
    for (int i = 0; i < static_cast<int>(infos.size()); ++i) {
        const auto& d = infos[static_cast<std::size_t>(i)];
        devices_table->setItem(
            i, 0,
            new QTableWidgetItem(
                QStringLiteral("Player %1 - %2").arg(d.port + 1).arg(QString::fromStdString(d.name))));
        const QString transport = (d.transport == SW2_TRANSPORT_USB)                ? tr("USB")
                                  : (d.transport == SW2_TRANSPORT_BLE_WINUSB_HCI) ? tr("Bluetooth (USB adapter)")
                                                                                  : tr("Bluetooth");
        devices_table->setItem(i, 1, new QTableWidgetItem(transport));
        devices_table->setItem(
            i, 2,
            new QTableWidgetItem(QStringLiteral("%1%%2")
                                     .arg(d.battery_percent)
                                     .arg(d.charging ? tr(" (charging)") : QString{})));
        const bool is_jc2 =
            (d.kind == SW2_KIND_JOYCON2_LEFT || d.kind == SW2_KIND_JOYCON2_RIGHT);
        devices_table->setItem(
            i, 3,
            new QTableWidgetItem(is_jc2 ? (d.on_surface ? tr("On surface") : tr("Lifted"))
                                        : tr("Ready")));
    }
    scan_btn_->setText(InputCommon::IsSwitch2Scanning() ? tr("Stop Searching")
                                                        : tr("Find Controllers"));
    pair_status_label->setToolTip(
        QString::fromStdString(InputCommon::GetSwitch2DiagnosticsText()));
    diag_status_label->setText(
        tr("BLE Diagnostics: %1")
            .arg(QString::fromStdString(InputCommon::GetSwitch2DiagnosticsText())));
    cal_status_label->setText(
        tr("Calibration status: %1")
            .arg(QString::fromStdString(InputCommon::GetSwitch2CalibrationStatus())));
    UpdateChordEnabledState();
#endif
}
