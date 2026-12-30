// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <memory>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QQuickWidget>
#include <QTimer>
#include <QUrl>
#include <fmt/ranges.h>

#include "common/settings.h"
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#include "input_common/drivers/keyboard.h"
#include "input_common/drivers/mouse.h"
#include "input_common/main.h"
#include "yuzu/configuration/input_binding.h"
#include "qt_common/config/qt_config.h"
#include "yuzu/bootmanager.h"
#include "yuzu/configuration/configure_ringcon.h"
#include "yuzu/util/qml_menu.h"
#include "yuzu/util/qml_message_box.h"

const std::array<std::string, ConfigureRingController::ANALOG_SUB_BUTTONS_NUM>
    ConfigureRingController::analog_sub_buttons{{
        "left",
        "right",
    }};

ConfigureRingController::ConfigureRingController(QWidget* parent,
                                                 InputCommon::InputSubsystem* input_subsystem_,
                                                 Core::HID::HIDCore& hid_core_)
    : QmlDialog(parent), timeout_timer(std::make_unique<QTimer>()),
      poll_timer(std::make_unique<QTimer>()), input_subsystem{input_subsystem_} {
    setObjectName(QStringLiteral("ConfigureRingController"));
    setWindowTitle(tr("Configure Ring Controller"));
    sensor_text = tr("Not connected");
    enable_text = tr("Enable");

    emulated_controller = hid_core_.GetEmulatedController(Core::HID::NpadIdType::Player1);
    emulated_controller->SaveCurrentConfig();
    emulated_controller->EnableConfiguration();

    Core::HID::ControllerUpdateCallback engine_callback{
        .on_change = [this](Core::HID::ControllerTriggerType type) { ControllerUpdate(type); },
        .is_npad_service = false,
    };
    callback_key = emulated_controller->SetCallback(engine_callback);
    is_controller_set = true;

    timeout_timer->setSingleShot(true);
    connect(timeout_timer.get(), &QTimer::timeout, this, [this] { SetPollingResult({}, true); });

    connect(poll_timer.get(), &QTimer::timeout, this, [this] {
        const auto& params = input_subsystem->GetNextInput();
        if (params.Has("engine") && IsInputAcceptable(params)) {
            SetPollingResult(params, false);
        }
    });

    LoadConfiguration();

    Expose(QStringLiteral("ringcon"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ConfigureRingcon.qml")});
    View()->installEventFilter(this);
}

ConfigureRingController::~ConfigureRingController() {
    emulated_controller->SetPollingMode(Core::HID::EmulatedDeviceIndex::RightIndex,
                                        Common::Input::PollingMode::Active);
    emulated_controller->DisableConfiguration();

    if (is_controller_set) {
        emulated_controller->DeleteCallback(callback_key);
        is_controller_set = false;
    }
}

void ConfigureRingController::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        setWindowTitle(tr("Configure Ring Controller"));
        UpdateUI();
    }
    QmlDialog::changeEvent(event);
}

void ConfigureRingController::UpdateUI() {
    const Common::ParamPackage param = emulated_controller->GetRingParam();
    for (int sub_button_id = 0; sub_button_id < ANALOG_SUB_BUTTONS_NUM; ++sub_button_id) {
        analog_texts[static_cast<std::size_t>(sub_button_id)] =
            InputBinding::AnalogToText(*input_subsystem, param, analog_sub_buttons[static_cast<std::size_t>(sub_button_id)]);
    }
    deadzone_value = static_cast<int>(param.Get("deadzone", 0.15f) * 100);
    emit mappingChanged();
}

QStringList ConfigureRingController::analogTexts() const {
    QStringList list;
    for (const auto& text : analog_texts) {
        list.append(text);
    }
    return list;
}

void ConfigureRingController::setDeadzone(int value) {
    value = std::clamp(value, 0, 100);
    if (deadzone_value == value) {
        return;
    }
    Common::ParamPackage param = emulated_controller->GetRingParam();
    deadzone_value = value;
    param.Set("deadzone", value / 100.0f);
    emulated_controller->SetRingParam(param);
    emit mappingChanged();
}

void ConfigureRingController::configureAnalog(int sub_button_id) {
    if (sub_button_id < 0 || sub_button_id >= ANALOG_SUB_BUTTONS_NUM || input_setter) {
        return;
    }
    analog_texts[static_cast<std::size_t>(sub_button_id)] = tr("[waiting]");
    emit mappingChanged();
    HandleClick(
        [this, sub_button_id](const Common::ParamPackage& params) {
            Common::ParamPackage param = emulated_controller->GetRingParam();
            InputBinding::SetAnalogParam(params, param,
                           analog_sub_buttons[static_cast<std::size_t>(sub_button_id)]);
            emulated_controller->SetRingParam(param);
        },
        InputCommon::Polling::InputType::Stick);
}

