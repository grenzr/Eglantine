// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/configuration/configure_switch2_mouse.h"

#include <algorithm>
#include <cmath>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "common/galaxy_mouse.h"
#include "common/settings.h"
#include "input_common/drivers/raw_mouse_win.h"
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
#include "input_common/drivers/switch2_native.h"
#endif

Switch2MousePadPreview::Switch2MousePadPreview(QColor accent_color, QWidget* parent)
    : QWidget(parent), accent(accent_color) {
    setMinimumSize(140, 88);
    setMaximumHeight(96);
    setToolTip(tr("Live tracking preview (double-click to recenter)"));
}

void Switch2MousePadPreview::FeedTelemetry(const Common::Input::MouseSlotLiveTelemetry& telemetry) {
    is_connected = telemetry.connected;
    is_active = telemetry.on_surface;
    last_dx = telemetry.recent_dx;
    last_dy = telemetry.recent_dy;
    if (telemetry.recent_dx != 0 || telemetry.recent_dy != 0) {
        norm_pos.setX(std::clamp(norm_pos.x() + static_cast<double>(telemetry.recent_dx) / 360.0,
                                 0.04, 0.96));
        norm_pos.setY(std::clamp(norm_pos.y() + static_cast<double>(telemetry.recent_dy) / 240.0,
                                 0.06, 0.94));
        pulse_ticks = 8;
    } else if (pulse_ticks > 0) {
        --pulse_ticks;
    }
    update();
}

void Switch2MousePadPreview::ResetPosition() {
    norm_pos = QPointF{0.5, 0.5};
    pulse_ticks = 0;
    update();
}

void Switch2MousePadPreview::mouseDoubleClickEvent(QMouseEvent* event) {
    ResetPosition();
    QWidget::mouseDoubleClickEvent(event);
}

void Switch2MousePadPreview::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF r = rect().adjusted(1, 1, -1, -1);
    p.setPen(QPen(QColor(90, 96, 110), 1.0));
    p.setBrush(QColor(22, 25, 32));
    p.drawRoundedRect(r, 6.0, 6.0);

    p.setPen(QPen(QColor(55, 62, 74), 1.0, Qt::DashLine));
    p.drawLine(QPointF(r.center().x(), r.top() + 4.0), QPointF(r.center().x(), r.bottom() - 4.0));
    p.drawLine(QPointF(r.left() + 4.0, r.center().y()), QPointF(r.right() - 4.0, r.center().y()));

    const QPointF dot(r.left() + norm_pos.x() * r.width(), r.top() + norm_pos.y() * r.height());
    QColor dot_color = is_active ? accent : QColor(125, 132, 145);
    if (pulse_ticks > 0) {
        QColor halo = dot_color;
        halo.setAlpha(40 + pulse_ticks * 16);
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(dot, 12.0, 12.0);
    }

    p.setPen(QPen(Qt::white, 1.5));
    p.setBrush(dot_color);
    p.drawEllipse(dot, 5.5, 5.5);

    p.setPen(is_active ? QColor(140, 235, 165) : QColor(150, 156, 168));
    QFont f = p.font();
    f.setPointSize(7);
    p.setFont(f);
    p.drawText(r.adjusted(6, 3, -6, -3), Qt::AlignLeft | Qt::AlignTop,
               is_active ? tr("ACTIVE") : (is_connected ? tr("IDLE") : tr("OFF")));
}

ConfigureSwitch2Mouse::ConfigureSwitch2Mouse(QWidget* parent, int initial_player)
    : QDialog(parent), callback_mutex{std::make_shared<std::mutex>()},
      callback_alive{std::make_shared<bool>(true)} {
    setWindowTitle(tr("Switch 2 Mouse Mode (Native Joy-Con 2 / Dual PC Mouse / Hybrid)"));
    resize(860, 640);

    auto& hub = Common::Input::JoyCon2MouseHub::Instance();
    original_configs = hub.GetAllSlotConfigs();
    const std::string saved = Settings::values.sw2_mouse_slots_config.GetValue();
    if (!saved.empty()) {
        original_configs = Common::Input::JoyCon2MouseHub::DeserializeSlotConfigs(saved);
    }
    draft_configs = original_configs;

    auto& raw_mgr = InputCommon::RawMouseManager::Instance();
    raw_was_running_before = raw_mgr.IsRunning();
    raw_mgr.Start();

    BuildUi(std::clamp(initial_player, 0, static_cast<int>(Players) - 1));
    LoadConfigsToUi(draft_configs);
    SyncDraftToHub();

    preview_timer = new QTimer(this);
    connect(preview_timer, &QTimer::timeout, this, &ConfigureSwitch2Mouse::RefreshLivePreview);
    preview_timer->start(16);
}

