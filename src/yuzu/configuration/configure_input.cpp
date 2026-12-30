// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_input.h"

#include <algorithm>
#include <memory>
#include <utility>

#include <QDialog>
#include <QEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QList>
#include <QMouseEvent>
#include <QStringList>
#include <QQuickWidget>
#include <QTimer>
#include <QVariantList>
#include <QWheelEvent>

#include "common/joycon2_mouse.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/hle/service/am.h"
#include "core/hle/service/sm.h"
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
#include "input_common/drivers/keyboard.h"
#include "input_common/drivers/mouse.h"
#include "input_common/drivers/switch2_native.h"
#include "sw2_input_bridge.h"
#endif
#include "qt_common/qt_compat.h"
#include "yuzu/configuration/configure_camera.h"
#include "yuzu/configuration/configure_debug_controller.h"
#include "yuzu/configuration/configure_hotkeys.h"
#include "yuzu/bootmanager.h"
#include "yuzu/configuration/configure_input_advanced.h"
#include "yuzu/configuration/configure_input_player.h"
#include "yuzu/configuration/configure_motion_touch.h"
#include "yuzu/configuration/configure_ringcon.h"
#include "yuzu/configuration/configure_switch2.h"
#include "yuzu/configuration/configure_touchscreen_advanced.h"
#include "yuzu/configuration/configure_vibration.h"
#include "yuzu/configuration/input_profiles.h"

namespace {
template <typename Dialog, typename... Args>
void CallConfigureDialog(ConfigureInput& parent, Args&&... args) {
    Dialog dialog(&parent, std::forward<Args>(args)...);

    const auto res = dialog.exec();
    if (res == QDialog::Accepted) {
        dialog.ApplyConfiguration();
    }
}
}

void OnDockedModeChanged(bool last_state, bool new_state, Core::System& system) {
    if (last_state == new_state) {
        return;
    }

    if (!system.IsPoweredOn()) {
        return;
    }

    system.GetAppletManager().OperationModeChanged();
}

ConfigureInput::ConfigureInput(Core::System& system_, QWidget* parent)
    : QmlTab(nullptr, parent), profiles{std::make_unique<InputProfiles>()}, system{system_} {}

ConfigureInput::~ConfigureInput() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::StopSwitch2Finder();
#endif
}

