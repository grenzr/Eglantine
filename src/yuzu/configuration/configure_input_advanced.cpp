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
#include "input_common/drivers/switch2_native.h"
#include "sw2_input_bridge.h"
#include "yuzu/configuration/configure_switch2.h"
#endif

ConfigureInputAdvanced::ConfigureInputAdvanced(Core::HID::HIDCore& hid_core_, QWidget* parent)
    : QmlTab(nullptr, parent), hid_core{hid_core_} {
    setAccessibleName(tr("Advanced"));
    LoadConfiguration();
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

void ConfigureInputAdvanced::chooseColor(int player_index, int button_index) {
    if (player_index < 0 || static_cast<std::size_t>(player_index) >= controllers_colors.size() ||
        button_index < 0 ||
        static_cast<std::size_t>(button_index) >= controllers_colors[0].size()) {
        return;
    }
    auto& color = controllers_colors[static_cast<std::size_t>(player_index)]
                                    [static_cast<std::size_t>(button_index)];
    const QColor new_color = QColorDialog::getColor(color, this);
    if (!new_color.isValid()) {
        return;
    }
    color = new_color;
    emit playerColorsChanged();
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
    };
    emit sw2SettingsChanged();
#endif
}

void ConfigureInputAdvanced::RefreshSwitch2Status() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    const auto infos = InputCommon::GetSwitch2DeviceInfos();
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
    if (status != sw2_status_text_ || badge != sw2_scanner_badge_ || scanning != sw2_scanning_) {
        sw2_status_text_ = status;
        sw2_scanner_badge_ = badge;
        sw2_scanning_ = scanning;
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

void ConfigureInputAdvanced::toggleSw2JoinSplit() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    sw2_status_text_ = ToggleSwitch2JoyConJoinSplit(hid_core);
    emit sw2StateChanged();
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
    };

    ReloadSwitch2Controls();
    emit playerColorsChanged();
    emit optionsChanged();
}
