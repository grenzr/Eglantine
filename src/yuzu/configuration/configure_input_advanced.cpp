// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_input_advanced.h"

#include <algorithm>
#include <array>

#include <QColorDialog>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "common/joycon2_mouse.h"
#include "common/settings.h"
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
#include "input_common/drivers/raw_mouse_win.h"
#include "input_common/drivers/switch2_native.h"
#include "sw2_input_bridge.h"
#endif
#include "yuzu/configuration/configure_switch2.h"
#include "yuzu/configuration/configure_switch2_mouse.h"

ConfigureInputAdvanced::ConfigureInputAdvanced(Core::HID::HIDCore& hid_core_, QWidget* parent)
    : QmlTab(nullptr, parent), hid_core{hid_core_} {
    setAccessibleName(tr("Advanced"));
    LoadConfiguration();
    AddSearchItem(tr("Joy-Con Colors"), tr("Joycon Colors"),
                  tr("Customize left and right Joy-Con body and button colors"));
    const QString devices = tr("Emulated Devices");
    AddSearchItem(tr("Emulated Keyboard"), devices);
    AddSearchItem(tr("Emulated Mouse"), devices);
    AddSearchItem(tr("Touchscreen"), devices);
    AddSearchItem(tr("Debug Controller"), devices);
    AddSearchItem(tr("Ring Controller"), devices);
    AddSearchItem(tr("Infrared Camera"), devices);
    const QString other = tr("Other");
    AddSearchItem(tr("Emulate Analog with Keyboard Input"), other);
    AddSearchItem(tr("Enable UDP controllers"), other);
    AddSearchItem(tr("Controller navigation"), other);
    AddSearchItem(tr("Enable direct JoyCon driver"), other);
    AddSearchItem(tr("Enable direct Pro Controller driver"), other);
    AddSearchItem(tr("Use random Amiibo ID"), other);
    AddSearchItem(tr("Motion / Touch"), other);
    const QString switch2 = tr("Switch 2 Controllers");
    AddSearchItem(tr("Use Joy-Con 2 as a mouse"), switch2);
    AddSearchItem(tr("Mouse input"), switch2);
    AddSearchItem(tr("Mouse hand"), switch2);
    AddSearchItem(tr("Mouse sensitivity"), switch2);
    AddSearchItem(tr("Switch 2 Controllers"), switch2);

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureInputAdvanced.qml")));
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    sw2_status_timer_ = new QTimer(this);
    connect(sw2_status_timer_, &QTimer::timeout, this, &ConfigureInputAdvanced::RefreshSwitch2Status);
    sw2_status_timer_->start(500);
    RefreshSwitch2Status();
#endif
}

ConfigureInputAdvanced::~ConfigureInputAdvanced() = default;

bool ConfigureInputAdvanced::cameraAvailable() const {
#ifdef YUZU_USE_QT_MULTIMEDIA
    return true;
#else
    return false;
#endif
}

bool ConfigureInputAdvanced::isWindows() const {
#ifdef _WIN32
    return true;
#else
    return false;
#endif
}

bool ConfigureInputAdvanced::sw2Available() const {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    return true;
#else
    return false;
#endif
}

QVariantList ConfigureInputAdvanced::playerColors() const {
    QVariantList players;
    for (const auto& player : controllers_colors) {
        QVariantList colors;
        for (const QColor& color : player) {
            colors.push_back(color.name());
        }
        players.push_back(colors);
    }
    return players;
}

QString ConfigureInputAdvanced::playerColorAt(int player_index, int color_index) const {
    if (player_index < 0 || static_cast<std::size_t>(player_index) >= controllers_colors.size() ||
        color_index < 0 ||
        static_cast<std::size_t>(color_index) >= controllers_colors[0].size()) {
        return QStringLiteral("#f2f2f2");
    }
    return controllers_colors[static_cast<std::size_t>(player_index)]
                            [static_cast<std::size_t>(color_index)]
                                .name();
}

void ConfigureInputAdvanced::setPlayerColors(int player_index, const QVariantList& colors) {
    if (player_index < 0 || static_cast<std::size_t>(player_index) >= controllers_colors.size() ||
        colors.size() < 4) {
        return;
    }
    bool changed = false;
    for (int color_index = 0; color_index < 4; ++color_index) {
        const QColor color(colors[color_index].toString());
        if (!color.isValid()) {
            continue;
        }
        auto& target = controllers_colors[static_cast<std::size_t>(player_index)]
                                         [static_cast<std::size_t>(color_index)];
        if (target != color) {
            target = color;
            changed = true;
        }
    }
    if (changed) {
        ++player_colors_revision_;
        emit playerColorsChanged();
    }
}