ConfigureSwitch2Mouse::~ConfigureSwitch2Mouse() {
    {
        std::scoped_lock lk{*callback_mutex};
        *callback_alive = false;
    }
    if (preview_timer != nullptr) {
        preview_timer->stop();
    }
    InputCommon::RawMouseManager::Instance().CancelBindCapture();
    if (!accepted_changes) {
        auto& hub = Common::Input::JoyCon2MouseHub::Instance();
        hub.SetAllSlotConfigs(original_configs);
        if (!raw_was_running_before && !hub.HasAnyRawPcMouseSlotConfigured() &&
            !Common::Input::GalaxyMouseModule::Instance().IsActiveForCurrentTitle()) {
            InputCommon::RawMouseManager::Instance().Stop();
        }
    }
}

void ConfigureSwitch2Mouse::BuildUi(int initial_player) {
    auto* root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto* banner = new QLabel(
        tr("Configure per-hand Switch 2 mouse sources for Players 1–4. Use <b>PC Mouse Only</b> "
           "with two separate physical USB/BT mice (Win32 Raw Input) for independent dual-mouse "
           "play, or <b>Hybrid</b> to pair PC mouse optical tracking with Joy-Con 1 / controller "
           "buttons, sticks, gyro, and rumble.<br>"
           "<i>Cursor Lock Safety:</i> Press <b>F9</b> in-game to toggle cursor lock, or "
           "<b>Esc / Alt+Tab</b> to immediately release the OS cursor."),
        this);
    banner->setWordWrap(true);
    root->addWidget(banner);

    tabs = new QTabWidget(this);
    const std::array<QString, Sides> side_titles{tr("Left Joy-Con Mouse"),
                                                 tr("Right Joy-Con Mouse")};
    const std::array<QColor, Sides> side_colors{QColor(56, 189, 248), QColor(251, 113, 133)};

    for (std::size_t p = 0; p < Players; ++p) {
        auto* page = new QWidget(tabs);
        auto* page_row = new QHBoxLayout(page);
        page_row->setSpacing(10);

        for (std::size_t s = 0; s < Sides; ++s) {
            auto& w = side_widgets[p][s];
            auto* box = new QGroupBox(side_titles[s], page);
            auto* vbox = new QVBoxLayout(box);
            vbox->setSpacing(6);

            auto* form = new QFormLayout;
            form->setSpacing(5);

            w.mode_combo = new QComboBox(box);
            w.mode_combo->addItems({
                tr("Disabled"),
                tr("Native Joy-Con 2 (1:1)"),
                tr("PC Mouse Only (Raw Input)"),
                tr("Hybrid: PC Mouse + Controller / Joy-Con 1"),
            });
            form->addRow(tr("Source:"), w.mode_combo);

            auto* bind_row = new QHBoxLayout;
            bind_row->setSpacing(4);
            w.bind_btn = new QPushButton(tr("Move Mouse to Bind (5s)"), box);
            w.clear_btn = new QPushButton(tr("Clear"), box);
            w.clear_btn->setMaximumWidth(64);
            bind_row->addWidget(w.bind_btn, 1);
            bind_row->addWidget(w.clear_btn);
            form->addRow(tr("PC Mouse:"), bind_row);

            w.device_label = new QLabel(tr("Any PC Mouse (Unbound)"), box);
            w.device_label->setWordWrap(true);
            form->addRow(tr("Bound Device:"), w.device_label);

            auto* sens_x_row = new QHBoxLayout;
            w.sens_x_slider = new QSlider(Qt::Horizontal, box);
            w.sens_x_slider->setRange(1, 1000);
            w.sens_x_label = new QLabel(QStringLiteral("100%"), box);
            w.sens_x_label->setMinimumWidth(42);
            sens_x_row->addWidget(w.sens_x_slider, 1);
            sens_x_row->addWidget(w.sens_x_label);
            form->addRow(tr("Sensitivity X:"), sens_x_row);

            auto* sens_y_row = new QHBoxLayout;
            w.sens_y_slider = new QSlider(Qt::Horizontal, box);
            w.sens_y_slider->setRange(1, 1000);
            w.sens_y_label = new QLabel(QStringLiteral("100%"), box);
            w.sens_y_label->setMinimumWidth(42);
            w.link_xy_check = new QCheckBox(tr("Link"), box);
            sens_y_row->addWidget(w.sens_y_slider, 1);
            sens_y_row->addWidget(w.sens_y_label);
            sens_y_row->addWidget(w.link_xy_check);
            form->addRow(tr("Sensitivity Y:"), sens_y_row);

            auto* rot_row = new QHBoxLayout;
            w.rot_slider = new QSlider(Qt::Horizontal, box);
            w.rot_slider->setRange(-180, 180);
            w.rot_spin = new QSpinBox(box);
            w.rot_spin->setRange(-180, 180);
            w.rot_spin->setSuffix(QStringLiteral("°"));
            rot_row->addWidget(w.rot_slider, 1);
            rot_row->addWidget(w.rot_spin);
            form->addRow(tr("Axis Rotation:"), rot_row);

            auto* inv_row = new QHBoxLayout;
            w.invert_x_check = new QCheckBox(tr("Invert X"), box);
            w.invert_y_check = new QCheckBox(tr("Invert Y"), box);
            inv_row->addWidget(w.invert_x_check);
            inv_row->addWidget(w.invert_y_check);
            inv_row->addStretch(1);
            form->addRow(tr("Invert Axes:"), inv_row);

            w.activation_combo = new QComboBox(box);
            w.activation_combo->addItems({
                tr("Always Active (Force Mouse Mode)"),
                tr("Auto on Mouse Motion"),
                tr("Toggle (F9 Hotkey)"),
            });
            form->addRow(tr("Activation:"), w.activation_combo);

            w.timeout_spin = new QSpinBox(box);
            w.timeout_spin->setRange(50, 30000);
            w.timeout_spin->setSingleStep(100);
            w.timeout_spin->setSuffix(tr(" ms"));
            form->addRow(tr("Motion Timeout:"), w.timeout_spin);

            vbox->addLayout(form);

            w.spoof_imu_check =
                new QCheckBox(tr("Spoof Joy-Con 2 rail-down IMU orientation when active"), box);
            w.spoof_imu_check->setToolTip(
                tr("Overrides accelerometer gravity vector to match a Joy-Con 2 resting on its "
                   "SL/SR rail while keeping real controller gyro intact. Recommended for taped "
                   "Joy-Con 1 hybrid mounts."));
            vbox->addWidget(w.spoof_imu_check);

            w.map_buttons_check =
                new QCheckBox(tr("Map PC mouse buttons to Joy-Con (LMB/RMB/MMB/Side/Wheel)"), box);
            w.map_buttons_check->setToolTip(
                tr("LMB -> L/R, RMB -> ZL/ZR, Middle -> Stick Click, X1/X2 -> SL/SR, Wheel -> "
                   "Stick Y. Enable for PC Mouse Only; usually disable for Hybrid with Joy-Con 1."));
            vbox->addWidget(w.map_buttons_check);

            w.preview = new Switch2MousePadPreview(side_colors[s], box);
            vbox->addWidget(w.preview);

            w.telemetry_label = new QLabel(tr("Live: dX 0, dY 0"), box);
            vbox->addWidget(w.telemetry_label);

            page_row->addWidget(box, 1);

            connect(w.mode_combo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                    [this, p, s](int idx) {
                        const auto new_mode =
                            static_cast<Common::Input::MouseSlotMode>(std::clamp(idx, 0, 3));
                        auto& sw = side_widgets[p][s];
                        if (new_mode == Common::Input::MouseSlotMode::PcMouseOnly) {
                            QSignalBlocker b1(sw.map_buttons_check);
                            QSignalBlocker b2(sw.spoof_imu_check);
                            sw.map_buttons_check->setChecked(true);
                            sw.spoof_imu_check->setChecked(true);
                        } else if (new_mode == Common::Input::MouseSlotMode::HybridController) {
                            QSignalBlocker b1(sw.map_buttons_check);
                            QSignalBlocker b2(sw.spoof_imu_check);
                            sw.map_buttons_check->setChecked(false);
                            sw.spoof_imu_check->setChecked(true);
                        }
                        UpdateSideEnabledState(p, s);
                        SyncDraftToHub();
                    });

            connect(w.bind_btn, &QPushButton::clicked, this, [this, p, s] { BeginMouseBind(p, s); });
            connect(w.clear_btn, &QPushButton::clicked, this, [this, p, s] {
                draft_configs[p][s].device_id.clear();
                draft_configs[p][s].device_label.clear();
                side_widgets[p][s].device_label->setText(tr("Any PC Mouse (Unbound)"));
                SyncDraftToHub();
            });

            connect(w.sens_x_slider, &QSlider::valueChanged, this, [this, p, s](int val) {
                auto& sw = side_widgets[p][s];
                sw.sens_x_label->setText(QStringLiteral("%1%").arg(val));
                if (sw.link_xy_check->isChecked() && sw.sens_y_slider->value() != val) {
                    QSignalBlocker b(sw.sens_y_slider);
                    sw.sens_y_slider->setValue(val);
                    sw.sens_y_label->setText(QStringLiteral("%1%").arg(val));
                }
                SyncDraftToHub();
            });

            connect(w.sens_y_slider, &QSlider::valueChanged, this, [this, p, s](int val) {
                auto& sw = side_widgets[p][s];
                sw.sens_y_label->setText(QStringLiteral("%1%").arg(val));
                if (sw.link_xy_check->isChecked() && sw.sens_x_slider->value() != val) {
                    QSignalBlocker b(sw.sens_x_slider);
                    sw.sens_x_slider->setValue(val);
                    sw.sens_x_label->setText(QStringLiteral("%1%").arg(val));
                }
                SyncDraftToHub();
            });

            connect(w.rot_slider, &QSlider::valueChanged, this, [this, p, s](int val) {
                auto& sw = side_widgets[p][s];
                if (sw.rot_spin->value() != val) {
                    QSignalBlocker b(sw.rot_spin);
                    sw.rot_spin->setValue(val);
                }
                SyncDraftToHub();
            });

            connect(w.rot_spin, qOverload<int>(&QSpinBox::valueChanged), this,
                    [this, p, s](int val) {
                        auto& sw = side_widgets[p][s];
                        if (sw.rot_slider->value() != val) {
                            QSignalBlocker b(sw.rot_slider);
                            sw.rot_slider->setValue(val);
                        }
                        SyncDraftToHub();
                    });

            const auto sync_now = [this] { SyncDraftToHub(); };
            connect(w.invert_x_check, &QCheckBox::toggled, this, sync_now);
            connect(w.invert_y_check, &QCheckBox::toggled, this, sync_now);
            connect(w.activation_combo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                    [this, p, s](int) {
                        UpdateSideEnabledState(p, s);
                        SyncDraftToHub();
                    });
            connect(w.timeout_spin, qOverload<int>(&QSpinBox::valueChanged), this, sync_now);
            connect(w.spoof_imu_check, &QCheckBox::toggled, this, sync_now);
            connect(w.map_buttons_check, &QCheckBox::toggled, this, sync_now);
        }

        tabs->addTab(page, tr("Player %1").arg(static_cast<int>(p) + 1));
    }
    tabs->setCurrentIndex(initial_player);
    root->addWidget(tabs, 1);

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::RestoreDefaults | QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this,
            &ConfigureSwitch2Mouse::RestoreDefaults);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        ApplyConfiguration();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