void ConfigureInput::Initialize(InputCommon::InputSubsystem* input_subsystem_,
                                std::size_t max_players_) {
    input_subsystem = input_subsystem_;
    max_players = max_players_;
    const bool is_powered_on = system.IsPoweredOn();
    auto& hid_core = system.HIDCore();

    player_controllers = {
        new ConfigureInputPlayer(this, 0, this, input_subsystem, profiles.get(), hid_core,
                                 is_powered_on),
        new ConfigureInputPlayer(this, 1, this, input_subsystem, profiles.get(), hid_core,
                                 is_powered_on),
        new ConfigureInputPlayer(this, 2, this, input_subsystem, profiles.get(), hid_core,
                                 is_powered_on),
        new ConfigureInputPlayer(this, 3, this, input_subsystem, profiles.get(), hid_core,
                                 is_powered_on),
        new ConfigureInputPlayer(this, 4, this, input_subsystem, profiles.get(), hid_core,
                                 is_powered_on),
        new ConfigureInputPlayer(this, 5, this, input_subsystem, profiles.get(), hid_core,
                                 is_powered_on),
        new ConfigureInputPlayer(this, 6, this, input_subsystem, profiles.get(), hid_core,
                                 is_powered_on),
        new ConfigureInputPlayer(this, 7, this, input_subsystem, profiles.get(), hid_core,
                                 is_powered_on),
    };

    for (auto* player : player_controllers) {
        player->hide();
    }
    for (std::size_t i = 0; i < player_controllers.size(); ++i) {
        player_controllers[i]->SetInputHost(View());
        connect(player_controllers[i], &ConfigureInputPlayer::Connected, this,
                [this, i](bool checked) {
                    if (connected_flags_[i] != checked) {
                        PropagatePlayerNumberChanged(i, checked, false);
                    }
                });
        connect(player_controllers[i], &ConfigureInputPlayer::RefreshInputDevices, this,
                &ConfigureInput::UpdateAllInputDevices);
        connect(player_controllers[i], &ConfigureInputPlayer::RefreshInputProfiles, this,
                &ConfigureInput::UpdateAllInputProfiles, Qt::QueuedConnection);
    }
    connect(player_controllers[0], &ConfigureInputPlayer::HandheldStateChanged, this,
            [this](bool is_handheld) { UpdateDockedState(is_handheld); });

    advanced = new ConfigureInputAdvanced(hid_core, this);
    advanced->hide();
    connect(advanced, &ConfigureInputAdvanced::sw2DevicesChanged, this,
            &ConfigureInput::UpdateAllInputDevices);
    connect(advanced, &ConfigureInputAdvanced::CallDebugControllerDialog,
            [this, is_powered_on] {
                CallConfigureDialog<ConfigureDebugController>(*this, input_subsystem,
                                                              profiles.get(), system.HIDCore(),
                                                              is_powered_on);
            });
    connect(advanced, &ConfigureInputAdvanced::CallTouchscreenConfigDialog,
            [this] { CallConfigureDialog<ConfigureTouchscreenAdvanced>(*this); });
    connect(advanced, &ConfigureInputAdvanced::CallMotionTouchConfigDialog, [this] {
        CallConfigureDialog<ConfigureMotionTouch>(*this, input_subsystem);
    });
    connect(advanced, &ConfigureInputAdvanced::CallRingControllerDialog, [this] {
        CallConfigureDialog<ConfigureRingController>(*this, input_subsystem, system.HIDCore());
    });
    connect(advanced, &ConfigureInputAdvanced::CallCameraDialog, [this] {
        CallConfigureDialog<ConfigureCamera>(*this, input_subsystem);
    });
    connect(advanced, &ConfigureInputAdvanced::CallSwitch2ConfigDialog,
            [this] { openSwitch2ConfigDialog(); });
    connect(advanced, &ConfigureInputAdvanced::optionsChanged, this, [this] {
        const bool enable_all =
            advanced->options().value(QStringLiteral("enableAllControllers")).toBool();
        for (auto* player : player_controllers) {
            player->SetEnableAllControllers(enable_all);
        }
    });
    if (View() != nullptr) {
        View()->installEventFilter(this);
    }
    setAccessibleName(tr("Controls"));
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureInput.qml")));

    LoadConfiguration();
    emit playersChanged();
}

QVariantList ConfigureInput::players() const {
    QVariantList list;
    for (auto* player : player_controllers) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(player)));
    }
    return list;
}

QObject* ConfigureInput::advancedObject() const {
    return static_cast<QObject*>(advanced);
}

QObject* ConfigureInput::hotkeysObject() const {
    return static_cast<QObject*>(hotkeys_);
}

void ConfigureInput::setHotkeys(ConfigureHotkeys* hotkeys) {
    hotkeys_ = hotkeys;
}

QString ConfigureInput::FindHotkeyName(const QKeySequence& pressed) const {
    if (hotkeys_ == nullptr || pressed.isEmpty()) {
        return {};
    }
    const auto groups = hotkeys_->property("hotkeyGroups").toList();
    for (const QVariant& group_value : groups) {
        auto* group = group_value.value<QObject*>();
        if (group == nullptr) {
            continue;
        }
        const auto actions = group->property("actions").toList();
        for (const QVariant& action_value : actions) {
            auto* action = action_value.value<QObject*>();
            if (action == nullptr) {
                continue;
            }
            const QString hotkey = action->property("hotkey").toString();
            if (hotkey.isEmpty()) {
                continue;
            }
            if (QKeySequence::fromString(hotkey, QKeySequence::NativeText) == pressed) {
                return action->property("actionName").toString();
            }
        }
    }
    return {};
}