void ConfigureInputAdvanced::chooseColor(int player_index, int button_index) {
    if (player_index < 0 || static_cast<std::size_t>(player_index) >= controllers_colors.size() ||
        button_index < 0 ||
        static_cast<std::size_t>(button_index) >= controllers_colors[0].size()) {
        return;
    }
    if (color_dialog_ != nullptr) {
        color_dialog_->close();
        color_dialog_->deleteLater();
        color_dialog_ = nullptr;
    }
    color_player_ = player_index;
    color_button_ = button_index;
    color_previous_ = controllers_colors[static_cast<std::size_t>(player_index)]
                                       [static_cast<std::size_t>(button_index)];
    auto* dialog = new QColorDialog(color_previous_, window());
    dialog->setOption(QColorDialog::DontUseNativeDialog, false);
    dialog->setModal(false);
    dialog->setWindowTitle(tr("Controller Color"));
    color_dialog_ = dialog;
    connect(dialog, &QColorDialog::currentColorChanged, this, [this](const QColor& color) {
        if (color_player_ < 0 || color_button_ < 0 || !color.isValid()) {
            return;
        }
        auto& target = controllers_colors[static_cast<std::size_t>(color_player_)]
                                         [static_cast<std::size_t>(color_button_)];
        if (target == color) {
            return;
        }
        target = color;
        ++player_colors_revision_;
        emit playerColorsChanged();
    });
    connect(dialog, &QColorDialog::rejected, this, [this] {
        if (color_player_ >= 0 && color_button_ >= 0) {
            auto& target = controllers_colors[static_cast<std::size_t>(color_player_)]
                                             [static_cast<std::size_t>(color_button_)];
            if (target != color_previous_) {
                target = color_previous_;
                ++player_colors_revision_;
                emit playerColorsChanged();
            }
        }
    });
    connect(dialog, &QColorDialog::finished, this, [this, dialog](int) {
        if (color_dialog_ == dialog) {
            color_dialog_ = nullptr;
            color_player_ = -1;
            color_button_ = -1;
        }
        dialog->deleteLater();
    });
    dialog->show();
}

void ConfigureInputAdvanced::setOption(const QString& key, bool value) {
    if (options_.contains(key) && options_.value(key).toBool() == value) {
        return;
    }
    options_.insert(key, value);
    emit optionsChanged();
}

void ConfigureInputAdvanced::setSw2Int(const QString& key, int value) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    int clamped = value;
    if (key == QStringLiteral("bleScanMode")) {
        clamped = std::clamp(value, 0, 2);
        Settings::values.sw2_ble_scan_mode.SetValue(clamped);
    } else if (key == QStringLiteral("pcCursorMode")) {
        clamped = std::clamp(value, 0, 1);
        Settings::values.switch2_pc_mouse_cursor_mode.SetValue(clamped);
        Common::Input::JoyCon2MouseHub::Instance().SetPcCursorMode(
            static_cast<Common::Input::PcMouseCursorMode>(clamped));
    } else if (key == QStringLiteral("mouseSensitivity")) {
        clamped = std::clamp(value, 1, 1000);
        Settings::values.sw2_mouse_sensitivity.SetValue(clamped);
        Common::Input::JoyCon2MouseHub::Instance().SetSensitivityPercent(clamped);
    } else if (key == QStringLiteral("liftoffThreshold")) {
        clamped = std::clamp(value, 100, 2500);
        Settings::values.sw2_mouse_liftoff_threshold.SetValue(clamped);
    } else if (key == QStringLiteral("stabilizer")) {
        clamped = std::clamp(value, 0, 2);
        Settings::values.sw2_mouse_stabilizer.SetValue(clamped);
    } else if (key == QStringLiteral("gyroMode")) {
        clamped = std::clamp(value, 0, 1);
        Settings::values.sw2_gyro_mode.SetValue(clamped);
    } else if (key == QStringLiteral("weakBoost")) {
        clamped = std::clamp(value, 0, 100);
        Settings::values.switch2_rumble_weak_boost.SetValue(clamped);
    } else if (key == QStringLiteral("jc2Strength")) {
        clamped = std::clamp(value, 0, 150);
        Settings::values.switch2_jc2_rumble_strength.SetValue(clamped);
    } else if (key == QStringLiteral("pro2Strength")) {
        clamped = std::clamp(value, 0, 150);
        Settings::values.switch2_pro2_rumble_strength.SetValue(clamped);
    } else if (key == QStringLiteral("mouseSource")) {
        clamped = std::clamp(value, 0, 3);
        Settings::values.switch2_mouse_source.SetValue(clamped);
        Common::Input::JoyCon2MouseHub::Instance().SetMouseSource(
            static_cast<Common::Input::MouseSource>(clamped));
    } else if (key == QStringLiteral("mouseHand")) {
        clamped = std::clamp(value, 0, 5);
        Settings::values.sw2_mouse_hand_override.SetValue(clamped);
        auto& hub = Common::Input::JoyCon2MouseHub::Instance();
        hub.SetHandOverride(static_cast<Common::Input::MouseHandOverride>(clamped));
        hub.SetSensorEnabled(
            Settings::values.sw2_mouse_enabled.GetValue() &&
            clamped != static_cast<int>(Common::Input::MouseHandOverride::Off));
    } else if (key == QStringLiteral("glAction")) {
        clamped = std::clamp(value, 0, 23);
        Settings::values.sw2_btn_gl_action.SetValue(clamped);
    } else if (key == QStringLiteral("grAction")) {
        clamped = std::clamp(value, 0, 23);
        Settings::values.sw2_btn_gr_action.SetValue(clamped);
    } else if (key == QStringLiteral("cAction")) {
        clamped = std::clamp(value, 0, 23);
        Settings::values.sw2_btn_c_action.SetValue(clamped);
    } else if (key == QStringLiteral("glChord")) {
        clamped = std::clamp(value, 0, 5);
        Settings::values.sw2_btn_gl_chord.SetValue(static_cast<u32>(clamped));
    } else if (key == QStringLiteral("grChord")) {
        clamped = std::clamp(value, 0, 5);
        Settings::values.sw2_btn_gr_chord.SetValue(static_cast<u32>(clamped));
    } else if (key == QStringLiteral("cChord")) {
        clamped = std::clamp(value, 0, 5);
        Settings::values.sw2_btn_c_chord.SetValue(static_cast<u32>(clamped));
    } else {
        return;
    }
    if (sw2_settings_.contains(key) && sw2_settings_.value(key).toInt() == clamped) {
        return;
    }
    sw2_settings_.insert(key, clamped);
    InputCommon::ApplySwitch2LiveSettings();
    emit sw2SettingsChanged();