void ConfigureSwitch2Mouse::LoadConfigsToUi(
    const std::array<std::array<Common::Input::MouseSlotConfig, Sides>, Players>& configs) {
    draft_configs = configs;
    for (std::size_t p = 0; p < Players; ++p) {
        for (std::size_t s = 0; s < Sides; ++s) {
            const auto& c = configs[p][s];
            auto& w = side_widgets[p][s];
            QSignalBlocker b1(w.mode_combo);
            QSignalBlocker b2(w.sens_x_slider);
            QSignalBlocker b3(w.sens_y_slider);
            QSignalBlocker b4(w.link_xy_check);
            QSignalBlocker b5(w.rot_slider);
            QSignalBlocker b6(w.rot_spin);
            QSignalBlocker b7(w.invert_x_check);
            QSignalBlocker b8(w.invert_y_check);
            QSignalBlocker b9(w.activation_combo);
            QSignalBlocker b10(w.timeout_spin);
            QSignalBlocker b11(w.spoof_imu_check);
            QSignalBlocker b12(w.map_buttons_check);

            w.mode_combo->setCurrentIndex(std::clamp(static_cast<int>(c.mode), 0, 3));
            if (c.device_id.empty()) {
                w.device_label->setText(tr("Any PC Mouse (Unbound)"));
            } else {
                const QString lbl = c.device_label.empty()
                                        ? QString::fromStdString(c.device_id)
                                        : QString::fromStdString(c.device_label);
                w.device_label->setText(lbl);
            }
            w.sens_x_slider->setValue(std::clamp(c.sensitivity_x, 1, 1000));
            w.sens_x_label->setText(QStringLiteral("%1%").arg(c.sensitivity_x));
            w.sens_y_slider->setValue(std::clamp(c.sensitivity_y, 1, 1000));
            w.sens_y_label->setText(QStringLiteral("%1%").arg(c.sensitivity_y));
            w.link_xy_check->setChecked(c.sensitivity_x == c.sensitivity_y);
            w.rot_slider->setValue(std::clamp(c.rotation_deg, -180, 180));
            w.rot_spin->setValue(std::clamp(c.rotation_deg, -180, 180));
            w.invert_x_check->setChecked(c.invert_x);
            w.invert_y_check->setChecked(c.invert_y);
            w.activation_combo->setCurrentIndex(
                std::clamp(static_cast<int>(c.activation_mode), 0, 2));
            w.timeout_spin->setValue(std::clamp(c.motion_timeout_ms, 50, 30000));
            w.spoof_imu_check->setChecked(c.spoof_rail_imu);
            w.map_buttons_check->setChecked(c.map_pc_buttons);
            UpdateSideEnabledState(p, s);
        }
    }
}