bool ConfigureInput::eventFilter(QObject* object, QEvent* event) {
    if (object == View() && input_subsystem != nullptr) {
        bool polling = false;
        for (auto* player : player_controllers) {
            if (player != nullptr && player->IsPollingInput()) {
                polling = true;
                break;
            }
        }
        if (!polling) {
            switch (event->type()) {
            case QEvent::KeyPress: {
                auto* key_event = static_cast<QKeyEvent*>(event);
                if (key_event->isAutoRepeat()) {
                    return QmlTab::eventFilter(object, event);
                }
                input_subsystem->GetKeyboard()->SetKeyboardModifiers(
                    static_cast<int>(key_event->modifiers()));
                input_subsystem->GetKeyboard()->PressKey(key_event->key());
                const QString hotkey =
                    FindHotkeyName(QKeySequence(key_event->keyCombination()));
                if (!hotkey.isEmpty()) {
                    emit hotkeyTriggered(hotkey);
                }
                break;
            }
            case QEvent::KeyRelease: {
                auto* key_event = static_cast<QKeyEvent*>(event);
                if (key_event->isAutoRepeat()) {
                    return QmlTab::eventFilter(object, event);
                }
                input_subsystem->GetKeyboard()->SetKeyboardModifiers(
                    static_cast<int>(key_event->modifiers()));
                input_subsystem->GetKeyboard()->ReleaseKey(key_event->key());
                break;
            }
            case QEvent::MouseButtonPress: {
                auto* mouse_event = static_cast<QMouseEvent*>(event);
                const auto button = GRenderWindow::QtButtonToMouseButton(mouse_event->button());
                input_subsystem->GetMouse()->PressButton(0, 0, button);
                input_subsystem->GetMouse()->NotifyChanged();
                break;
            }
            case QEvent::MouseButtonRelease: {
                auto* mouse_event = static_cast<QMouseEvent*>(event);
                const auto button = GRenderWindow::QtButtonToMouseButton(mouse_event->button());
                input_subsystem->GetMouse()->ReleaseButton(button);
                input_subsystem->GetMouse()->NotifyChanged();
                break;
            }
            case QEvent::Wheel: {
                auto* wheel_event = static_cast<QWheelEvent*>(event);
                input_subsystem->GetMouse()->MouseWheelChange(wheel_event->angleDelta().x(),
                                                              wheel_event->angleDelta().y());
                input_subsystem->GetMouse()->NotifyChanged();
                break;
            }
            case QEvent::FocusOut:
                input_subsystem->GetKeyboard()->ReleaseAllKeys();
                break;
            default:
                break;
            }
        }
    }
    return QmlTab::eventFilter(object, event);
}

bool ConfigureInput::sw2Available() const {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    return true;
#else
    return false;
#endif
}

void ConfigureInput::setConsoleDocked(bool docked) {
    if (console_docked_ == docked) {
        return;
    }
    console_docked_ = docked;
    emit consoleSettingsChanged();
}

void ConfigureInput::setVibrationEnabled(bool enabled) {
    if (vibration_enabled_ == enabled) {
        return;
    }
    vibration_enabled_ = enabled;
    emit consoleSettingsChanged();
}

void ConfigureInput::setMotionEnabled(bool enabled) {
    if (motion_enabled_ == enabled) {
        return;
    }
    motion_enabled_ = enabled;
    emit consoleSettingsChanged();
}

void ConfigureInput::setSw2MouseEnabled(bool enabled) {
    if (sw2_mouse_enabled_ == enabled) {
        return;
    }
    sw2_mouse_enabled_ = enabled;
    ApplySwitch2QuickControls();
    emit sw2SettingsChanged();
}

void ConfigureInput::setSw2MouseSource(int source) {
    const int clamped = std::clamp(source, 0, 3);
    if (sw2_mouse_source_ == clamped) {
        return;
    }
    sw2_mouse_source_ = clamped;
    ApplySwitch2QuickControls();
    emit sw2SettingsChanged();
}

void ConfigureInput::setSw2MouseHand(int hand) {
    const int clamped = std::clamp(hand, 0, 5);
    if (sw2_mouse_hand_ == clamped) {
        return;
    }
    sw2_mouse_hand_ = clamped;
    ApplySwitch2QuickControls();
    emit sw2SettingsChanged();
}

void ConfigureInput::setSw2MouseSensitivity(int sensitivity) {
    const int clamped = std::clamp(sensitivity, 1, 1000);
    if (sw2_mouse_sensitivity_ == clamped) {
        return;
    }
    sw2_mouse_sensitivity_ = clamped;
    ApplySwitch2QuickControls();
    emit sw2SettingsChanged();
}