#else
    (void)key;
    (void)value;
#endif
}

void ConfigureInputAdvanced::setSw2Bool(const QString& key, bool value) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    if (key == QStringLiteral("pcClickMap")) {
        Settings::values.switch2_pc_mouse_click_map.SetValue(value);
        Common::Input::JoyCon2MouseHub::Instance().SetPcClickMappingEnabled(value);
    } else if (key == QStringLiteral("pcWasdStick")) {
        Settings::values.switch2_pc_wasd_stick.SetValue(value);
        Common::Input::JoyCon2MouseHub::Instance().SetPcWasdEnabled(value);
    } else if (key == QStringLiteral("smoothing1000hz")) {
        Settings::values.sw2_mouse_smoothing_1000hz.SetValue(value);
    } else if (key == QStringLiteral("horizonLock")) {
        Settings::values.sw2_gyro_horizon_lock.SetValue(value);
    } else if (key == QStringLiteral("djgEnabled")) {
        Settings::values.sw2_djg_enabled.SetValue(value);
    } else if (key == QStringLiteral("bondToHost")) {
        Settings::values.sw2_bond_to_host.SetValue(value);
    } else if (key == QStringLiteral("mouseEnabled")) {
        Settings::values.sw2_mouse_enabled.SetValue(value);
        const auto hand = static_cast<Common::Input::MouseHandOverride>(
            std::clamp(Settings::values.sw2_mouse_hand_override.GetValue(), 0, 5));
        Common::Input::JoyCon2MouseHub::Instance().SetSensorEnabled(
            value && hand != Common::Input::MouseHandOverride::Off);
    } else {
        return;
    }
    if (sw2_settings_.contains(key) && sw2_settings_.value(key).toBool() == value) {
        return;
    }
    sw2_settings_.insert(key, value);
    InputCommon::ApplySwitch2LiveSettings();
    emit sw2SettingsChanged();
#else
    (void)key;
    (void)value;
#endif
}

void ConfigureInputAdvanced::ReloadSwitch2Controls() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    sw2_settings_ = {
        {QStringLiteral("bleScanMode"),
         std::clamp(Settings::values.sw2_ble_scan_mode.GetValue(), 0, 2)},
        {QStringLiteral("pcCursorMode"),
         std::clamp(Settings::values.switch2_pc_mouse_cursor_mode.GetValue(), 0, 1)},
        {QStringLiteral("pcClickMap"), Settings::values.switch2_pc_mouse_click_map.GetValue()},
        {QStringLiteral("pcWasdStick"), Settings::values.switch2_pc_wasd_stick.GetValue()},
        {QStringLiteral("mouseSensitivity"),
         std::clamp(Settings::values.sw2_mouse_sensitivity.GetValue(), 1, 1000)},
        {QStringLiteral("liftoffThreshold"),
         std::clamp(Settings::values.sw2_mouse_liftoff_threshold.GetValue(), 100, 2500)},
        {QStringLiteral("smoothing1000hz"), Settings::values.sw2_mouse_smoothing_1000hz.GetValue()},
        {QStringLiteral("stabilizer"),
         std::clamp(Settings::values.sw2_mouse_stabilizer.GetValue(), 0, 2)},
        {QStringLiteral("gyroMode"), std::clamp(Settings::values.sw2_gyro_mode.GetValue(), 0, 1)},
        {QStringLiteral("horizonLock"), Settings::values.sw2_gyro_horizon_lock.GetValue()},
        {QStringLiteral("djgEnabled"), Settings::values.sw2_djg_enabled.GetValue()},
        {QStringLiteral("weakBoost"),
         std::clamp(Settings::values.switch2_rumble_weak_boost.GetValue(), 0, 100)},
        {QStringLiteral("jc2Strength"),
         std::clamp(Settings::values.switch2_jc2_rumble_strength.GetValue(), 0, 150)},
        {QStringLiteral("pro2Strength"),
         std::clamp(Settings::values.switch2_pro2_rumble_strength.GetValue(), 0, 150)},
        {QStringLiteral("bondToHost"), Settings::values.sw2_bond_to_host.GetValue()},
        {QStringLiteral("mouseEnabled"), Settings::values.sw2_mouse_enabled.GetValue()},
        {QStringLiteral("mouseSource"),
         std::clamp(Settings::values.switch2_mouse_source.GetValue(), 0, 3)},
        {QStringLiteral("mouseHand"),
         std::clamp(Settings::values.sw2_mouse_hand_override.GetValue(), 0, 5)},
        {QStringLiteral("glAction"),
         std::clamp(Settings::values.sw2_btn_gl_action.GetValue(), 0, 23)},
        {QStringLiteral("grAction"),
         std::clamp(Settings::values.sw2_btn_gr_action.GetValue(), 0, 23)},
        {QStringLiteral("cAction"),
         std::clamp(Settings::values.sw2_btn_c_action.GetValue(), 0, 23)},
        {QStringLiteral("glChord"), std::clamp(
                                        static_cast<int>(Settings::values.sw2_btn_gl_chord.GetValue()),
                                        0, 5)},
        {QStringLiteral("grChord"), std::clamp(
                                        static_cast<int>(Settings::values.sw2_btn_gr_chord.GetValue()),
                                        0, 5)},
        {QStringLiteral("cChord"), std::clamp(
                                       static_cast<int>(Settings::values.sw2_btn_c_chord.GetValue()),
                                       0, 5)},
    };
    ReloadSwitch2MouseSlotControls();
    emit sw2SettingsChanged();
