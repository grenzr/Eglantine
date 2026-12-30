// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/configuration/configure_galaxy_mouse.h"

#include <algorithm>
#include <cstdio>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include "common/fs/fs.h"
#include "common/fs/path_util.h"
#include "common/settings.h"
#include "frontend_common/config.h"
#include "input_common/drivers/raw_mouse_win.h"
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
#include "input_common/drivers/switch2_native.h"
#endif

namespace {

void PopulateGripActions(QComboBox* combo) {
    combo->addItems({
        QObject::tr("Passthrough"),
        QObject::tr("Spin (Y)"),
        QObject::tr("Recenter Star Pointer (R)"),
        QObject::tr("Toggle Mouse <-> Button Mode"),
        QObject::tr("Toggle Gyro Lock (Tilt Mode)"),
        QObject::tr("Swap P1 <-> P2 (EitherSwap)"),
    });
}

QString FormatBatteryBadge(const char* label,
                           const Common::Input::GalaxySlotBatteryState& b) {
    if (!b.connected) {
        return QStringLiteral("%1: --").arg(QString::fromLatin1(label));
    }
    return QStringLiteral("%1: %2%%3")
        .arg(QString::fromLatin1(label))
        .arg(b.percent)
        .arg(b.charging ? QStringLiteral("⚡") : QString{});
}

}

bool ConfigureGalaxyMouse::HasContent(u64 title_id) {
    return Common::Input::IsGalaxyTitleId(title_id);
}

ConfigureGalaxyMouse::ConfigureGalaxyMouse(u64 title_id_, QWidget* parent)
    : QWidget(parent), title_id{title_id_},
      callback_mutex{std::make_shared<std::mutex>()},
      callback_alive{std::make_shared<bool>(true)} {
    setAccessibleName(tr("Galaxy Mouse & Co-op"));
    original_config = Common::Input::GalaxyMouseConfig::Deserialize(
        Settings::values.galaxy_mouse_config.GetValue());
    draft = original_config;
    BuildUi();
    LoadFromConfig(draft);

    hw_timer = new QTimer(this);
    connect(hw_timer, &QTimer::timeout, this, &ConfigureGalaxyMouse::RefreshHardwareBadges);
    hw_timer->start(500);
}

ConfigureGalaxyMouse::~ConfigureGalaxyMouse() {
    {
        std::scoped_lock lk{*callback_mutex};
        *callback_alive = false;
    }
    if (hw_timer != nullptr) {
        hw_timer->stop();
    }
    InputCommon::RawMouseManager::Instance().CancelBindCapture();
    if (!accepted_changes) {
        Common::Input::GalaxyMouseModule::Instance().SetConfig(original_config);
    }
}