void ConfigureInput::setSw2GlAction(int action) {
    const int clamped = std::clamp(action, 0, 23);
    if (sw2_gl_action_ == clamped) {
        return;
    }
    sw2_gl_action_ = clamped;
    ApplySwitch2QuickControls();
    emit sw2SettingsChanged();
}

void ConfigureInput::setSw2GrAction(int action) {
    const int clamped = std::clamp(action, 0, 23);
    if (sw2_gr_action_ == clamped) {
        return;
    }
    sw2_gr_action_ = clamped;
    ApplySwitch2QuickControls();
    emit sw2SettingsChanged();
}

void ConfigureInput::setSw2CAction(int action) {
    const int clamped = std::clamp(action, 0, 23);
    if (sw2_c_action_ == clamped) {
        return;
    }
    sw2_c_action_ = clamped;
    ApplySwitch2QuickControls();
    emit sw2SettingsChanged();
}

QVariantList ConfigureInput::connectedPlayers() const {
    QVariantList list;
    list.reserve(connected_flags_.size());
    for (const bool connected : connected_flags_) {
        list.push_back(connected);
    }
    return list;
}

void ConfigureInput::SetConnectedFlag(std::size_t player_index, bool checked) {
    if (player_index >= connected_flags_.size()) {
        return;
    }
    const bool changed = connected_flags_[player_index] != checked;
    connected_flags_[player_index] = checked;
    if (changed && player_controllers[player_index] != nullptr &&
        player_controllers[player_index]->connected() != checked) {
        player_controllers[player_index]->ConnectPlayer(checked);
    }
}

void ConfigureInput::PropagatePlayerNumberChanged(std::size_t player_index, bool checked,
                                                  bool reconnect_current) {
    if (player_index >= connected_flags_.size()) {
        return;
    }
    SetConnectedFlag(player_index, checked);

    if (checked) {
        if (player_index > 0) {
            PropagatePlayerNumberChanged(player_index - 1, checked);
        }
    } else {
        if (player_index < connected_flags_.size() - 1) {
            PropagatePlayerNumberChanged(player_index + 1, checked);
        }
    }

    if (reconnect_current) {
        SetConnectedFlag(player_index, true);
    }
    emit connectedPlayersChanged();
}

void ConfigureInput::setPlayerConnected(int player_index, bool connected) {
    if (player_index < 0 || static_cast<std::size_t>(player_index) >= connected_flags_.size()) {
        return;
    }
    const bool reconnect_first = !connected && player_index < 7 &&
                                 connected_flags_[static_cast<std::size_t>(player_index + 1)];
    PropagatePlayerNumberChanged(static_cast<std::size_t>(player_index), connected,
                                 reconnect_first);
}

void ConfigureInput::restoreConsoleDefaults() {
    console_docked_ = true;
    vibration_enabled_ = true;
    motion_enabled_ = true;
    emit consoleSettingsChanged();
}

void ConfigureInput::openVibrationDialog() {
    CallConfigureDialog<ConfigureVibration>(*this, system.HIDCore());
    for (auto* player : player_controllers) {
        if (player != nullptr) {
            player->ReloadPlayerSettings();
        }
    }
}

void ConfigureInput::openMotionDialog() {
    CallConfigureDialog<ConfigureMotionTouch>(*this, input_subsystem);
}

void ConfigureInput::openTouchscreenConfigDialog() {
    CallConfigureDialog<ConfigureTouchscreenAdvanced>(*this);
}

void ConfigureInput::openDebugControllerDialog() {
    CallConfigureDialog<ConfigureDebugController>(*this, input_subsystem, profiles.get(),
                                                  system.HIDCore(), system.IsPoweredOn());
}

void ConfigureInput::openRingControllerDialog() {
    CallConfigureDialog<ConfigureRingController>(*this, input_subsystem, system.HIDCore());
}

void ConfigureInput::openCameraDialog() {
    CallConfigureDialog<ConfigureCamera>(*this, input_subsystem);
}

void ConfigureInput::openMousePanningDialog() {
    if (player_controllers[0] != nullptr) {
        player_controllers[0]->openMousePanningDialog();
    }
}

void ConfigureInput::refreshDevices() {
    UpdateAllInputDevices();
}