#endif
}

void ConfigureInputAdvanced::ReloadSwitch2MouseSlotControls() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    using namespace Common::Input;
    auto cfgs = JoyCon2MouseHub::Instance().GetAllSlotConfigs();
    const std::string saved = Settings::values.sw2_mouse_slots_config.GetValue();
    if (!saved.empty()) {
        cfgs = JoyCon2MouseHub::DeserializeSlotConfigs(saved);
    }
    const auto& cl = cfgs[0][0];
    const auto& cr = cfgs[0][1];
    int detected_preset = 0;
    if (cl.mode == MouseSlotMode::NativeJoyCon2 && cr.mode == MouseSlotMode::NativeJoyCon2) {
        detected_preset = 1;
    } else if (cl.mode == MouseSlotMode::Disabled && cr.mode == MouseSlotMode::PcMouseOnly) {
        detected_preset = 2;
    } else if (cl.mode == MouseSlotMode::PcMouseOnly && cr.mode == MouseSlotMode::PcMouseOnly) {
        detected_preset = 3;
    } else if (cl.mode == MouseSlotMode::Disabled &&
               cr.mode == MouseSlotMode::HybridController) {
        detected_preset = 4;
    } else if (cl.mode == MouseSlotMode::HybridController &&
               cr.mode == MouseSlotMode::HybridController) {
        detected_preset = 5;
    }
    const auto& ref_slot = cr.UsesRawPcMouse() ? cr : cl;
    sw2_mouse_slot_settings_ = {
        {QStringLiteral("preset"), detected_preset},
        {QStringLiteral("leftSensitivity"), std::clamp(cl.sensitivity_x, 1, 1000)},
        {QStringLiteral("rightSensitivity"), std::clamp(cr.sensitivity_x, 1, 1000)},
        {QStringLiteral("activation"),
         std::clamp(static_cast<int>(ref_slot.activation_mode), 0, 2)},
        {QStringLiteral("timeoutMs"), std::clamp(ref_slot.motion_timeout_ms, 50, 30000)},
        {QStringLiteral("spoofImu"), ref_slot.spoof_rail_imu},
    };
    emit sw2SettingsChanged();
#endif
}