std::array<std::array<Common::Input::MouseSlotConfig, ConfigureSwitch2Mouse::Sides>,
           ConfigureSwitch2Mouse::Players>
ConfigureSwitch2Mouse::ReadConfigsFromUi() const {
    auto out = draft_configs;
    for (std::size_t p = 0; p < Players; ++p) {
        for (std::size_t s = 0; s < Sides; ++s) {
            const auto& w = side_widgets[p][s];
            auto& c = out[p][s];
            c.mode = static_cast<Common::Input::MouseSlotMode>(
                std::clamp(w.mode_combo->currentIndex(), 0, 3));
            c.sensitivity_x = w.sens_x_slider->value();
            c.sensitivity_y = w.sens_y_slider->value();
            c.rotation_deg = w.rot_spin->value();
            c.invert_x = w.invert_x_check->isChecked();
            c.invert_y = w.invert_y_check->isChecked();
            c.activation_mode = static_cast<Common::Input::MouseActivationMode>(
                std::clamp(w.activation_combo->currentIndex(), 0, 2));
            c.motion_timeout_ms = w.timeout_spin->value();
            c.spoof_rail_imu = w.spoof_imu_check->isChecked();
            c.map_pc_buttons = w.map_buttons_check->isChecked();
        }
    }
    return out;
}