void ConfigureInput::toggleSw2Scan() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    if (InputCommon::IsSwitch2Scanning()) {
        InputCommon::StopSwitch2ActiveScan();
    } else {
        const int scan_mode = std::clamp(Settings::values.sw2_ble_scan_mode.GetValue(), 0, 2);
        const std::uint32_t duration_ms = (scan_mode == 2) ? 0u : 45000u;
        InputCommon::TriggerSwitch2ActiveScan(duration_ms);
        QTimer::singleShot(1500, this, [this] { UpdateAllInputDevices(); });
        QTimer::singleShot(3500, this, [this] { UpdateAllInputDevices(); });
    }
    RefreshSwitch2QuickStatus();
#endif
}

void ConfigureInput::toggleSw2JoinSplit() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    const QString msg = ToggleSwitch2JoyConJoinSplit(system.HIDCore());
    if (msg != sw2_status_text_) {
        sw2_status_text_ = msg;
        emit sw2StateChanged();
    }
    UpdateAllInputDevices();
#endif
}

void ConfigureInput::openSwitch2ConfigDialog() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    CallConfigureDialog<ConfigureSwitch2>(*this, system.HIDCore());
    LoadSwitch2QuickControls();
    if (advanced != nullptr) {
        advanced->ReloadSwitch2Controls();
    }
#endif
}

QList<QWidget*> ConfigureInput::GetSubTabs() const {
    QList<QWidget*> tabs;
    tabs.push_back(const_cast<ConfigureInput*>(this));
    return tabs;
}

void ConfigureInput::ApplyConfiguration() {
    const bool was_global = Settings::values.players.UsingGlobal();
    Settings::values.players.SetGlobal(true);
    if (advanced != nullptr) {
        Settings::values.enable_all_controllers.SetValue(
            advanced->options().value(QStringLiteral("enableAllControllers")).toBool());
    }
    for (auto* controller : player_controllers) {
        controller->ApplyConfiguration();
    }

    advanced->ApplyConfiguration();

    const bool pre_docked_mode = Settings::IsDockedMode();
    Settings::values.use_docked_mode.SetValue(console_docked_ ? Settings::ConsoleMode::Docked
                                                              : Settings::ConsoleMode::Handheld);
    OnDockedModeChanged(pre_docked_mode, console_docked_, system);

    Settings::values.vibration_enabled.SetValue(vibration_enabled_);
    Settings::values.motion_enabled.SetValue(motion_enabled_);
    ApplySwitch2QuickControls();
    Settings::values.players.SetGlobal(was_global);
}

void ConfigureInput::LoadConfiguration() {
    const auto* handheld = system.HIDCore().GetEmulatedController(Core::HID::NpadIdType::Handheld);

    LoadPlayerControllerIndices();
    UpdateDockedState(handheld->IsConnected());

    vibration_enabled_ = Settings::values.vibration_enabled.GetValue();
    motion_enabled_ = Settings::values.motion_enabled.GetValue();
    LoadSwitch2QuickControls();
    emit consoleSettingsChanged();
}

void ConfigureInput::LoadSwitch2QuickControls() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    sw2_mouse_enabled_ = Settings::values.sw2_mouse_enabled.GetValue();
    sw2_mouse_source_ = std::clamp(Settings::values.switch2_mouse_source.GetValue(), 0, 3);
    sw2_mouse_hand_ = std::clamp(Settings::values.sw2_mouse_hand_override.GetValue(), 0, 5);
    sw2_mouse_sensitivity_ = std::clamp(Settings::values.sw2_mouse_sensitivity.GetValue(), 1, 1000);
    sw2_gl_action_ = std::clamp(Settings::values.sw2_btn_gl_action.GetValue(), 0, 23);
    sw2_gr_action_ = std::clamp(Settings::values.sw2_btn_gr_action.GetValue(), 0, 23);
    sw2_c_action_ = std::clamp(Settings::values.sw2_btn_c_action.GetValue(), 0, 23);
    emit sw2SettingsChanged();
    RefreshSwitch2QuickStatus();
#endif
}