void ConfigureInputAdvanced::applySw2MousePreset(int preset_index) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    using namespace Common::Input;
    auto& hub = JoyCon2MouseHub::Instance();
    auto cfgs = hub.GetAllSlotConfigs();
    const std::string saved = Settings::values.sw2_mouse_slots_config.GetValue();
    if (!saved.empty()) {
        cfgs = JoyCon2MouseHub::DeserializeSlotConfigs(saved);
    }

    auto reset_hand = [](MouseSlotConfig& c) {
        c.device_id.clear();
        c.device_label.clear();
        c.rotation_deg = 0;
        c.invert_x = false;
        c.invert_y = false;
    };

    switch (preset_index) {
    case 1:
        cfgs[0][0].mode = MouseSlotMode::NativeJoyCon2;
        cfgs[0][1].mode = MouseSlotMode::NativeJoyCon2;
        reset_hand(cfgs[0][0]);
        reset_hand(cfgs[0][1]);
        break;
    case 2:
        cfgs[0][0].mode = MouseSlotMode::Disabled;
        cfgs[0][1].mode = MouseSlotMode::PcMouseOnly;
        reset_hand(cfgs[0][1]);
        cfgs[0][1].activation_mode = MouseActivationMode::AlwaysActive;
        cfgs[0][1].spoof_rail_imu = true;
        cfgs[0][1].map_pc_buttons = true;
        break;
    case 3:
        cfgs[0][0].mode = MouseSlotMode::PcMouseOnly;
        cfgs[0][1].mode = MouseSlotMode::PcMouseOnly;
        cfgs[0][0].activation_mode = MouseActivationMode::AlwaysActive;
        cfgs[0][1].activation_mode = MouseActivationMode::AlwaysActive;
        cfgs[0][0].spoof_rail_imu = true;
        cfgs[0][1].spoof_rail_imu = true;
        cfgs[0][0].map_pc_buttons = true;
        cfgs[0][1].map_pc_buttons = true;
        break;
    case 4:
        cfgs[0][0].mode = MouseSlotMode::Disabled;
        cfgs[0][1].mode = MouseSlotMode::HybridController;
        reset_hand(cfgs[0][1]);
        cfgs[0][1].activation_mode = MouseActivationMode::AutoOnMotion;
        cfgs[0][1].motion_timeout_ms = 1000;
        cfgs[0][1].spoof_rail_imu = true;
        cfgs[0][1].map_pc_buttons = false;
        break;
    case 5:
        cfgs[0][0].mode = MouseSlotMode::HybridController;
        cfgs[0][1].mode = MouseSlotMode::HybridController;
        cfgs[0][0].activation_mode = MouseActivationMode::AutoOnMotion;
        cfgs[0][1].activation_mode = MouseActivationMode::AutoOnMotion;
        cfgs[0][0].motion_timeout_ms = 1000;
        cfgs[0][1].motion_timeout_ms = 1000;
        cfgs[0][0].spoof_rail_imu = true;
        cfgs[0][1].spoof_rail_imu = true;
        cfgs[0][0].map_pc_buttons = false;
        cfgs[0][1].map_pc_buttons = false;
        break;
    default:
        return;
    }

    Settings::values.sw2_mouse_slots_config.SetValue(JoyCon2MouseHub::SerializeSlotConfigs(cfgs));
    hub.SetAllSlotConfigs(cfgs);
    if (hub.HasAnyRawPcMouseSlotConfigured()) {
        InputCommon::RawMouseManager::Instance().Start();
    }
    InputCommon::ApplySwitch2LiveSettings();
    ReloadSwitch2MouseSlotControls();
#else
    (void)preset_index;
#endif
}

void ConfigureInputAdvanced::setSw2MouseSlotInt(const QString& key, int value) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    using namespace Common::Input;
    auto& hub = JoyCon2MouseHub::Instance();
    auto cfgs = hub.GetAllSlotConfigs();
    const std::string saved = Settings::values.sw2_mouse_slots_config.GetValue();
    if (!saved.empty()) {
        cfgs = JoyCon2MouseHub::DeserializeSlotConfigs(saved);
    }
    if (key == QStringLiteral("leftSensitivity")) {
        const int lv = std::clamp(value, 1, 1000);
        cfgs[0][0].sensitivity_x = lv;
        cfgs[0][0].sensitivity_y = lv;
    } else if (key == QStringLiteral("rightSensitivity")) {
        const int rv = std::clamp(value, 1, 1000);
        cfgs[0][1].sensitivity_x = rv;
        cfgs[0][1].sensitivity_y = rv;
    } else if (key == QStringLiteral("activation")) {
        const auto act = static_cast<MouseActivationMode>(std::clamp(value, 0, 2));
        cfgs[0][0].activation_mode = act;
        cfgs[0][1].activation_mode = act;
    } else if (key == QStringLiteral("timeoutMs")) {
        const int tms = std::clamp(value, 50, 30000);
        cfgs[0][0].motion_timeout_ms = tms;
        cfgs[0][1].motion_timeout_ms = tms;
    } else {
        return;
    }

    Settings::values.sw2_mouse_slots_config.SetValue(JoyCon2MouseHub::SerializeSlotConfigs(cfgs));
    hub.SetAllSlotConfigs(cfgs);
    if (hub.HasAnyRawPcMouseSlotConfigured()) {
        InputCommon::RawMouseManager::Instance().Start();
    }
    InputCommon::ApplySwitch2LiveSettings();
    ReloadSwitch2MouseSlotControls();
#else
    (void)key;
    (void)value;
#endif
}

void ConfigureInputAdvanced::setSw2MouseSlotBool(const QString& key, bool value) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    if (key != QStringLiteral("spoofImu")) {
        return;
    }
    using namespace Common::Input;
    auto& hub = JoyCon2MouseHub::Instance();
    auto cfgs = hub.GetAllSlotConfigs();
    const std::string saved = Settings::values.sw2_mouse_slots_config.GetValue();
    if (!saved.empty()) {
        cfgs = JoyCon2MouseHub::DeserializeSlotConfigs(saved);
    }
    cfgs[0][0].spoof_rail_imu = value;
    cfgs[0][1].spoof_rail_imu = value;
    Settings::values.sw2_mouse_slots_config.SetValue(JoyCon2MouseHub::SerializeSlotConfigs(cfgs));
    hub.SetAllSlotConfigs(cfgs);
    if (hub.HasAnyRawPcMouseSlotConfigured()) {
        InputCommon::RawMouseManager::Instance().Start();
    }
    InputCommon::ApplySwitch2LiveSettings();
    ReloadSwitch2MouseSlotControls();
#else
    (void)key;
    (void)value;