void ConfigureGalaxyMouse::BuildUi() {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* host = new QWidget(scroll);
    auto* v = new QVBoxLayout(host);
    v->setSpacing(8);

    status_warn_label = new QLabel(host);
    status_warn_label->setWordWrap(true);
    status_warn_label->setStyleSheet(QStringLiteral("color: #f59e0b; font-weight: 600;"));
    status_warn_label->setVisible(false);
    v->addWidget(status_warn_label);

    auto* g_route = new QGroupBox(tr("Co-op Routing & Mouse Device Slots"), host);
    auto* f_route = new QFormLayout(g_route);
    routing_combo = new QComboBox(g_route);
    routing_combo->addItems({
        tr("Off (Stock Eglantine)"),
        tr("P1 Only (Virtual Star Pointer)"),
        tr("P2 Only (Native Co-Star Mouse)"),
        tr("Dual Co-op (P1 + P2 Isolated)"),
        tr("EitherSwap (Single Mouse -> P1 / P2)"),
    });
    f_route->addRow(tr("Routing Mode:"), routing_combo);

    auto* p1_row = new QHBoxLayout;
    p1_dev_label = new QLabel(tr("Unbound"), g_route);
    p1_dev_label->setWordWrap(true);
    p1_bind_btn = new QPushButton(tr("Move Mouse to Bind"), g_route);
    p1_clear_btn = new QPushButton(tr("Clear"), g_route);
    p1_row->addWidget(p1_dev_label, 1);
    p1_row->addWidget(p1_bind_btn);
    p1_row->addWidget(p1_clear_btn);
    f_route->addRow(tr("P1 Mouse:"), p1_row);

    auto* p2_row = new QHBoxLayout;
    p2_dev_label = new QLabel(tr("Unbound"), g_route);
    p2_dev_label->setWordWrap(true);
    p2_bind_btn = new QPushButton(tr("Move Mouse to Bind"), g_route);
    p2_clear_btn = new QPushButton(tr("Clear"), g_route);
    p2_row->addWidget(p2_dev_label, 1);
    p2_row->addWidget(p2_bind_btn);
    p2_row->addWidget(p2_clear_btn);
    f_route->addRow(tr("P2 Co-Star Mouse:"), p2_row);

    p2_sens_spin = new QSpinBox(g_route);
    p2_sens_spin->setRange(1, 1000);
    p2_sens_spin->setSuffix(QStringLiteral("%"));
    f_route->addRow(tr("P2 Co-Star Sensitivity:"), p2_sens_spin);

    either_recenter_check =
        new QCheckBox(tr("Recenter P1 Star Pointer when EitherSwap returns from P2"), g_route);
    f_route->addRow(either_recenter_check);
    v->addWidget(g_route);

    auto* g_ptr = new QGroupBox(tr("P1 Star Pointer Calibration (Virtual SixAxis / Touch)"), host);
    auto* f_ptr = new QFormLayout(g_ptr);
    jc2_sens_spin = new QSpinBox(g_ptr);
    jc2_sens_spin->setRange(1, 1000);
    jc2_sens_spin->setSuffix(QStringLiteral("%"));
    pc_sens_spin = new QSpinBox(g_ptr);
    pc_sens_spin->setRange(1, 1000);
    pc_sens_spin->setSuffix(QStringLiteral("%"));
    sens_x_spin = new QSpinBox(g_ptr);
    sens_x_spin->setRange(1, 1000);
    sens_x_spin->setSuffix(QStringLiteral("%"));
    sens_y_spin = new QSpinBox(g_ptr);
    sens_y_spin->setRange(1, 1000);
    sens_y_spin->setSuffix(QStringLiteral("%"));
    f_ptr->addRow(tr("Base Sens (Joy-Con 2 Optical):"), jc2_sens_spin);
    f_ptr->addRow(tr("Base Sens (PC Raw Mouse):"), pc_sens_spin);
    auto* xy_row = new QHBoxLayout;
    xy_row->addWidget(new QLabel(tr("X:"), g_ptr));
    xy_row->addWidget(sens_x_spin);
    xy_row->addWidget(new QLabel(tr("Y:"), g_ptr));
    xy_row->addWidget(sens_y_spin);
    inv_x_check = new QCheckBox(tr("Invert X"), g_ptr);
    inv_y_check = new QCheckBox(tr("Invert Y"), g_ptr);
    xy_row->addWidget(inv_x_check);
    xy_row->addWidget(inv_y_check);
    f_ptr->addRow(tr("Axis Multipliers:"), xy_row);

    aspect_lock_check = new QCheckBox(tr("Lock 16:9 Aspect Ratio (true circles)"), g_ptr);
    f_ptr->addRow(aspect_lock_check);

    deadzone_spin = new QDoubleSpinBox(g_ptr);
    deadzone_spin->setRange(0.0, 5.0);
    deadzone_spin->setSingleStep(0.1);
    deadzone_spin->setSuffix(tr(" counts"));
    f_ptr->addRow(tr("Resting Micro-Jitter Deadzone:"), deadzone_spin);

    auto* edge_row = new QHBoxLayout;
    max_yaw_spin = new QDoubleSpinBox(g_ptr);
    max_yaw_spin->setRange(5.0, 60.0);
    max_yaw_spin->setSuffix(QStringLiteral("°"));
    max_pitch_spin = new QDoubleSpinBox(g_ptr);
    max_pitch_spin->setRange(5.0, 45.0);
    max_pitch_spin->setSuffix(QStringLiteral("°"));
    margin_x_spin = new QDoubleSpinBox(g_ptr);
    margin_x_spin->setRange(-10.0, 15.0);
    margin_x_spin->setSuffix(QStringLiteral("°"));
    margin_y_spin = new QDoubleSpinBox(g_ptr);
    margin_y_spin->setRange(-10.0, 15.0);
    margin_y_spin->setSuffix(QStringLiteral("°"));
    edge_row->addWidget(new QLabel(tr("Yaw:"), g_ptr));
    edge_row->addWidget(max_yaw_spin);
    edge_row->addWidget(new QLabel(tr("Pitch:"), g_ptr));
    edge_row->addWidget(max_pitch_spin);
    edge_row->addWidget(new QLabel(tr("Margin X:"), g_ptr));
    edge_row->addWidget(margin_x_spin);
    edge_row->addWidget(new QLabel(tr("Margin Y:"), g_ptr));
    edge_row->addWidget(margin_y_spin);
    f_ptr->addRow(tr("16:9 Edge Bounds:"), edge_row);

    recenter_ms_spin = new QSpinBox(g_ptr);
    recenter_ms_spin->setRange(16, 200);
    recenter_ms_spin->setSuffix(tr(" ms"));
    f_ptr->addRow(tr("R-Button Recenter Hold:"), recenter_ms_spin);
    auto_recenter_check =
        new QCheckBox(tr("Auto-recenter on Button -> Mouse transition"), g_ptr);
    handheld_touch_check =
        new QCheckBox(tr("Route pointer + click to TouchScreen in Handheld mode"), g_ptr);
    f_ptr->addRow(auto_recenter_check);
    f_ptr->addRow(handheld_touch_check);
    v->addWidget(g_ptr);

    auto* g_btn = new QGroupBox(tr("P1 Button Presets & GL/GR Back-Grip Shortcuts"), host);
    auto* f_btn = new QFormLayout(g_btn);
    preset_combo = new QComboBox(g_btn);
    preset_combo->addItems(
        {tr("Auto (Detect JC2 vs PC Mouse)"), tr("Joy-Con 2 Pair"), tr("Joy-Con + PC Mouse")});
    f_btn->addRow(tr("Button Preset:"), preset_combo);
    swap_js_check = new QCheckBox(tr("Swap Jump / Shoot (Platformer-First: Primary = A)"), g_btn);
    three_btn_check =
        new QCheckBox(tr("3-Button Mouse Mode (MMB = Spin Y, Recenter on L3)"), g_btn);
    mouse5_combo = new QComboBox(g_btn);
    mouse5_combo->addItems({tr("Back / Cancel (B)"), tr("Swap P1 <-> P2 (EitherSwap)")});
    gl_combo = new QComboBox(g_btn);
    gr_combo = new QComboBox(g_btn);
    PopulateGripActions(gl_combo);
    PopulateGripActions(gr_combo);
    f_btn->addRow(swap_js_check);
    f_btn->addRow(three_btn_check);
    f_btn->addRow(tr("Mouse5 (XButton2):"), mouse5_combo);
    f_btn->addRow(tr("GL Grip Action:"), gl_combo);
    f_btn->addRow(tr("GR Grip Action:"), gr_combo);
    v->addWidget(g_btn);

    auto* g_gyro = new QGroupBox(tr("Tilt-Minigame Gyro Handoffs (Star Ball / Manta / Fluzzard)"), host);
    auto* f_gyro = new QFormLayout(g_gyro);
    slerp_ms_spin = new QSpinBox(g_gyro);
    slerp_ms_spin->setRange(0, 500);
    slerp_ms_spin->setSuffix(tr(" ms"));
    liftoff_ms_spin = new QSpinBox(g_gyro);
    liftoff_ms_spin->setRange(0, 500);
    liftoff_ms_spin->setSuffix(tr(" ms"));
    debounce_ms_spin = new QSpinBox(g_gyro);
    debounce_ms_spin->setRange(50, 1000);
    debounce_ms_spin->setSuffix(tr(" ms"));
    f_gyro->addRow(tr("SLERP Pose Blend:"), slerp_ms_spin);
    f_gyro->addRow(tr("Lift-Off Shake Suppress:"), liftoff_ms_spin);
    f_gyro->addRow(tr("Auto-Mouse Debounce:"), debounce_ms_spin);
    left_jc_imu_check =
        new QCheckBox(tr("Use Left Joy-Con IMU fallback when Right IMU is absent"), g_gyro);
    left_jc_inv_roll_check = new QCheckBox(tr("Invert Left JC Roll"), g_gyro);
    left_jc_inv_pitch_check = new QCheckBox(tr("Invert Left JC Pitch"), g_gyro);
    auto* ljc_row = new QHBoxLayout;
    ljc_row->addWidget(left_jc_inv_roll_check);
    ljc_row->addWidget(left_jc_inv_pitch_check);
    ljc_row->addStretch(1);
    f_gyro->addRow(left_jc_imu_check);
    f_gyro->addRow(ljc_row);
    v->addWidget(g_gyro);

    auto* g_rumble = new QGroupBox(tr("HD Rumble 2 Tuning & Desk-Rattle Dampener"), host);
    auto* f_rumble = new QFormLayout(g_rumble);
    desk_mode_check = new QCheckBox(tr("Dampen low-band desk rattle while in Mouse Mode"), g_rumble);
    desk_lo_spin = new QDoubleSpinBox(g_rumble);
    desk_lo_spin->setRange(0.0, 1.0);
    desk_lo_spin->setSingleStep(0.05);
    desk_hi_spin = new QDoubleSpinBox(g_rumble);
    desk_hi_spin->setRange(0.0, 1.5);
    desk_hi_spin->setSingleStep(0.05);
    auto* desk_row = new QHBoxLayout;
    desk_row->addWidget(new QLabel(tr("Low Scale:"), g_rumble));
    desk_row->addWidget(desk_lo_spin);
    desk_row->addWidget(new QLabel(tr("High Scale:"), g_rumble));
    desk_row->addWidget(desk_hi_spin);
    fold_r2l_check =
        new QCheckBox(tr("Fold Right-hand pointer haptics to Left Joy-Con (PC Mouse mode)"), g_rumble);
    follow_either_check =
        new QCheckBox(tr("Route active target haptics on EitherSwap"), g_rumble);
    p1_gain_spin = new QSpinBox(g_rumble);
    p1_gain_spin->setRange(0, 150);
    p1_gain_spin->setSuffix(QStringLiteral("%"));
    p2_gain_spin = new QSpinBox(g_rumble);
    p2_gain_spin->setRange(0, 150);
    p2_gain_spin->setSuffix(QStringLiteral("%"));
    low_trim_spin = new QSpinBox(g_rumble);
    low_trim_spin->setRange(0, 150);
    low_trim_spin->setSuffix(QStringLiteral("%"));
    high_trim_spin = new QSpinBox(g_rumble);
    high_trim_spin->setRange(0, 150);
    high_trim_spin->setSuffix(QStringLiteral("%"));
    auto* gain_row = new QHBoxLayout;
    gain_row->addWidget(new QLabel(tr("P1:"), g_rumble));
    gain_row->addWidget(p1_gain_spin);
    gain_row->addWidget(new QLabel(tr("P2:"), g_rumble));
    gain_row->addWidget(p2_gain_spin);
    gain_row->addWidget(new QLabel(tr("Low:"), g_rumble));
    gain_row->addWidget(low_trim_spin);
    gain_row->addWidget(new QLabel(tr("High:"), g_rumble));
    gain_row->addWidget(high_trim_spin);
    low_bat_throttle_check =
        new QCheckBox(tr("Throttle peak rumble to 60% when Joy-Con 2 battery <= 10%"), g_rumble);
    f_rumble->addRow(desk_mode_check);
    f_rumble->addRow(tr("Desk Attenuation:"), desk_row);
    f_rumble->addRow(fold_r2l_check);
    f_rumble->addRow(follow_either_check);
    f_rumble->addRow(tr("Gains & Trim:"), gain_row);
    f_rumble->addRow(low_bat_throttle_check);
    v->addWidget(g_rumble);

    auto* g_hw = new QGroupBox(tr("LEDs, Battery, Finder Chimes & Live HUD"), host);
    auto* v_hw = new QVBoxLayout(g_hw);
    battery_label = new QLabel(tr("Battery: P1 L: -- | P1 R: -- | P2: --"), g_hw);
    v_hw->addWidget(battery_label);

    auto* find_row = new QHBoxLayout;
    auto* find_p1l = new QPushButton(tr("Find P1 Left"), g_hw);
    auto* find_p1r = new QPushButton(tr("Find P1 Right"), g_hw);
    auto* find_p2 = new QPushButton(tr("Find P2 Co-Star"), g_hw);
    find_row->addWidget(find_p1l);
    find_row->addWidget(find_p1r);
    find_row->addWidget(find_p2);
    find_row->addStretch(1);
    v_hw->addLayout(find_row);

    led_flash_check = new QCheckBox(tr("Flash player LED on EitherSwap / Gyro Lock"), g_hw);
    chime_bind_check = new QCheckBox(tr("Play subtle chime when binding a slot"), g_hw);
    chime_swap_check = new QCheckBox(tr("Play subtle chime on EitherSwap"), g_hw);
    overlay_check = new QCheckBox(tr("Show Live Calibration & Telemetry Overlay"), g_hw);
    toast_check = new QCheckBox(tr("Show HUD mode/swap/battery toasts"), g_hw);
    v_hw->addWidget(led_flash_check);
    v_hw->addWidget(chime_bind_check);
    v_hw->addWidget(chime_swap_check);
    v_hw->addWidget(overlay_check);
    v_hw->addWidget(toast_check);
    v->addWidget(g_hw);

    auto* actions = new QHBoxLayout;
    const bool is_smg1 = Common::Input::IsGalaxy1TitleId(title_id);
    auto* copy_btn =
        new QPushButton(is_smg1 ? tr("Copy Settings -> SMG2") : tr("Copy Settings -> SMG1"), host);
    auto* reset_btn = new QPushButton(tr("Reset Galaxy Defaults"), host);
    actions->addWidget(copy_btn);
    actions->addWidget(reset_btn);
    actions->addStretch(1);
    v->addLayout(actions);

    scroll->setWidget(host);
    outer->addWidget(scroll);

    connect(p1_bind_btn, &QPushButton::clicked, this,
            [this] { BeginBind(Common::Input::GalaxySwapTarget::Player1); });
    connect(p2_bind_btn, &QPushButton::clicked, this,
            [this] { BeginBind(Common::Input::GalaxySwapTarget::Player2); });
    connect(p1_clear_btn, &QPushButton::clicked, this, [this] {
        draft.p1_mouse_device_id.clear();
        draft.p1_mouse_device_label.clear();
        p1_dev_label->setText(tr("Unbound"));
        LiveSync();
    });
    connect(p2_clear_btn, &QPushButton::clicked, this, [this] {
        draft.p2_mouse_device_id.clear();
        draft.p2_mouse_device_label.clear();
        p2_dev_label->setText(tr("Unbound"));
        LiveSync();
    });
    connect(find_p1l, &QPushButton::clicked, this, [] {
        Common::Input::GalaxyMouseModule::Instance().RequestFinderChime(
            Common::Input::GalaxySlotKind::P1Left);
    });
    connect(find_p1r, &QPushButton::clicked, this, [] {
        Common::Input::GalaxyMouseModule::Instance().RequestFinderChime(
            Common::Input::GalaxySlotKind::P1Right);
    });
    connect(find_p2, &QPushButton::clicked, this, [] {
        Common::Input::GalaxyMouseModule::Instance().RequestFinderChime(
            Common::Input::GalaxySlotKind::P2CoStar);
    });
    connect(copy_btn, &QPushButton::clicked, this, &ConfigureGalaxyMouse::CopyToOtherGalaxyTitle);
    connect(reset_btn, &QPushButton::clicked, this, &ConfigureGalaxyMouse::ResetDefaults);

    const auto sync = [this] { LiveSync(); };
    connect(routing_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, sync);
    connect(p2_sens_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(either_recenter_check, &QCheckBox::toggled, this, sync);
    connect(jc2_sens_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(pc_sens_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(sens_x_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(sens_y_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(inv_x_check, &QCheckBox::toggled, this, sync);
    connect(inv_y_check, &QCheckBox::toggled, this, sync);
    connect(aspect_lock_check, &QCheckBox::toggled, this, sync);
    connect(deadzone_spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
    connect(max_yaw_spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
    connect(max_pitch_spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
    connect(margin_x_spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
    connect(margin_y_spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
    connect(recenter_ms_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(auto_recenter_check, &QCheckBox::toggled, this, sync);
    connect(handheld_touch_check, &QCheckBox::toggled, this, sync);
    connect(preset_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, sync);
    connect(swap_js_check, &QCheckBox::toggled, this, sync);
    connect(three_btn_check, &QCheckBox::toggled, this, sync);
    connect(mouse5_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, sync);
    connect(gl_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, sync);
    connect(gr_combo, qOverload<int>(&QComboBox::currentIndexChanged), this, sync);
    connect(slerp_ms_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(liftoff_ms_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(debounce_ms_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(left_jc_imu_check, &QCheckBox::toggled, this, sync);
    connect(left_jc_inv_roll_check, &QCheckBox::toggled, this, sync);
    connect(left_jc_inv_pitch_check, &QCheckBox::toggled, this, sync);
    connect(desk_mode_check, &QCheckBox::toggled, this, sync);
    connect(desk_lo_spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
    connect(desk_hi_spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
    connect(fold_r2l_check, &QCheckBox::toggled, this, sync);
    connect(follow_either_check, &QCheckBox::toggled, this, sync);
    connect(p1_gain_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(p2_gain_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(low_trim_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(high_trim_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync);
    connect(low_bat_throttle_check, &QCheckBox::toggled, this, sync);
    connect(led_flash_check, &QCheckBox::toggled, this, sync);
    connect(chime_bind_check, &QCheckBox::toggled, this, sync);
    connect(chime_swap_check, &QCheckBox::toggled, this, sync);
    connect(overlay_check, &QCheckBox::toggled, this, sync);
    connect(toast_check, &QCheckBox::toggled, this, sync);
}

void ConfigureGalaxyMouse::LoadFromConfig(Common::Input::GalaxyMouseConfig c) {
    loading_ui = true;
    draft = c;
    routing_combo->setCurrentIndex(static_cast<int>(c.routing_mode));
    p1_dev_label->setText(c.p1_mouse_device_id.empty()
                              ? tr("Unbound")
                              : QString::fromStdString(c.p1_mouse_device_label.empty()
                                                           ? c.p1_mouse_device_id
                                                           : c.p1_mouse_device_label));
    p2_dev_label->setText(c.p2_mouse_device_id.empty()
                              ? tr("Unbound")
                              : QString::fromStdString(c.p2_mouse_device_label.empty()
                                                           ? c.p2_mouse_device_id
                                                           : c.p2_mouse_device_label));
    p2_sens_spin->setValue(c.p2_sens);
    either_recenter_check->setChecked(c.either_recenter_on_return);
    jc2_sens_spin->setValue(c.p1_jc2_sens);
    pc_sens_spin->setValue(c.p1_pc_sens);
    sens_x_spin->setValue(c.p1_sens_x);
    sens_y_spin->setValue(c.p1_sens_y);
    inv_x_check->setChecked(c.p1_invert_x);
    inv_y_check->setChecked(c.p1_invert_y);
    aspect_lock_check->setChecked(c.p1_aspect_ratio_lock);
    deadzone_spin->setValue(static_cast<double>(c.p1_deadzone));
    max_yaw_spin->setValue(static_cast<double>(c.max_yaw_deg));
    max_pitch_spin->setValue(static_cast<double>(c.max_pitch_deg));
    margin_x_spin->setValue(static_cast<double>(c.edge_margin_x_deg));
    margin_y_spin->setValue(static_cast<double>(c.edge_margin_y_deg));
    recenter_ms_spin->setValue(c.recenter_hold_ms);
    auto_recenter_check->setChecked(c.p1_auto_recenter_on_mouse_enter);
    handheld_touch_check->setChecked(c.p1_handheld_touch_mode);
    preset_combo->setCurrentIndex(static_cast<int>(c.p1_button_preset));
    swap_js_check->setChecked(c.p1_swap_jump_shoot);
    three_btn_check->setChecked(c.p1_three_button_mouse_mode);
    mouse5_combo->setCurrentIndex(static_cast<int>(c.p1_mouse5_action));
    gl_combo->setCurrentIndex(static_cast<int>(c.gl_action));
    gr_combo->setCurrentIndex(static_cast<int>(c.gr_action));
    slerp_ms_spin->setValue(c.handoff_slerp_ms);
    liftoff_ms_spin->setValue(c.liftoff_suppress_ms);
    debounce_ms_spin->setValue(c.auto_mouse_debounce_ms);
    left_jc_imu_check->setChecked(c.p1_left_jc_imu_fallback);
    left_jc_inv_roll_check->setChecked(c.p1_left_jc_tilt_invert_roll);
    left_jc_inv_pitch_check->setChecked(c.p1_left_jc_tilt_invert_pitch);
    desk_mode_check->setChecked(c.rumble_mouse_desk_mode);
    desk_lo_spin->setValue(static_cast<double>(c.rumble_mouse_low_band_scale));
    desk_hi_spin->setValue(static_cast<double>(c.rumble_mouse_high_band_scale));
    fold_r2l_check->setChecked(c.rumble_fold_right_to_left);
    follow_either_check->setChecked(c.rumble_follow_either_target);
    p1_gain_spin->setValue(c.rumble_p1_gain);
    p2_gain_spin->setValue(c.rumble_p2_gain);
    low_trim_spin->setValue(c.rumble_low_punch_trim);
    high_trim_spin->setValue(c.rumble_high_crisp_trim);
    low_bat_throttle_check->setChecked(c.rumble_low_battery_throttle);
    led_flash_check->setChecked(c.led_flash_on_swap);
    chime_bind_check->setChecked(c.chime_on_slot_bind);
    chime_swap_check->setChecked(c.chime_on_swap);
    overlay_check->setChecked(c.show_calibration_overlay);
    toast_check->setChecked(c.show_hud_toasts);
    loading_ui = false;
    const bool dup = draft.HasDuplicateCoopDevice();
    status_warn_label->setVisible(dup);
    if (dup) {
        status_warn_label->setText(
            tr("Warning: Dual Co-op cannot bind the same physical mouse to both P1 and P2."));
    }
    RefreshHardwareBadges();
}

Common::Input::GalaxyMouseConfig ConfigureGalaxyMouse::ReadFromUi() const {
    Common::Input::GalaxyMouseConfig c = draft;
    c.routing_mode = static_cast<Common::Input::GalaxyRoutingMode>(routing_combo->currentIndex());
    c.p2_sens = p2_sens_spin->value();
    c.either_recenter_on_return = either_recenter_check->isChecked();
    c.p1_jc2_sens = jc2_sens_spin->value();
    c.p1_pc_sens = pc_sens_spin->value();
    c.p1_sens_x = sens_x_spin->value();
    c.p1_sens_y = sens_y_spin->value();
    c.p1_invert_x = inv_x_check->isChecked();
    c.p1_invert_y = inv_y_check->isChecked();
    c.p1_aspect_ratio_lock = aspect_lock_check->isChecked();
    c.p1_deadzone = static_cast<f32>(deadzone_spin->value());
    c.max_yaw_deg = static_cast<f32>(max_yaw_spin->value());
    c.max_pitch_deg = static_cast<f32>(max_pitch_spin->value());
    c.edge_margin_x_deg = static_cast<f32>(margin_x_spin->value());
    c.edge_margin_y_deg = static_cast<f32>(margin_y_spin->value());
    c.recenter_hold_ms = recenter_ms_spin->value();
    c.p1_auto_recenter_on_mouse_enter = auto_recenter_check->isChecked();
    c.p1_handheld_touch_mode = handheld_touch_check->isChecked();
    c.p1_button_preset =
        static_cast<Common::Input::GalaxyButtonPreset>(preset_combo->currentIndex());
    c.p1_swap_jump_shoot = swap_js_check->isChecked();
    c.p1_three_button_mouse_mode = three_btn_check->isChecked();
    c.p1_mouse5_action =
        static_cast<Common::Input::GalaxyMouse5Action>(mouse5_combo->currentIndex());
    c.gl_action = static_cast<Common::Input::GalaxyGripAction>(gl_combo->currentIndex());
    c.gr_action = static_cast<Common::Input::GalaxyGripAction>(gr_combo->currentIndex());
    c.handoff_slerp_ms = slerp_ms_spin->value();
    c.liftoff_suppress_ms = liftoff_ms_spin->value();
    c.auto_mouse_debounce_ms = debounce_ms_spin->value();
    c.p1_left_jc_imu_fallback = left_jc_imu_check->isChecked();
    c.p1_left_jc_tilt_invert_roll = left_jc_inv_roll_check->isChecked();
    c.p1_left_jc_tilt_invert_pitch = left_jc_inv_pitch_check->isChecked();
    c.rumble_mouse_desk_mode = desk_mode_check->isChecked();
    c.rumble_mouse_low_band_scale = static_cast<f32>(desk_lo_spin->value());
    c.rumble_mouse_high_band_scale = static_cast<f32>(desk_hi_spin->value());
    c.rumble_fold_right_to_left = fold_r2l_check->isChecked();
    c.rumble_follow_either_target = follow_either_check->isChecked();
    c.rumble_p1_gain = p1_gain_spin->value();
    c.rumble_p2_gain = p2_gain_spin->value();
    c.rumble_low_punch_trim = low_trim_spin->value();
    c.rumble_high_crisp_trim = high_trim_spin->value();
    c.rumble_low_battery_throttle = low_bat_throttle_check->isChecked();
    c.led_flash_on_swap = led_flash_check->isChecked();
    c.chime_on_slot_bind = chime_bind_check->isChecked();
    c.chime_on_swap = chime_swap_check->isChecked();
    c.show_calibration_overlay = overlay_check->isChecked();
    c.show_hud_toasts = toast_check->isChecked();
    return c;
}

void ConfigureGalaxyMouse::LiveSync() {
    if (loading_ui) {
        return;
    }
    draft = ReadFromUi();
    const bool dup = draft.HasDuplicateCoopDevice();
    status_warn_label->setVisible(dup);
    if (dup) {
        status_warn_label->setText(
            tr("Warning: Dual Co-op cannot bind the same physical mouse to both P1 and P2."));
    }
    Common::Input::GalaxyMouseModule::Instance().SetConfig(draft);
    if (draft.routing_mode != Common::Input::GalaxyRoutingMode::Off) {
        InputCommon::RawMouseManager::Instance().Start();
    }
}

void ConfigureGalaxyMouse::BeginBind(Common::Input::GalaxySwapTarget target) {
    if (binding_active) {
        InputCommon::RawMouseManager::Instance().CancelBindCapture();
        return;
    }
    binding_active = true;
    auto* btn = (target == Common::Input::GalaxySwapTarget::Player1) ? p1_bind_btn : p2_bind_btn;
    btn->setText(tr("Move mouse now... (5s)"));

    const auto cb_mtx = callback_mutex;
    const auto cb_alive = callback_alive;
    InputCommon::RawMouseManager::Instance().StartBindCapture(
        5000u, [this, cb_mtx, cb_alive, target, btn](const InputCommon::RawMouseBindResult& res) {
            std::scoped_lock lk{*cb_mtx};
            if (!*cb_alive) {
                return;
            }
            const bool bound = res.bound;
            const std::string dev_id = res.device.device_id;
            const std::string disp = res.device.display_name;
            QMetaObject::invokeMethod(
                this,
                [this, cb_mtx, cb_alive, target, btn, bound, dev_id, disp] {
                    {
                        std::scoped_lock inner_lk{*cb_mtx};
                        if (!*cb_alive) {
                            return;
                        }
                    }
                    binding_active = false;
                    btn->setText(tr("Move Mouse to Bind"));
                    if (!bound || dev_id.empty()) {
                        return;
                    }
                    std::string err;
                    Common::Input::GalaxyMouseModule::Instance().SetConfig(ReadFromUi());
                    if (!Common::Input::GalaxyMouseModule::Instance().TryBindDevice(
                            target, dev_id, disp, err)) {
                        status_warn_label->setVisible(true);
                        status_warn_label->setText(QString::fromStdString(err));
                        return;
                    }
                    status_warn_label->setVisible(false);
                    if (target == Common::Input::GalaxySwapTarget::Player1) {
                        draft.p1_mouse_device_id = dev_id;
                        draft.p1_mouse_device_label = disp;
                        p1_dev_label->setText(QString::fromStdString(disp));
                    } else {
                        draft.p2_mouse_device_id = dev_id;
                        draft.p2_mouse_device_label = disp;
                        p2_dev_label->setText(QString::fromStdString(disp));
                    }
                    LiveSync();
                },
                Qt::QueuedConnection);
        });
}

void ConfigureGalaxyMouse::RefreshHardwareBadges() {
    auto& g = Common::Input::GalaxyMouseModule::Instance();
    const auto b1l = g.GetSlotBattery(Common::Input::GalaxySlotKind::P1Left);
    const auto b1r = g.GetSlotBattery(Common::Input::GalaxySlotKind::P1Right);
    const auto b2 = g.GetSlotBattery(Common::Input::GalaxySlotKind::P2CoStar);
    battery_label->setText(
        QStringLiteral("%1 | %2 | %3")
            .arg(FormatBatteryBadge("P1 Left", b1l))
            .arg(FormatBatteryBadge("P1 Right", b1r))
            .arg(FormatBatteryBadge("P2 Co-Star", b2)));
}

void ConfigureGalaxyMouse::CopyToOtherGalaxyTitle() {
    const u64 target_tid = Common::Input::IsGalaxy1TitleId(title_id)
                               ? Common::Input::kGalaxy2BaseTitleId
                               : Common::Input::kGalaxy1BaseTitleId;
    const QString tid_hex =
        QStringLiteral("%1").arg(target_tid, 16, 16, QLatin1Char{'0'}).toUpper();
    const std::string serialized = ReadFromUi().Serialize();
    const auto ini_path = Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir) / "custom" /
                          Common::FS::ToU8String(tid_hex.toStdString() + ".ini");
    if (!Common::FS::CreateParentDirs(ini_path)) {
        QMessageBox::warning(this, tr("Copy Failed"),
                             tr("Could not create custom config directory."));
        return;
    }

    CSimpleIniA ini;
    ini.SetUnicode(true);
    ini.SetSpaces(false);
    FILE* fp = nullptr;
#ifdef _WIN32
    _wfopen_s(&fp, ini_path.c_str(), L"rb, ccs=UTF-8");
#else
    fp = std::fopen(ini_path.c_str(), "rb");
#endif
    if (fp != nullptr) {
        ini.LoadFile(fp);
        std::fclose(fp);
    }

    const char* const section = Settings::TranslateCategory(Settings::Category::Controls);
    ini.SetValue(section, "galaxy_mouse_config\\use_global", "false");
    ini.SetValue(section, "galaxy_mouse_config\\default", "false");
    ini.SetValue(section, "galaxy_mouse_config", serialized.c_str());

    std::string contents;
    if (ini.Save(contents, false) < 0) {
        QMessageBox::warning(this, tr("Copy Failed"), tr("Failed to serialize INI data."));
        return;
    }
    const QString qpath =
        QString::fromStdString(Common::FS::PathToUTF8String(ini_path));
    QSaveFile out(qpath);
    if (!out.open(QIODevice::WriteOnly) ||
        out.write(contents.data(), static_cast<qint64>(contents.size())) !=
            static_cast<qint64>(contents.size()) ||
        !out.commit()) {
        QMessageBox::warning(this, tr("Copy Failed"),
                             tr("Could not write settings to %1.").arg(qpath));
        return;
    }
    QMessageBox::information(
        this, tr("Galaxy Mouse Settings Copied"),
        tr("Copied Galaxy Mouse & Co-op settings to %1.").arg(tid_hex));
}

void ConfigureGalaxyMouse::ResetDefaults() {
    Common::Input::GalaxyMouseConfig def{};
    LoadFromConfig(def);
    LiveSync();
}

void ConfigureGalaxyMouse::ApplyConfiguration() {
    accepted_changes = true;
    draft = ReadFromUi();
    original_config = draft;
    Settings::values.galaxy_mouse_config.SetGlobal(false);
    Settings::values.galaxy_mouse_config.SetValue(draft.Serialize());
    Common::Input::GalaxyMouseModule::Instance().SetConfig(draft);
    if (draft.routing_mode != Common::Input::GalaxyRoutingMode::Off) {
        InputCommon::RawMouseManager::Instance().Start();
    }
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::ApplySwitch2LiveSettings();
#endif
}