void ConfigureSwitch2Mouse::SyncDraftToHub() {
    draft_configs = ReadConfigsFromUi();
    Common::Input::JoyCon2MouseHub::Instance().SetAllSlotConfigs(draft_configs);
}

void ConfigureSwitch2Mouse::UpdateSideEnabledState(std::size_t player, std::size_t side) {
    const auto& w = side_widgets[player][side];
    const auto mode = static_cast<Common::Input::MouseSlotMode>(w.mode_combo->currentIndex());
    const bool raw_pc = mode == Common::Input::MouseSlotMode::PcMouseOnly ||
                        mode == Common::Input::MouseSlotMode::HybridController;
    const bool auto_motion =
        static_cast<Common::Input::MouseActivationMode>(w.activation_combo->currentIndex()) ==
        Common::Input::MouseActivationMode::AutoOnMotion;

    w.bind_btn->setEnabled(raw_pc && !binding_active);
    w.clear_btn->setEnabled(raw_pc && !binding_active);
    w.device_label->setEnabled(raw_pc);
    w.sens_x_slider->setEnabled(raw_pc);
    w.sens_y_slider->setEnabled(raw_pc);
    w.link_xy_check->setEnabled(raw_pc);
    w.rot_slider->setEnabled(raw_pc);
    w.rot_spin->setEnabled(raw_pc);
    w.invert_x_check->setEnabled(raw_pc);
    w.invert_y_check->setEnabled(raw_pc);
    w.activation_combo->setEnabled(raw_pc);
    w.timeout_spin->setEnabled(raw_pc && auto_motion);
    w.spoof_imu_check->setEnabled(raw_pc);
    w.map_buttons_check->setEnabled(raw_pc);
}