void ConfigureRingController::showAnalogMenu(int sub_button_id, int global_x, int global_y) {
    if (sub_button_id < 0 || sub_button_id >= ANALOG_SUB_BUTTONS_NUM || input_setter) {
        return;
    }
    QMenu context_menu(this);
    Common::ParamPackage param = emulated_controller->GetRingParam();
    context_menu.addAction(tr("Clear"), [&] {
        if (param.Get("engine", "") == "analog_from_button") {
            param.Erase(analog_sub_buttons[static_cast<std::size_t>(sub_button_id)]);
            emulated_controller->SetRingParam(param);
        } else {
            emulated_controller->SetRingParam({});
        }
        UpdateUI();
        analog_texts[static_cast<std::size_t>(sub_button_id)] = tr("[not set]");
        emit mappingChanged();
    });
    context_menu.addAction(tr("Invert axis"), [&] {
        const bool invert_value = param.Get("invert_x", "+") == "-";
        const std::string invert_str = invert_value ? "+" : "-";
        param.Set("invert_x", invert_str);
        emulated_controller->SetRingParam(param);
        UpdateUI();
    });
    QmlMenu::Exec(&context_menu, QPoint{global_x, global_y}, this);
}

void ConfigureRingController::ApplyConfiguration() {
    emulated_controller->DisableConfiguration();
    emulated_controller->SaveCurrentConfig();
    emulated_controller->EnableConfiguration();
}

void ConfigureRingController::LoadConfiguration() {
    UpdateUI();
}

void ConfigureRingController::restoreDefaults() {
    const std::string default_ring_string = InputCommon::GenerateAnalogParamFromKeys(
        0, 0, QtConfig::default_ringcon_analogs[0], QtConfig::default_ringcon_analogs[1], 0, 0.05f);
    emulated_controller->SetRingParam(Common::ParamPackage(default_ring_string));
    UpdateUI();
}

void ConfigureRingController::SetDriverState(const QString& sensor, const QString& button,
                                             bool button_enabled) {
    sensor_text = sensor;
    enable_text = button;
    enable_button_enabled = button_enabled;
    emit driverChanged();
}

void ConfigureRingController::enableRingController() {
    const auto dialog_title = tr("Error enabling ring input");

    is_ring_enabled = false;
    SetDriverState(tr("Not connected"), enable_text, enable_button_enabled);

    if (!Settings::values.enable_joycon_driver) {
        QmlMessageBox::warning(this, dialog_title, tr("Direct Joycon driver is not enabled"));
        return;
    }

    SetDriverState(sensor_text, tr("Configuring"), false);
    View()->repaint();

    const auto result = emulated_controller->SetPollingMode(
        Core::HID::EmulatedDeviceIndex::RightIndex, Common::Input::PollingMode::Ring);
    switch (result) {
    case Common::Input::DriverResult::Success:
        is_ring_enabled = true;
        break;
    case Common::Input::DriverResult::NotSupported:
        QmlMessageBox::warning(this, dialog_title,
                               tr("The current mapped device doesn't support the ring controller"));
        break;
    case Common::Input::DriverResult::NoDeviceDetected:
        QmlMessageBox::warning(this, dialog_title,
                               tr("The current mapped device doesn't have a ring attached"));
        break;
    case Common::Input::DriverResult::InvalidHandle:
        QmlMessageBox::warning(this, dialog_title,
                               tr("The current mapped device is not connected"));
        break;
    default:
        QmlMessageBox::warning(this, dialog_title,
                               tr("Unexpected driver result %1").arg(static_cast<int>(result)));
        break;
    }
    SetDriverState(sensor_text, tr("Enable"), true);
}

void ConfigureRingController::ControllerUpdate(Core::HID::ControllerTriggerType type) {
    if (!is_ring_enabled) {
        return;
    }
    if (type != Core::HID::ControllerTriggerType::RingController) {
        return;
    }

    const auto value = emulated_controller->GetRingSensorValues();
    const auto text = QString::fromStdString(fmt::format("{:.3f}", value.raw_value));
    QMetaObject::invokeMethod(this, [this, text] {
        SetDriverState(text, enable_text, enable_button_enabled);
    });
}

void ConfigureRingController::HandleClick(
    std::function<void(const Common::ParamPackage&)> new_input_setter,
    InputCommon::Polling::InputType type) {
    input_setter = std::move(new_input_setter);

    input_subsystem->BeginMapping(type);

    View()->grabMouse();
    View()->grabKeyboard();
    View()->setFocus();

    timeout_timer->start(2500);
    poll_timer->start(25);
}

void ConfigureRingController::SetPollingResult(const Common::ParamPackage& params, bool abort) {
    timeout_timer->stop();
    poll_timer->stop();
    input_subsystem->StopMapping();

    View()->releaseMouse();
    View()->releaseKeyboard();

    if (!abort && input_setter) {
        (*input_setter)(params);
    }

    UpdateUI();

    input_setter = std::nullopt;
}

bool ConfigureRingController::IsInputAcceptable(const Common::ParamPackage&) const {
    return true;
}

bool ConfigureRingController::eventFilter(QObject* object, QEvent* event) {
    if (object == View() && input_setter) {
        switch (event->type()) {
        case QEvent::KeyPress: {
            auto* key_event = static_cast<QKeyEvent*>(event);
            if (key_event->key() != Qt::Key_Escape) {
                input_subsystem->GetKeyboard()->PressKey(key_event->key());
            }
            return true;
        }
        case QEvent::MouseButtonPress: {
            const auto button =
                GRenderWindow::QtButtonToMouseButton(static_cast<QMouseEvent*>(event)->button());
            input_subsystem->GetMouse()->PressButton(0, 0, button);
            input_subsystem->GetMouse()->NotifyChanged();
            return true;
        }
        case QEvent::MouseButtonRelease:
            return true;
        default:
            break;
        }
    }
    return QmlDialog::eventFilter(object, event);
}