#endif
}

void ConfigureInputAdvanced::openSwitch2MouseDialog() {
    ConfigureSwitch2Mouse dialog(this, 0);
    dialog.exec();
    ReloadSwitch2MouseSlotControls();
}

void ConfigureInputAdvanced::RefreshSwitch2Status() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    const auto infos = InputCommon::GetSwitch2DeviceInfos();
    QStringList device_signature_parts;
    for (const auto& info : infos) {
        device_signature_parts << QStringLiteral("%1:%2:%3:%4:%5")
                                      .arg(info.slot)
                                      .arg(info.port)
                                      .arg(info.kind)
                                      .arg(info.transport)
                                      .arg(QString::fromStdString(info.name));
    }
    const QString device_signature = device_signature_parts.join(QChar{0x1f});
    if (device_signature != sw2_device_signature_) {
        sw2_device_signature_ = device_signature;
        QVariantList devices;
        const auto entry_for = [](const InputCommon::Sw2DeviceInfo& info, const QString& model_id,
                                  const QString& display, const QString& transport) {
            QVariantMap item;
            item.insert(QStringLiteral("group"), QStringLiteral("Switch 2"));
            item.insert(QStringLiteral("kind"), model_id);
            item.insert(QStringLiteral("port"), static_cast<int>(info.port));
            item.insert(QStringLiteral("display"), display);
            item.insert(QStringLiteral("text"), QStringLiteral("%1 (%2)").arg(display, transport));
            item.insert(QStringLiteral("key"),
                        QStringLiteral("sw2:%1:%2:%3")
                            .arg(info.port)
                            .arg(static_cast<qulonglong>(info.kind))
                            .arg(display));
            return item;
        };
        for (const auto& info : infos) {
            const QString transport = (info.transport == SW2_TRANSPORT_USB)
                                          ? tr("USB")
                                          : (info.transport == SW2_TRANSPORT_BLE_WINUSB_HCI)
                                                ? tr("USB adapter")
                                                : tr("Bluetooth");
            const QString displayName = QString::fromStdString(info.name);
            const QString display = QStringLiteral("%1 %2").arg(displayName).arg(info.port + 1);
            QString modelId = QStringLiteral("pro2");
            if (info.kind == SW2_KIND_JOYCON2_LEFT) {
                modelId = QStringLiteral("jc2l");
            } else if (info.kind == SW2_KIND_JOYCON2_RIGHT) {
                modelId = QStringLiteral("jc2r");
            } else if (info.kind == SW2_KIND_NSO_GAMECUBE) {
                modelId = QStringLiteral("nso_gc");
            }
            devices.push_back(entry_for(info, modelId, display, transport));
            if (info.kind == SW2_KIND_JOYCON2_LEFT) {
                const bool hasRight = std::any_of(
                    infos.begin(), infos.end(), [&info](const InputCommon::Sw2DeviceInfo& other) {
                        return other.port == info.port && other.kind == SW2_KIND_JOYCON2_RIGHT;
                    });
                if (hasRight) {
                    const InputCommon::Sw2DeviceInfo dualInfo = info;
                    const QString dualDisplay =
                        QStringLiteral("Joy-Con 2 (Dual) %1").arg(info.port + 1);
                    devices.push_back(entry_for(dualInfo, QStringLiteral("jc2pair"), dualDisplay,
                                                transport));
                }
            }
        }
        sw2_devices_ = std::move(devices);
        emit sw2DevicesChanged();
    }
    QString status;
    if (infos.empty()) {
        status = tr("No Switch 2 controllers connected");
    } else {
        QStringList parts;
        for (const auto& info : infos) {
            const QString transport = (info.transport == SW2_TRANSPORT_USB)                ? tr("USB")
                                      : (info.transport == SW2_TRANSPORT_BLE_WINUSB_HCI) ? tr("USB adapter")
                                                                                         : tr("Bluetooth");
            QString part = QStringLiteral("%1 (%2, %3% battery%4)")
                               .arg(QString::fromStdString(info.name))
                               .arg(transport)
                               .arg(info.battery_percent)
                               .arg(info.charging ? tr(", charging") : QString{});
            parts << part;
        }
        status = parts.join(QStringLiteral(" | "));
    }
    const bool scanning = InputCommon::IsSwitch2Scanning();
    const std::uint32_t remaining_ms = InputCommon::GetSwitch2ScanRemainingMs();
    const std::uint32_t remaining_s = (remaining_ms + 999u) / 1000u;
    QString badge;
    if (scanning && remaining_s > 0u) {
        badge = tr("Searching… (%1 s)").arg(remaining_s);
    } else {
        badge = scanning ? tr("Searching…") : tr("Not searching");
    }
    const int remaining_seconds = static_cast<int>(remaining_s);

    std::array<bool, 3> found_slot{false, false, false};
    std::array<std::uint32_t, 3> matched_slot{0, 0, 0};
    for (const auto& d : infos) {
        if ((d.kind == SW2_KIND_PRO_CONTROLLER2 || d.kind == SW2_KIND_THIRD_PARTY_SW2) &&
            !found_slot[0]) {
            found_slot[0] = true;
            matched_slot[0] = d.slot;
        } else if (d.kind == SW2_KIND_JOYCON2_LEFT && !found_slot[1]) {
            found_slot[1] = true;
            matched_slot[1] = d.slot;
        } else if (d.kind == SW2_KIND_JOYCON2_RIGHT && !found_slot[2]) {
            found_slot[2] = true;
            matched_slot[2] = d.slot;
        }
    }
    const bool finder_active = InputCommon::IsSwitch2FinderActive();
    const std::uint32_t finder_slot = InputCommon::GetSwitch2FinderTargetSlot();
    const std::array<QString, 3> finder_labels{
        tr("Pro Controller 2"),
        tr("Joy-Con 2 (L)"),
        tr("Joy-Con 2 (R)"),
    };
    QVariantList finder_tiles;
    for (std::size_t i = 0; i < finder_labels.size(); ++i) {
        QVariantMap tile;
        const bool has_slot = found_slot[i];
        const std::uint32_t slot = matched_slot[i];
        const bool active = has_slot && finder_active && finder_slot == slot;
        tile.insert(QStringLiteral("label"), finder_labels[i]);
        tile.insert(QStringLiteral("hasSlot"), has_slot);
        tile.insert(QStringLiteral("slot"), static_cast<int>(slot));
        tile.insert(QStringLiteral("active"), active);
        tile.insert(QStringLiteral("toolTip"),
                    has_slot ? (active ? tr("Stop locating chirp")
                                       : tr("Click briefly for a tactile pulse, hold (>250 ms) for "
                                            "an audible locating chirp, or ring for 5 seconds."))
                             : tr("Offline — connect this Switch 2 controller to locate it with "
                                  "HD Rumble 2."));
        finder_tiles.push_back(tile);
    }
    const bool tiles_changed = finder_tiles != sw2_finder_tiles_;
    if (tiles_changed) {
        sw2_finder_tiles_ = std::move(finder_tiles);
    }
    if (status != sw2_status_text_ || badge != sw2_scanner_badge_ || scanning != sw2_scanning_ ||
        remaining_seconds != sw2_scan_remaining_seconds_ || tiles_changed) {
        sw2_status_text_ = status;
        sw2_scanner_badge_ = badge;
        sw2_scanning_ = scanning;
        sw2_scan_remaining_seconds_ = remaining_seconds;
        emit sw2StateChanged();
    }