void ConfigureSwitch2Mouse::BeginMouseBind(std::size_t player, std::size_t side) {
    if (binding_active) {
        InputCommon::RawMouseManager::Instance().CancelBindCapture();
        return;
    }
    binding_active = true;
    binding_player = player;
    binding_side = side;
    for (std::size_t p = 0; p < Players; ++p) {
        for (std::size_t s = 0; s < Sides; ++s) {
            UpdateSideEnabledState(p, s);
        }
    }
    side_widgets[player][side].bind_btn->setEnabled(true);
    side_widgets[player][side].bind_btn->setText(tr("Move physical mouse now... (5s)"));

    const auto cb_mtx = callback_mutex;
    const auto cb_alive = callback_alive;
    InputCommon::RawMouseManager::Instance().StartBindCapture(
        5000u, [this, cb_mtx, cb_alive, player, side](const InputCommon::RawMouseBindResult& res) {
            std::scoped_lock lk{*cb_mtx};
            if (!*cb_alive) {
                return;
            }
            const bool bound = res.bound;
            const std::string dev_id = res.device.device_id;
            const std::string disp = res.device.display_name;
            QMetaObject::invokeMethod(
                this,
                [this, cb_mtx, cb_alive, player, side, bound, dev_id, disp] {
                    {
                        std::scoped_lock inner_lk{*cb_mtx};
                        if (!*cb_alive) {
                            return;
                        }
                    }
                    FinishMouseBind(player, side, bound, dev_id, disp);
                },
                Qt::QueuedConnection);
        });
}

void ConfigureSwitch2Mouse::FinishMouseBind(std::size_t player, std::size_t side, bool bound,
                                            const std::string& device_id,
                                            const std::string& display_name) {
    binding_active = false;
    side_widgets[player][side].bind_btn->setText(tr("Move Mouse to Bind (5s)"));
    if (bound && !device_id.empty()) {
        draft_configs[player][side].device_id = device_id;
        draft_configs[player][side].device_label = display_name;
        side_widgets[player][side].device_label->setText(QString::fromStdString(display_name));
        side_widgets[player][side].preview->ResetPosition();
        SyncDraftToHub();
    }
    for (std::size_t p = 0; p < Players; ++p) {
        for (std::size_t s = 0; s < Sides; ++s) {
            UpdateSideEnabledState(p, s);
        }
    }
}

void ConfigureSwitch2Mouse::RefreshLivePreview() {
    auto& hub = Common::Input::JoyCon2MouseHub::Instance();
    const std::size_t p = static_cast<std::size_t>(std::clamp(tabs->currentIndex(), 0, 3));
    for (std::size_t s = 0; s < Sides; ++s) {
        const auto t = hub.PollSlotTelemetryForUi(p, static_cast<int>(s));
        auto& w = side_widgets[p][s];
        w.preview->FeedTelemetry(t);
        w.telemetry_label->setText(
            tr("Live: dX %1, dY %2 | Btns 0x%3 | %4")
                .arg(t.recent_dx)
                .arg(t.recent_dy)
                .arg(QString::number(t.buttons, 16).toUpper())
                .arg(t.on_surface ? tr("On Surface") : tr("Idle")));
    }
    if (binding_active) {
        const u32 rem_s =
            (InputCommon::RawMouseManager::Instance().GetBindCaptureRemainingMs() + 999u) / 1000u;
        side_widgets[binding_player][binding_side].bind_btn->setText(
            tr("Move physical mouse now... (%1s)").arg(rem_s));
    }
}

void ConfigureSwitch2Mouse::RestoreDefaults() {
    std::array<std::array<Common::Input::MouseSlotConfig, Sides>, Players> defaults{};
    LoadConfigsToUi(defaults);
    SyncDraftToHub();
}

void ConfigureSwitch2Mouse::ApplyConfiguration() {
    accepted_changes = true;
    draft_configs = ReadConfigsFromUi();
    const std::string serialized =
        Common::Input::JoyCon2MouseHub::SerializeSlotConfigs(draft_configs);
    Settings::values.sw2_mouse_slots_config.SetValue(serialized);

    auto& hub = Common::Input::JoyCon2MouseHub::Instance();
    hub.SetAllSlotConfigs(draft_configs);
    if (hub.HasAnyRawPcMouseSlotConfigured() ||
        Common::Input::GalaxyMouseModule::Instance().IsActiveForCurrentTitle()) {
        InputCommon::RawMouseManager::Instance().Start();
    } else if (!raw_was_running_before) {
        InputCommon::RawMouseManager::Instance().Stop();
    }
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::ApplySwitch2LiveSettings();
#endif
}