void ConfigureInput::ApplySwitch2QuickControls() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    Settings::values.sw2_mouse_enabled.SetValue(sw2_mouse_enabled_);
    Settings::values.switch2_mouse_source.SetValue(sw2_mouse_source_);
    Settings::values.sw2_mouse_hand_override.SetValue(sw2_mouse_hand_);
    Settings::values.sw2_mouse_sensitivity.SetValue(sw2_mouse_sensitivity_);
    auto& mouse_hub = Common::Input::JoyCon2MouseHub::Instance();
    mouse_hub.SetMouseSource(static_cast<Common::Input::MouseSource>(sw2_mouse_source_));
    mouse_hub.SetHandOverride(static_cast<Common::Input::MouseHandOverride>(sw2_mouse_hand_));
    mouse_hub.SetSensitivityPercent(sw2_mouse_sensitivity_);
    mouse_hub.SetSensorEnabled(sw2_mouse_enabled_ &&
                               sw2_mouse_hand_ !=
                                   static_cast<int>(Common::Input::MouseHandOverride::Off));
    Settings::values.sw2_btn_gl_action.SetValue(sw2_gl_action_);
    Settings::values.sw2_btn_gr_action.SetValue(sw2_gr_action_);
    Settings::values.sw2_btn_c_action.SetValue(sw2_c_action_);
    InputCommon::ApplySwitch2LiveSettings();
#endif
}

void ConfigureInput::RefreshSwitch2QuickStatus() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    const auto infos = InputCommon::GetSwitch2DeviceInfos();
    QString status;
    if (infos.empty()) {
        status = tr("No Switch 2 controllers connected");
    } else {
        QStringList parts;
        for (const auto& d : infos) {
            const QString tr_str = (d.transport == SW2_TRANSPORT_USB)              ? tr("USB")
                                   : (d.transport == SW2_TRANSPORT_BLE_WINUSB_HCI) ? tr("HCI")
                                                                                   : tr("BLE");
            parts << QStringLiteral("%1 (%2 %3Hz %4ms %5%)")
                         .arg(QString::fromStdString(d.name))
                         .arg(tr_str)
                         .arg(d.polling_hz, 0, 'f', 0)
                         .arg(d.ci_ms, 0, 'f', 1)
                         .arg(d.battery_percent);
        }
        status = parts.join(QStringLiteral(" | "));
    }
    const bool scanning = InputCommon::IsSwitch2Scanning();
    const std::uint32_t remaining_ms = InputCommon::GetSwitch2ScanRemainingMs();
    const std::uint32_t remaining_s = (remaining_ms + 999u) / 1000u;
    QString badge;
    if (scanning && remaining_s > 0u) {
        badge = tr("Scanner: Active (%1s)").arg(remaining_s);
    } else {
        badge = scanning ? tr("Scanner: Active") : tr("Scanner: Idle (Radio Free)");
    }
    if (status != sw2_status_text_ || badge != sw2_scanner_badge_ || scanning != sw2_scanning_) {
        sw2_status_text_ = status;
        sw2_scanner_badge_ = badge;
        sw2_scanning_ = scanning;
        emit sw2StateChanged();
    }
#endif
}

void ConfigureInput::LoadPlayerControllerIndices() {
    for (std::size_t i = 0; i < connected_flags_.size(); ++i) {
        if (i == 0) {
            auto* handheld =
                system.HIDCore().GetEmulatedController(Core::HID::NpadIdType::Handheld);
            if (handheld->IsConnected()) {
                connected_flags_[i] = true;
                continue;
            }
        }
        const auto* controller = system.HIDCore().GetEmulatedControllerByIndex(i);
        connected_flags_[i] = controller->IsConnected();
    }
    emit connectedPlayersChanged();
}

void ConfigureInput::UpdateDockedState(bool is_handheld) {
    console_mode_locked_ = is_handheld;
    console_docked_ = Settings::IsDockedMode();
    if (is_handheld) {
        console_docked_ = false;
    }
    emit consoleSettingsChanged();
}

void ConfigureInput::UpdateAllInputDevices() {
    for (const auto& player : player_controllers) {
        player->UpdateInputDeviceCombobox();
    }
}

void ConfigureInput::UpdateAllInputProfiles(std::size_t player_index) {
    for (std::size_t i = 0; i < player_controllers.size(); ++i) {
        if (i == player_index) {
            continue;
        }
        player_controllers[i]->UpdateInputProfiles();
    }
}