#endif
}

void ConfigureInputAdvanced::toggleSw2Scan() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    if (InputCommon::IsSwitch2Scanning()) {
        InputCommon::StopSwitch2ActiveScan();
    } else {
        const int scan_mode = std::clamp(Settings::values.sw2_ble_scan_mode.GetValue(), 0, 2);
        const std::uint32_t duration_ms = (scan_mode == 2) ? 0u : 45000u;
        InputCommon::TriggerSwitch2ActiveScan(duration_ms);
    }
    RefreshSwitch2Status();
#endif
}

void ConfigureInputAdvanced::restartSw2Scan() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    const int scan_mode = std::clamp(Settings::values.sw2_ble_scan_mode.GetValue(), 0, 2);
    const std::uint32_t duration_ms = (scan_mode == 2) ? 0u : 45000u;
    InputCommon::TriggerSwitch2ActiveScan(duration_ms);
    RefreshSwitch2Status();
#endif
}

void ConfigureInputAdvanced::toggleSw2JoinSplit() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    sw2_status_text_ = ToggleSwitch2JoyConJoinSplit(hid_core);
    emit sw2StateChanged();
#endif
}

void ConfigureInputAdvanced::sw2FinderTap(int slot) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::StartSwitch2FinderTap(static_cast<std::uint32_t>(slot));
    RefreshSwitch2Status();
#else
    (void)slot;
#endif
}

void ConfigureInputAdvanced::sw2FinderHold(int slot) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::StartSwitch2FinderHold(static_cast<std::uint32_t>(slot));
    RefreshSwitch2Status();
#else
    (void)slot;
#endif
}

void ConfigureInputAdvanced::sw2FinderRing(int slot, int duration_ms) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::StartSwitch2FinderRing(static_cast<std::uint32_t>(slot),
                                        static_cast<std::uint32_t>((std::max)(duration_ms, 1)));
    RefreshSwitch2Status();
#else
    (void)slot;
    (void)duration_ms;
#endif
}

void ConfigureInputAdvanced::sw2FinderStop() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::StopSwitch2Finder();
    RefreshSwitch2Status();
#endif
}

void ConfigureInputAdvanced::openDebugControllerDialog() {
    emit CallDebugControllerDialog();
}

void ConfigureInputAdvanced::openTouchscreenConfigDialog() {
    emit CallTouchscreenConfigDialog();
}

void ConfigureInputAdvanced::openMotionTouchConfigDialog() {
    emit CallMotionTouchConfigDialog();
}

void ConfigureInputAdvanced::openRingControllerDialog() {
    emit CallRingControllerDialog();
}

void ConfigureInputAdvanced::openCameraDialog() {
    emit CallCameraDialog();
}

void ConfigureInputAdvanced::openSwitch2ConfigDialog() {
    emit CallSwitch2ConfigDialog();
}

void ConfigureInputAdvanced::ApplyConfiguration() {
    const auto option = [this](const QString& key) { return options_.value(key).toBool(); };

    auto& players = Settings::values.players.GetValue();
    for (size_t player_idx = 0; player_idx < controllers_colors.size(); ++player_idx) {
        const auto& colors = controllers_colors[player_idx];
        auto& player = players[player_idx];

        player.body_color_left = colors[0].rgb();
        player.button_color_left = colors[1].rgb();
        player.body_color_right = colors[2].rgb();
        player.button_color_right = colors[3].rgb();

        hid_core.GetEmulatedControllerByIndex(player_idx)->ReloadColorsFromSettings();
    }

    Settings::values.debug_pad_enabled = option(QStringLiteral("debugEnabled"));
    Settings::values.mouse_enabled = option(QStringLiteral("mouseEnabled"));
    Settings::values.keyboard_enabled = option(QStringLiteral("keyboardEnabled"));
    Settings::values.emulate_analog_keyboard = option(QStringLiteral("emulateAnalogKeyboard"));
    Settings::values.touchscreen.enabled = option(QStringLiteral("touchscreenEnabled"));
    Settings::values.enable_raw_input = option(QStringLiteral("enableRawInput"));
    Settings::values.disable_wgi_xinput = option(QStringLiteral("disableWgiXinput"));
    Settings::values.enable_udp_controller = option(QStringLiteral("enableUdpController"));
    Settings::values.controller_navigation = option(QStringLiteral("controllerNavigation"));
    Settings::values.enable_ring_controller = option(QStringLiteral("enableRingController"));
    Settings::values.enable_ir_sensor = option(QStringLiteral("enableIrSensor"));
    Settings::values.enable_joycon_driver = option(QStringLiteral("enableJoyconDriver"));
    Settings::values.enable_procon_driver = option(QStringLiteral("enableProconDriver"));
    Settings::values.random_amiibo_id = option(QStringLiteral("randomAmiiboId"));
    Settings::values.enable_all_controllers.SetValue(
        option(QStringLiteral("enableAllControllers")));
}

void ConfigureInputAdvanced::LoadConfiguration() {
    const auto& players = Settings::values.players.GetValue();
    for (size_t player_idx = 0; player_idx < controllers_colors.size(); ++player_idx) {
        const auto& player = players[player_idx];
        const std::array<u32, 4> colors = {
            player.body_color_left,
            player.button_color_left,
            player.body_color_right,
            player.button_color_right,
        };
        std::transform(colors.begin(), colors.end(), controllers_colors[player_idx].begin(),
                       [](u32 rgb) { return QColor::fromRgb(rgb); });
        const auto* controller = hid_core.GetEmulatedControllerByIndex(player_idx);
        if (controller != nullptr) {
            const auto detected = controller->GetColorsValues();
            std::array<u32, 4> detected_colors{
                detected[0].body, detected[0].buttons,
                detected[1].body, detected[1].buttons,
            };
            if (detected_colors[0] != 0 && detected_colors[2] == 0) {
                detected_colors[2] = detected_colors[0];
            }
            for (size_t color_idx = 0; color_idx < detected_colors.size(); ++color_idx) {
                if (detected_colors[color_idx] != 0) {
                    controllers_colors[player_idx][color_idx] =
                        QColor::fromRgb(detected_colors[color_idx]);
                }
            }
        }
    }

    options_ = {
        {QStringLiteral("keyboardEnabled"), Settings::values.keyboard_enabled.GetValue()},
        {QStringLiteral("mouseEnabled"), Settings::values.mouse_enabled.GetValue()},
        {QStringLiteral("touchscreenEnabled"), Settings::values.touchscreen.enabled},
        {QStringLiteral("debugEnabled"), Settings::values.debug_pad_enabled.GetValue()},
        {QStringLiteral("enableRingController"),
         Settings::values.enable_ring_controller.GetValue()},
        {QStringLiteral("enableIrSensor"), Settings::values.enable_ir_sensor.GetValue()},
        {QStringLiteral("emulateAnalogKeyboard"),
         Settings::values.emulate_analog_keyboard.GetValue()},
        {QStringLiteral("enableRawInput"), Settings::values.enable_raw_input.GetValue()},
        {QStringLiteral("enableUdpController"), Settings::values.enable_udp_controller.GetValue()},
        {QStringLiteral("controllerNavigation"),
         Settings::values.controller_navigation.GetValue()},
        {QStringLiteral("enableJoyconDriver"), Settings::values.enable_joycon_driver.GetValue()},
        {QStringLiteral("enableProconDriver"), Settings::values.enable_procon_driver.GetValue()},
        {QStringLiteral("randomAmiiboId"), Settings::values.random_amiibo_id.GetValue()},
        {QStringLiteral("disableWgiXinput"), Settings::values.disable_wgi_xinput.GetValue()},
        {QStringLiteral("enableAllControllers"),
         Settings::values.enable_all_controllers.GetValue()},
    };

    ReloadSwitch2Controls();
    ++player_colors_revision_;
    emit playerColorsChanged();
    emit optionsChanged();
}
