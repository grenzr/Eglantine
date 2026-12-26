// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_input_player.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include <QCoreApplication>
#include <QDialog>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWidget>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QWheelEvent>

#include "common/assert.h"
#include "common/param_package.h"
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#include "hid_core/hid_types.h"
#include "input_common/drivers/keyboard.h"
#include "input_common/drivers/mouse.h"
#include "input_common/main.h"
#include "qt_common/config/qt_config.h"
#include "yuzu/bootmanager.h"
#include "yuzu/configuration/configure_input_player_widget.h"
#include "yuzu/configuration/configure_mouse_panning.h"
#include "yuzu/configuration/input_profiles.h"
#include "yuzu/util/limitable_input_dialog.h"
const std::array<std::string, ConfigureInputPlayer::ANALOG_SUB_BUTTONS_NUM>
    ConfigureInputPlayer::analog_sub_buttons{{
        "up",
        "down",
        "left",
        "right",
    }};

namespace {

QString GetKeyName(int key_code) {
    switch (key_code) {
    case Qt::Key_Shift:
        return QObject::tr("Shift");
    case Qt::Key_Control:
        return QObject::tr("Ctrl");
    case Qt::Key_Alt:
        return QObject::tr("Alt");
    case Qt::Key_Meta:
        return {};
    default:
        return QKeySequence(key_code).toString();
    }
}

QString GetButtonName(Common::Input::ButtonNames button_name) {
    switch (button_name) {
    case Common::Input::ButtonNames::ButtonLeft:
        return QObject::tr("Left");
    case Common::Input::ButtonNames::ButtonRight:
        return QObject::tr("Right");
    case Common::Input::ButtonNames::ButtonDown:
        return QObject::tr("Down");
    case Common::Input::ButtonNames::ButtonUp:
        return QObject::tr("Up");
    case Common::Input::ButtonNames::TriggerZ:
        return QObject::tr("Z");
    case Common::Input::ButtonNames::TriggerR:
        return QObject::tr("R");
    case Common::Input::ButtonNames::TriggerL:
        return QObject::tr("L");
    case Common::Input::ButtonNames::TriggerZR:
        return QObject::tr("ZR");
    case Common::Input::ButtonNames::TriggerZL:
        return QObject::tr("ZL");
    case Common::Input::ButtonNames::TriggerSR:
        return QObject::tr("SR");
    case Common::Input::ButtonNames::TriggerSL:
        return QObject::tr("SL");
    case Common::Input::ButtonNames::ButtonStickL:
        return QObject::tr("Stick L");
    case Common::Input::ButtonNames::ButtonStickR:
        return QObject::tr("Stick R");
    case Common::Input::ButtonNames::ButtonA:
        return QObject::tr("A");
    case Common::Input::ButtonNames::ButtonB:
        return QObject::tr("B");
    case Common::Input::ButtonNames::ButtonX:
        return QObject::tr("X");
    case Common::Input::ButtonNames::ButtonY:
        return QObject::tr("Y");
    case Common::Input::ButtonNames::ButtonStart:
        return QObject::tr("Start");
    case Common::Input::ButtonNames::ButtonPlus:
        return QObject::tr("Plus");
    case Common::Input::ButtonNames::ButtonMinus:
        return QObject::tr("Minus");
    case Common::Input::ButtonNames::ButtonHome:
        return QObject::tr("Home");
    case Common::Input::ButtonNames::ButtonCapture:
        return QObject::tr("Capture");
    case Common::Input::ButtonNames::L1:
        return QObject::tr("L1");
    case Common::Input::ButtonNames::L2:
        return QObject::tr("L2");
    case Common::Input::ButtonNames::L3:
        return QObject::tr("L3");
    case Common::Input::ButtonNames::R1:
        return QObject::tr("R1");
    case Common::Input::ButtonNames::R2:
        return QObject::tr("R2");
    case Common::Input::ButtonNames::R3:
        return QObject::tr("R3");
    case Common::Input::ButtonNames::Circle:
        return QObject::tr("Circle");
    case Common::Input::ButtonNames::Cross:
        return QObject::tr("Cross");
    case Common::Input::ButtonNames::Square:
        return QObject::tr("Square");
    case Common::Input::ButtonNames::Triangle:
        return QObject::tr("Triangle");
    case Common::Input::ButtonNames::Share:
        return QObject::tr("Share");
    case Common::Input::ButtonNames::Options:
        return QObject::tr("Options");
    case Common::Input::ButtonNames::Home:
        return QObject::tr("Home");
    case Common::Input::ButtonNames::Touch:
        return QObject::tr("Touch");
    case Common::Input::ButtonNames::ButtonMouseWheel:
        return QObject::tr("Wheel", "Indicates the mouse wheel");
    case Common::Input::ButtonNames::ButtonBackward:
        return QObject::tr("Backward");
    case Common::Input::ButtonNames::ButtonForward:
        return QObject::tr("Forward");
    case Common::Input::ButtonNames::ButtonTask:
        return QObject::tr("Task");
    case Common::Input::ButtonNames::ButtonExtra:
        return QObject::tr("Extra");
    default:
        return QObject::tr("[undefined]");
    }
}

QString GetDirectionName(const std::string& direction) {
    if (direction == "left") {
        return QObject::tr("Left");
    }
    if (direction == "right") {
        return QObject::tr("Right");
    }
    if (direction == "up") {
        return QObject::tr("Up");
    }
    if (direction == "down") {
        return QObject::tr("Down");
    }
    UNIMPLEMENTED_MSG("Unimplemented direction name={}", direction);
    return QString::fromStdString(direction);
}

void SetAnalogParam(const Common::ParamPackage& input_param, Common::ParamPackage& analog_param,
                    const std::string& button_name) {
    if (input_param.Has("axis_x") && input_param.Has("axis_y")) {
        analog_param = input_param;
        return;
    }
    if (!analog_param.Has("engine") || analog_param.Has("axis_x") || analog_param.Has("axis_y")) {
        analog_param = {
            {"engine", "analog_from_button"},
        };
    }
    analog_param.Set(button_name, input_param.Serialize());
}
}

QString ConfigureInputPlayer::ButtonToText(const Common::ParamPackage& param) const {
    if (!param.Has("engine")) {
        return QObject::tr("[not set]");
    }

    const QString toggle = QString::fromStdString(param.Get("toggle", false) ? "~" : "");
    const QString inverted = QString::fromStdString(param.Get("inverted", false) ? "!" : "");
    const QString invert = QString::fromStdString(param.Get("invert", "+") == "-" ? "-" : "");
    const QString turbo = QString::fromStdString(param.Get("turbo", false) ? "$" : "");
    const auto common_button_name = input_subsystem->GetButtonName(param);

    if (param.Get("engine", "") == "keyboard") {
        const QString button_str = GetKeyName(param.Get("code", 0));
        return QObject::tr("%1%2%3%4").arg(turbo, toggle, inverted, button_str);
    }

    if (common_button_name == Common::Input::ButtonNames::Invalid) {
        return QObject::tr("[invalid]");
    }

    if (common_button_name == Common::Input::ButtonNames::Engine) {
        return QString::fromStdString(param.Get("engine", ""));
    }

    if (common_button_name == Common::Input::ButtonNames::Value) {
        if (param.Has("hat")) {
            const QString hat = GetDirectionName(param.Get("direction", ""));
            return QObject::tr("%1%2%3Hat %4").arg(turbo, toggle, inverted, hat);
        }
        if (param.Has("axis")) {
            const QString axis = QString::fromStdString(param.Get("axis", ""));
            return QObject::tr("%1%2%3Axis %4").arg(toggle, inverted, invert, axis);
        }
        if (param.Has("axis_x") && param.Has("axis_y") && param.Has("axis_z")) {
            const QString axis_x = QString::fromStdString(param.Get("axis_x", ""));
            const QString axis_y = QString::fromStdString(param.Get("axis_y", ""));
            const QString axis_z = QString::fromStdString(param.Get("axis_z", ""));
            return QObject::tr("%1%2Axis %3,%4,%5").arg(toggle, inverted, axis_x, axis_y, axis_z);
        }
        if (param.Has("motion")) {
            const QString motion = QString::fromStdString(param.Get("motion", ""));
            return QObject::tr("%1%2Motion %3").arg(toggle, inverted, motion);
        }
        if (param.Has("button")) {
            const QString button = QString::fromStdString(param.Get("button", ""));
            return QObject::tr("%1%2%3Button %4").arg(turbo, toggle, inverted, button);
        }
    }

    QString button_name = GetButtonName(common_button_name);
    if (param.Has("hat")) {
        return QObject::tr("%1%2%3Hat %4").arg(turbo, toggle, inverted, button_name);
    }
    if (param.Has("axis")) {
        return QObject::tr("%1%2%3Axis %4").arg(toggle, inverted, invert, button_name);
    }
    if (param.Has("motion")) {
        return QObject::tr("%1%2Axis %3").arg(toggle, inverted, button_name);
    }
    if (param.Has("button")) {
        return QObject::tr("%1%2%3Button %4").arg(turbo, toggle, inverted, button_name);
    }

    return QObject::tr("[unknown]");
}

QString ConfigureInputPlayer::AnalogToText(const Common::ParamPackage& param,
                                           const std::string& dir) const {
    if (!param.Has("engine")) {
        return QObject::tr("[not set]");
    }

    if (param.Get("engine", "") == "analog_from_button") {
        return ButtonToText(Common::ParamPackage{param.Get(dir, "")});
    }

    if (!param.Has("axis_x") || !param.Has("axis_y")) {
        return QObject::tr("[unknown]");
    }

    const auto engine_str = param.Get("engine", "");
    const QString axis_x_str = QString::fromStdString(param.Get("axis_x", ""));
    const QString axis_y_str = QString::fromStdString(param.Get("axis_y", ""));
    const bool invert_x = param.Get("invert_x", "+") == "-";
    const bool invert_y = param.Get("invert_y", "+") == "-";

    if (dir == "modifier") {
        return QObject::tr("[unused]");
    }

    if (dir == "left") {
        const QString invert_x_str = QString::fromStdString(invert_x ? "+" : "-");
        return QObject::tr("Axis %1%2").arg(axis_x_str, invert_x_str);
    }
    if (dir == "right") {
        const QString invert_x_str = QString::fromStdString(invert_x ? "-" : "+");
        return QObject::tr("Axis %1%2").arg(axis_x_str, invert_x_str);
    }
    if (dir == "up") {
        const QString invert_y_str = QString::fromStdString(invert_y ? "-" : "+");
        return QObject::tr("Axis %1%2").arg(axis_y_str, invert_y_str);
    }
    if (dir == "down") {
        const QString invert_y_str = QString::fromStdString(invert_y ? "+" : "-");
        return QObject::tr("Axis %1%2").arg(axis_y_str, invert_y_str);
    }

    return QObject::tr("[unknown]");
}

namespace {

QString ControllerTypeName(Core::HID::NpadStyleIndex type) {
    switch (type) {
    case Core::HID::NpadStyleIndex::Fullkey:
        return ConfigureInputPlayer::tr("Pro Controller");
    case Core::HID::NpadStyleIndex::JoyconDual:
        return ConfigureInputPlayer::tr("Dual Joycons");
    case Core::HID::NpadStyleIndex::JoyconLeft:
        return ConfigureInputPlayer::tr("Left Joycon");
    case Core::HID::NpadStyleIndex::JoyconRight:
        return ConfigureInputPlayer::tr("Right Joycon");
    case Core::HID::NpadStyleIndex::Handheld:
        return ConfigureInputPlayer::tr("Handheld");
    case Core::HID::NpadStyleIndex::GameCube:
        return ConfigureInputPlayer::tr("GameCube Controller");
    case Core::HID::NpadStyleIndex::Pokeball:
        return ConfigureInputPlayer::tr("Poke Ball Plus");
    case Core::HID::NpadStyleIndex::NES:
        return ConfigureInputPlayer::tr("NES Controller");
    case Core::HID::NpadStyleIndex::SNES:
        return ConfigureInputPlayer::tr("SNES Controller");
    case Core::HID::NpadStyleIndex::N64:
        return ConfigureInputPlayer::tr("N64 Controller");
    case Core::HID::NpadStyleIndex::SegaGenesis:
        return ConfigureInputPlayer::tr("Sega Genesis");
    default:
        return {};
    }
}

QVariantList BuildOptionList(const std::vector<QString>& names) {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(names.size()));
    for (const QString& name : names) {
        QVariantMap item;
        item.insert(QStringLiteral("text"), name);
        list.push_back(item);
    }
    return list;
}

}

ConfigureInputPlayer::ConfigureInputPlayer(QWidget* parent, std::size_t player_index_,
                                           QWidget* bottom_row_,
                                           InputCommon::InputSubsystem* input_subsystem_,
                                           InputProfiles* profiles_, Core::HID::HIDCore& hid_core_,
                                           bool is_powered_on_, bool debug_)
    : QmlTab(nullptr, parent), console_input_{bottom_row_}, player_index{player_index_},
      debug{debug_}, is_powered_on{is_powered_on_}, input_subsystem{input_subsystem_},
      profiles{profiles_}, timeout_timer{std::make_unique<QTimer>()},
      poll_timer{std::make_unique<QTimer>()}, emulated_controller{nullptr}, hid_core{hid_core_} {
    if (player_index == 0) {
        auto* emulated_controller_p1 =
            hid_core.GetEmulatedController(Core::HID::NpadIdType::Player1);
        auto* emulated_controller_handheld =
            hid_core.GetEmulatedController(Core::HID::NpadIdType::Handheld);
        emulated_controller_p1->SaveCurrentConfig();
        emulated_controller_p1->EnableConfiguration();
        emulated_controller_handheld->SaveCurrentConfig();
        emulated_controller_handheld->EnableConfiguration();
        if (emulated_controller_handheld->IsConnected(true)) {
            emulated_controller_p1->Disconnect();
            emulated_controller = emulated_controller_handheld;
        } else {
            emulated_controller = emulated_controller_p1;
        }
    } else {
        emulated_controller = hid_core.GetEmulatedControllerByIndex(player_index);
        emulated_controller->SaveCurrentConfig();
        emulated_controller->EnableConfiguration();
    }

    setAccessibleName(playerName());
    setFocusPolicy(Qt::ClickFocus);

    if (debug || player_index == 9) {
        index_controller_type_pairs = {{0, Core::HID::NpadStyleIndex::Fullkey}};
    } else {
        SetConnectableControllers();
    }

    timeout_timer->setSingleShot(true);
    connect(timeout_timer.get(), &QTimer::timeout, this, [this] { SetPollingResult({}, true); });

    connect(poll_timer.get(), &QTimer::timeout, this, [this] {
        const auto& params = input_subsystem->GetNextInput();
        if (params.Has("engine") && IsInputAcceptable(params)) {
            SetPollingResult(params, false);
        }
    });

    LoadConfiguration();

    preview_ = new PlayerControlPreview(this);
    preview_->hide();
    connect(preview_, &PlayerControlPreview::frameUpdated, this, [this] {
        ++preview_revision_;
        emit previewChanged();
    });
    preview_->SetController(emulated_controller);

    if (View() != nullptr && View()->engine() != nullptr) {
        View()->engine()->addImageProvider(QStringLiteral("controllerPreview"),
                                           new PlayerPreviewImageProvider(preview_));
    }

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureInputPlayer.qml")));

    if (View() != nullptr) {
        View()->installEventFilter(this);
    }
}

ConfigureInputPlayer::~ConfigureInputPlayer() {
    if (player_index == 0) {
        auto* emulated_controller_p1 =
            hid_core.GetEmulatedController(Core::HID::NpadIdType::Player1);
        auto* emulated_controller_handheld =
            hid_core.GetEmulatedController(Core::HID::NpadIdType::Handheld);
        emulated_controller_p1->DisableConfiguration();
        emulated_controller_handheld->DisableConfiguration();
    } else {
        emulated_controller->DisableConfiguration();
    }
}

QString ConfigureInputPlayer::playerName() const {
    if (debug || player_index == 9) {
        return tr("Controller");
    }
    return tr("Player %1").arg(player_index + 1);
}

QVariantList ConfigureInputPlayer::controllerTypes() const {
    std::vector<QString> names;
    names.reserve(index_controller_type_pairs.size());
    for (const auto& [index, type] : index_controller_type_pairs) {
        names.push_back(ControllerTypeName(type));
    }
    return BuildOptionList(names);
}

QVariantList ConfigureInputPlayer::devices() const {
    std::vector<QString> names;
    names.reserve(input_devices.size());
    for (const auto& device : input_devices) {
        names.push_back(QString::fromStdString(device.Get("display", "Unknown")));
    }
    return BuildOptionList(names);
}

QVariantList ConfigureInputPlayer::profileOptions() const {
    std::vector<QString> names;
    if (profiles != nullptr) {
        for (const auto& name : profiles->GetInputProfileNames()) {
            names.push_back(QString::fromStdString(name));
        }
    }
    return BuildOptionList(names);
}

void ConfigureInputPlayer::ApplyConfiguration() {
    if (player_index == 0) {
        auto* emulated_controller_p1 =
            hid_core.GetEmulatedController(Core::HID::NpadIdType::Player1);
        auto* emulated_controller_handheld =
            hid_core.GetEmulatedController(Core::HID::NpadIdType::Handheld);
        emulated_controller_p1->DisableConfiguration();
        emulated_controller_p1->SaveCurrentConfig();
        emulated_controller_p1->EnableConfiguration();
        emulated_controller_handheld->DisableConfiguration();
        emulated_controller_handheld->SaveCurrentConfig();
        emulated_controller_handheld->EnableConfiguration();
        return;
    }
    emulated_controller->DisableConfiguration();
    emulated_controller->SaveCurrentConfig();
    emulated_controller->EnableConfiguration();
}

void ConfigureInputPlayer::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        RetranslateUI();
    }
    QmlTab::changeEvent(event);
}

void ConfigureInputPlayer::RetranslateUI() {
    emit playerNameChanged();
    UpdateUI();
    emit selectionChanged();
}

void ConfigureInputPlayer::LoadConfiguration() {
    emulated_controller->ReloadFromSettings();

    UpdateUI();
    UpdateInputDeviceCombobox();
    UpdateLayoutFlags();

    controller_type_index_ = GetIndexFromControllerType(emulated_controller->GetNpadStyleIndex(true));
    if (controller_type_index_ < 0) {
        controller_type_index_ = 0;
    }
    connected_ = emulated_controller->IsConnected(true);
    UpdateLayoutFlags();

    emit selectionChanged();
    emit connectedChanged();
}

void ConfigureInputPlayer::setConnected(bool connected) {
    if (connected_ == connected) {
        return;
    }
    connected_ = connected;
    if (connected_) {
        emulated_controller->Connect(true);
    } else {
        emulated_controller->Disconnect();
    }
    emit connectedChanged();
    emit Connected(connected_);
}

void ConfigureInputPlayer::ConnectPlayer(bool connected) {
    setConnected(connected);
}

void ConfigureInputPlayer::setControllerType(int index) {
    if (index == controller_type_index_ || index < 0
        || static_cast<size_t>(index) >= index_controller_type_pairs.size()) {
        return;
    }
    controller_type_index_ = index;
    const Core::HID::NpadStyleIndex type = GetControllerTypeFromIndex(index);

    UpdateLayoutFlags();

    if (player_index == 0) {
        auto* emulated_controller_p1 =
            hid_core.GetEmulatedController(Core::HID::NpadIdType::Player1);
        auto* emulated_controller_handheld =
            hid_core.GetEmulatedController(Core::HID::NpadIdType::Handheld);
        const bool is_connected = emulated_controller->IsConnected(true);

        emulated_controller_p1->SetNpadStyleIndex(type);
        emulated_controller_handheld->SetNpadStyleIndex(type);
        if (is_connected) {
            if (type == Core::HID::NpadStyleIndex::Handheld) {
                emulated_controller_p1->Disconnect();
                emulated_controller_handheld->Connect(true);
                emulated_controller = emulated_controller_handheld;
            } else {
                emulated_controller_handheld->Disconnect();
                emulated_controller_p1->Connect(true);
                emulated_controller = emulated_controller_p1;
            }
        }
        if (preview_ != nullptr) {
            preview_->SetController(emulated_controller);
        }
        emit HandheldStateChanged(type == Core::HID::NpadStyleIndex::Handheld);
    }

    emulated_controller->SetNpadStyleIndex(type);
    emit selectionChanged();
    emit bindingsChanged();
}

void ConfigureInputPlayer::activateDevice(int index) {
    if (index < 0 || static_cast<size_t>(index) >= input_devices.size()) {
        return;
    }
    device_index_ = index;
    emit selectionChanged();
    UpdateMappingWithDefaults();
}

void ConfigureInputPlayer::refreshDevices() {
    emit RefreshInputDevices();
}

void ConfigureInputPlayer::UpdateInputDevices() {
    input_devices = input_subsystem->GetInputDevices();
    emit selectionChanged();
}

void ConfigureInputPlayer::UpdateInputDeviceCombobox() {
    if (device_index_ == 0) {
        UpdateInputDevices();
        return;
    }

    const auto mapped_devices = emulated_controller->GetMappedDevices();
    UpdateInputDevices();

    if (mapped_devices.empty()) {
        return;
    }

    if (mapped_devices.size() > 2) {
        device_index_ = 0;
        emit selectionChanged();
        return;
    }

    const auto first_engine = mapped_devices[0].Get("engine", "");
    const auto first_guid = mapped_devices[0].Get("guid", "");
    const auto first_port = mapped_devices[0].Get("port", 0);
    const auto first_pad = mapped_devices[0].Get("pad", 0);

    if (mapped_devices.size() == 1) {
        const auto devices_it = std::find_if(
            input_devices.begin(), input_devices.end(),
            [first_engine, first_guid, first_port, first_pad](const Common::ParamPackage& param) {
                return param.Get("engine", "") == first_engine &&
                       param.Get("guid", "") == first_guid && param.Get("port", 0) == first_port &&
                       param.Get("pad", 0) == first_pad;
            });
        device_index_ = devices_it != input_devices.end()
                            ? static_cast<int>(std::distance(input_devices.begin(), devices_it))
                            : 0;
        emit selectionChanged();
        return;
    }

    const auto second_engine = mapped_devices[1].Get("engine", "");
    const auto second_guid = mapped_devices[1].Get("guid", "");
    const auto second_port = mapped_devices[1].Get("port", 0);

    const bool is_keyboard_mouse = (first_engine == "keyboard" || first_engine == "mouse") &&
                                   (second_engine == "keyboard" || second_engine == "mouse");

    if (is_keyboard_mouse) {
        device_index_ = 2;
        emit selectionChanged();
        return;
    }

    const bool is_engine_equal = first_engine == second_engine;
    const bool is_port_equal = first_port == second_port;

    if (is_engine_equal && is_port_equal) {
        const auto devices_it = std::find_if(
            input_devices.begin(), input_devices.end(),
            [first_engine, first_guid, second_guid, first_port](const Common::ParamPackage& param) {
                const bool is_guid_valid =
                    (param.Get("guid", "") == first_guid &&
                     param.Get("guid2", "") == second_guid) ||
                    (param.Get("guid", "") == second_guid &&
                     param.Get("guid2", "") == first_guid);
                return param.Get("engine", "") == first_engine && is_guid_valid &&
                       param.Get("port", 0) == first_port;
            });
        device_index_ = devices_it != input_devices.end()
                            ? static_cast<int>(std::distance(input_devices.begin(), devices_it))
                            : 0;
    } else {
        device_index_ = 0;
    }
    emit selectionChanged();
}

void ConfigureInputPlayer::UpdateInputProfiles() {
    int profile_index = -1;
    auto& current_profile = Settings::values.players.GetValue()[player_index].profile_name;
    const auto profile_names = profiles->GetInputProfileNames();
    for (size_t i = 0; i < profile_names.size(); ++i) {
        if (current_profile == profile_names[i]) {
            profile_index = static_cast<int>(i);
            break;
        }
    }
    profile_index_ = profile_index;
    emit selectionChanged();
}

void ConfigureInputPlayer::RestoreDefaults() {
    UpdateMappingWithDefaults();
}

void ConfigureInputPlayer::ClearAll() {
    for (int button_id = 0; button_id < Settings::NativeButton::NumButtons; ++button_id) {
        emulated_controller->SetButtonParam(button_id, {});
    }
    for (int analog_id = 0; analog_id < Settings::NativeAnalog::NumAnalogs; ++analog_id) {
        emulated_controller->SetStickParam(analog_id, {});
    }
    for (int motion_id = 0; motion_id < Settings::NativeMotion::NumMotions; ++motion_id) {
        emulated_controller->SetMotionParam(motion_id, {});
    }
    UpdateUI();
    UpdateInputDevices();
}

void ConfigureInputPlayer::UpdateBindingTexts() {
    QVariantList buttons;
    buttons.reserve(Settings::NativeButton::NumButtons);
    for (int button = 0; button < Settings::NativeButton::NumButtons; ++button) {
        buttons.push_back(ButtonToText(emulated_controller->GetButtonParam(button)));
    }
    button_texts_ = buttons;

    const Common::ParamPackage zl_param =
        emulated_controller->GetButtonParam(Settings::NativeButton::ZL);
    if (zl_param.Has("threshold")) {
        zl_threshold_ = static_cast<int>(zl_param.Get("threshold", 0.5f) * 100.0f);
    }
    const Common::ParamPackage zr_param =
        emulated_controller->GetButtonParam(Settings::NativeButton::ZR);
    if (zr_param.Has("threshold")) {
        zr_threshold_ = static_cast<int>(zr_param.Get("threshold", 0.5f) * 100.0f);
    }

    QVariantList motions;
    motions.reserve(Settings::NativeMotion::NumMotions);
    for (int motion = 0; motion < Settings::NativeMotion::NumMotions; ++motion) {
        motions.push_back(ButtonToText(emulated_controller->GetMotionParam(motion)));
    }
    motion_texts_ = motions;
}

void ConfigureInputPlayer::UpdateAnalogData() {
    QVariantList analog_list;
    for (int analog_id = 0; analog_id < Settings::NativeAnalog::NumAnalogs; ++analog_id) {
        const Common::ParamPackage param = emulated_controller->GetStickParam(analog_id);
        QVariantList directions;
        for (int sub_button_id = 0; sub_button_id < ANALOG_SUB_BUTTONS_NUM; ++sub_button_id) {
            directions.push_back(AnalogToText(param, analog_sub_buttons[sub_button_id]));
        }
        const bool is_controller = input_subsystem->IsController(param);
        QVariantMap map;
        map.insert(QStringLiteral("directionTexts"), directions);
        map.insert(QStringLiteral("modifierText"),
                   ButtonToText(Common::ParamPackage{param.Get("modifier", "")}));
        map.insert(QStringLiteral("controllerMode"), is_controller);
        if (is_controller) {
            map.insert(QStringLiteral("deadzone"),
                       static_cast<int>(param.Get("deadzone", 0.15f) * 100));
            map.insert(QStringLiteral("modifierRange"), 50);
            map.insert(QStringLiteral("range"), static_cast<int>(param.Get("range", 0.95f) * 100));
        } else {
            map.insert(QStringLiteral("deadzone"), 15);
            map.insert(QStringLiteral("modifierRange"),
                       static_cast<int>(param.Get("modifier_scale", 0.5f) * 100));
            map.insert(QStringLiteral("range"), 95);
        }
        analog_list.push_back(map);
    }
    analog_data_ = analog_list;
}

void ConfigureInputPlayer::UpdateUI() {
    UpdateBindingTexts();
    UpdateAnalogData();
    emit bindingsChanged();
}

Core::HID::NpadStyleIndex ConfigureInputPlayer::CurrentControllerType() const {
    if (debug) {
        return Core::HID::NpadStyleIndex::Fullkey;
    }
    return GetControllerTypeFromIndex(controller_type_index_);
}

void ConfigureInputPlayer::UpdateLayoutFlags() {
    const Core::HID::NpadStyleIndex layout = CurrentControllerType();
    game_cube_layout_ = layout == Core::HID::NpadStyleIndex::GameCube;

    show_left_stick_ = layout != Core::HID::NpadStyleIndex::JoyconRight;
    show_right_stick_ = layout != Core::HID::NpadStyleIndex::JoyconLeft;
    show_dpad_ = layout != Core::HID::NpadStyleIndex::JoyconRight;
    show_face_buttons_ = layout != Core::HID::NpadStyleIndex::JoyconLeft;
    show_left_shoulder_ = layout != Core::HID::NpadStyleIndex::JoyconRight;
    show_right_shoulder_ = layout != Core::HID::NpadStyleIndex::JoyconLeft;
    show_mouse_panning_ = player_index == 0;

    if (debug) {
        show_motion_left_ = false;
        show_motion_right_ = false;
    } else {
        switch (layout) {
        case Core::HID::NpadStyleIndex::Fullkey:
        case Core::HID::NpadStyleIndex::JoyconLeft:
        case Core::HID::NpadStyleIndex::Handheld:
            show_motion_left_ = true;
            show_motion_right_ = false;
            break;
        case Core::HID::NpadStyleIndex::JoyconRight:
            show_motion_left_ = false;
            show_motion_right_ = true;
            break;
        case Core::HID::NpadStyleIndex::GameCube:
            show_motion_left_ = false;
            show_motion_right_ = false;
            break;
        case Core::HID::NpadStyleIndex::JoyconDual:
        default:
            show_motion_left_ = true;
            show_motion_right_ = true;
            break;
        }
    }

    QVariantList visible;
    visible.fill(true, Settings::NativeButton::NumButtons);
    using namespace Settings::NativeButton;
    visible[SLLeft] = layout == Core::HID::NpadStyleIndex::JoyconLeft;
    visible[SRLeft] = layout == Core::HID::NpadStyleIndex::JoyconLeft;
    visible[SLRight] = layout == Core::HID::NpadStyleIndex::JoyconRight;
    visible[SRRight] = layout == Core::HID::NpadStyleIndex::JoyconRight;
    visible[Plus] = layout != Core::HID::NpadStyleIndex::JoyconLeft;
    visible[Minus] = layout != Core::HID::NpadStyleIndex::JoyconRight &&
                     layout != Core::HID::NpadStyleIndex::GameCube;
    visible[Home] = layout != Core::HID::NpadStyleIndex::JoyconLeft;
    visible[Screenshot] = false;
    button_visible_ = visible;

    QVariantList enabled;
    enabled.fill(true, Settings::NativeButton::NumButtons);
    if (layout == Core::HID::NpadStyleIndex::GameCube) {
        enabled[Home] = false;
        enabled[LStick] = false;
        enabled[RStick] = false;
        enabled[L] = false;
    }
    if (debug) {
        enabled[Home] = false;
        enabled[Screenshot] = false;
    }
    button_enabled_ = enabled;

    emit layoutChanged();
}

void ConfigureInputPlayer::SetConnectableControllers() {
    const auto npad_style_set = hid_core.GetSupportedStyleTag();
    index_controller_type_pairs.clear();

    const auto add_item = [&](Core::HID::NpadStyleIndex controller_type) {
        index_controller_type_pairs.emplace_back(
            static_cast<int>(index_controller_type_pairs.size()), controller_type);
    };

    if (npad_style_set.fullkey == 1) {
        add_item(Core::HID::NpadStyleIndex::Fullkey);
    }
    if (npad_style_set.joycon_dual == 1) {
        add_item(Core::HID::NpadStyleIndex::JoyconDual);
    }
    if (npad_style_set.joycon_left == 1) {
        add_item(Core::HID::NpadStyleIndex::JoyconLeft);
    }
    if (npad_style_set.joycon_right == 1) {
        add_item(Core::HID::NpadStyleIndex::JoyconRight);
    }
    if (player_index == 0 && npad_style_set.handheld == 1) {
        add_item(Core::HID::NpadStyleIndex::Handheld);
    }
    if (npad_style_set.gamecube == 1) {
        add_item(Core::HID::NpadStyleIndex::GameCube);
    }
    if (!Settings::values.enable_all_controllers) {
        return;
    }
    if (npad_style_set.palma == 1) {
        add_item(Core::HID::NpadStyleIndex::Pokeball);
    }
    if (npad_style_set.lark == 1) {
        add_item(Core::HID::NpadStyleIndex::NES);
    }
    if (npad_style_set.lucia == 1) {
        add_item(Core::HID::NpadStyleIndex::SNES);
    }
    if (npad_style_set.lagoon == 1) {
        add_item(Core::HID::NpadStyleIndex::N64);
    }
    if (npad_style_set.lager == 1) {
        add_item(Core::HID::NpadStyleIndex::SegaGenesis);
    }
}

Core::HID::NpadStyleIndex ConfigureInputPlayer::GetControllerTypeFromIndex(int index) const {
    const auto it = std::find_if(index_controller_type_pairs.begin(),
                                 index_controller_type_pairs.end(),
                                 [index](const auto& pair) { return pair.first == index; });
    if (it == index_controller_type_pairs.end()) {
        return Core::HID::NpadStyleIndex::Fullkey;
    }
    return it->second;
}

int ConfigureInputPlayer::GetIndexFromControllerType(Core::HID::NpadStyleIndex type) const {
    const auto it = std::find_if(index_controller_type_pairs.begin(),
                                 index_controller_type_pairs.end(),
                                 [type](const auto& pair) { return pair.second == type; });
    if (it == index_controller_type_pairs.end()) {
        return -1;
    }
    return it->first;
}

void ConfigureInputPlayer::UpdateMappingWithDefaults() {
    if (device_index_ == 0) {
        return;
    }

    for (int button_id = 0; button_id < Settings::NativeButton::NumButtons; ++button_id) {
        emulated_controller->SetButtonParam(button_id, {});
    }
    for (int analog_id = 0; analog_id < Settings::NativeAnalog::NumAnalogs; ++analog_id) {
        emulated_controller->SetStickParam(analog_id, {});
    }
    for (int motion_id = 0; motion_id < Settings::NativeMotion::NumMotions; ++motion_id) {
        emulated_controller->SetMotionParam(motion_id, {});
    }

    if (device_index_ == 1 || device_index_ == 2) {
        for (int button_id = 0; button_id < Settings::NativeButton::NumButtons; ++button_id) {
            emulated_controller->SetButtonParam(
                button_id, Common::ParamPackage{InputCommon::GenerateKeyboardParam(
                               QtConfig::default_buttons[button_id])});
        }
        for (int analog_id = 0; analog_id < Settings::NativeAnalog::NumAnalogs; ++analog_id) {
            Common::ParamPackage analog_param{};
            for (int sub_button_id = 0; sub_button_id < ANALOG_SUB_BUTTONS_NUM; ++sub_button_id) {
                Common::ParamPackage params{InputCommon::GenerateKeyboardParam(
                    QtConfig::default_analogs[analog_id][sub_button_id])};
                SetAnalogParam(params, analog_param, analog_sub_buttons[sub_button_id]);
            }
            analog_param.Set("modifier", InputCommon::GenerateKeyboardParam(
                                             QtConfig::default_stick_mod[analog_id]));
            emulated_controller->SetStickParam(analog_id, analog_param);
        }
        for (int motion_id = 0; motion_id < Settings::NativeMotion::NumMotions; ++motion_id) {
            emulated_controller->SetMotionParam(
                motion_id, Common::ParamPackage{InputCommon::GenerateKeyboardParam(
                               QtConfig::default_motions[motion_id])});
        }
        if (device_index_ == 1) {
            UpdateUI();
            return;
        }
    }

    if (device_index_ < 0 || static_cast<size_t>(device_index_) >= input_devices.size()) {
        return;
    }
    const auto& device = input_devices[device_index_];
    const auto button_mappings = input_subsystem->GetButtonMappingForDevice(device);
    const auto analog_mappings = input_subsystem->GetAnalogMappingForDevice(device);
    const auto motion_mappings = input_subsystem->GetMotionMappingForDevice(device);
    for (const auto& [index, param] : button_mappings) {
        emulated_controller->SetButtonParam(index, param);
    }
    for (const auto& [index, param] : analog_mappings) {
        emulated_controller->SetStickParam(index, param);
    }
    for (const auto& [index, param] : motion_mappings) {
        emulated_controller->SetMotionParam(index, param);
    }
    UpdateUI();
}

void ConfigureInputPlayer::StartPolling(
    int button_id, std::function<void(const Common::ParamPackage&)> new_input_setter,
    InputCommon::Polling::InputType type) {
    if (timeout_timer->isActive()) {
        return;
    }
    input_setter = std::move(new_input_setter);
    input_subsystem->BeginMapping(type);

    if (View() != nullptr) {
        View()->grabMouse();
        View()->grabKeyboard();
        View()->setFocus();
    }

    if (preview_ != nullptr) {
        if (type == InputCommon::Polling::InputType::Button) {
            preview_->BeginMappingButton(button_id);
        } else if (type == InputCommon::Polling::InputType::Stick) {
            preview_->BeginMappingAnalog(button_id);
        }
    }

    timeout_timer->start(4000);
    poll_timer->start(25);
}

void ConfigureInputPlayer::SetPollingResult(const Common::ParamPackage& params, bool abort) {
    timeout_timer->stop();
    poll_timer->stop();
    input_subsystem->StopMapping();

    if (View() != nullptr) {
        View()->releaseMouse();
        View()->releaseKeyboard();
    }

    if (!abort && input_setter) {
        (*input_setter)(params);
    }

    UpdateUI();
    UpdateInputDeviceCombobox();
    if (preview_ != nullptr) {
        preview_->EndMapping();
    }
    input_setter = std::nullopt;
}

bool ConfigureInputPlayer::IsInputAcceptable(const Common::ParamPackage& params) const {
    if (device_index_ == 0) {
        return true;
    }
    if (params.Has("motion")) {
        return true;
    }
    if (device_index_ == 1 || device_index_ == 2) {
        return params.Get("engine", "") == "keyboard" || params.Get("engine", "") == "mouse";
    }
    if (device_index_ < 0 || static_cast<size_t>(device_index_) >= input_devices.size()) {
        return false;
    }
    const auto& current_input_device = input_devices[device_index_];
    return params.Get("engine", "") == current_input_device.Get("engine", "") &&
           (params.Get("guid", "") == current_input_device.Get("guid", "") ||
            params.Get("guid", "") == current_input_device.Get("guid2", "")) &&
           params.Get("port", 0) == current_input_device.Get("port", 0);
}

void ConfigureInputPlayer::configureButton(int button_id) {
    if (button_id < 0 || button_id >= Settings::NativeButton::NumButtons
        || timeout_timer->isActive()) {
        return;
    }
    if (button_texts_.size() < Settings::NativeButton::NumButtons) {
        UpdateBindingTexts();
    }
    button_texts_[button_id] = tr("[waiting]");
    emit bindingsChanged();

    StartPolling(
        button_id,
        [this, button_id](const Common::ParamPackage& params) {
            emulated_controller->SetButtonParam(button_id, params);
        },
        InputCommon::Polling::InputType::Button);
}

void ConfigureInputPlayer::configureAnalogButton(int analog_id, int sub_button_id) {
    if (analog_id < 0 || analog_id >= Settings::NativeAnalog::NumAnalogs || sub_button_id < 0
        || sub_button_id >= ANALOG_SUB_BUTTONS_NUM || timeout_timer->isActive()) {
        return;
    }
    if (!map_analog_stick_accepted) {
        map_analog_stick_accepted =
            QMessageBox::information(
                this, tr("Map Analog Stick"),
                tr("After pressing OK, first move your joystick horizontally, and then vertically.\n"
                   "To invert the axes, first move your joystick vertically, and then horizontally."),
                QMessageBox::Ok | QMessageBox::Cancel) == QMessageBox::Ok;
        if (!map_analog_stick_accepted) {
            return;
        }
    }

    if (analog_data_.size() <= analog_id) {
        UpdateAnalogData();
    }
    QVariantList list = analog_data_;
    QVariantMap map = list[analog_id].toMap();
    QVariantList directions = map.value(QStringLiteral("directionTexts")).toList();
    if (directions.size() > sub_button_id) {
        directions[sub_button_id] = tr("[waiting]");
    }
    map.insert(QStringLiteral("directionTexts"), directions);
    list[analog_id] = map;
    analog_data_ = list;
    emit bindingsChanged();

    StartPolling(
        analog_id,
        [this, analog_id, sub_button_id](const Common::ParamPackage& params) {
            Common::ParamPackage param = emulated_controller->GetStickParam(analog_id);
            SetAnalogParam(params, param, analog_sub_buttons[sub_button_id]);
            if (input_subsystem->IsStickInverted(param)) {
                switch (analog_id) {
                case Settings::NativeAnalog::LStick: {
                    const bool invert_value = param.Get("invert_x", "+") == "-";
                    param.Set("invert_x", invert_value ? "+" : "-");
                    break;
                }
                case Settings::NativeAnalog::RStick: {
                    const bool invert_value = param.Get("invert_y", "+") == "-";
                    param.Set("invert_y", invert_value ? "+" : "-");
                    break;
                }
                default:
                    break;
                }
            }
            emulated_controller->SetStickParam(analog_id, param);
        },
        InputCommon::Polling::InputType::Stick);
}

void ConfigureInputPlayer::configureModifier(int analog_id) {
    if (analog_id < 0 || analog_id >= Settings::NativeAnalog::NumAnalogs
        || timeout_timer->isActive()) {
        return;
    }
    if (analog_data_.size() <= analog_id) {
        UpdateAnalogData();
    }
    QVariantList list = analog_data_;
    QVariantMap map = list[analog_id].toMap();
    map.insert(QStringLiteral("modifierText"), tr("[waiting]"));
    list[analog_id] = map;
    analog_data_ = list;
    emit bindingsChanged();

    StartPolling(
        analog_id,
        [this, analog_id](const Common::ParamPackage& params) {
            Common::ParamPackage param = emulated_controller->GetStickParam(analog_id);
            param.Set("modifier", params.Serialize());
            emulated_controller->SetStickParam(analog_id, param);
        },
        InputCommon::Polling::InputType::Button);
}

void ConfigureInputPlayer::configureMotion(int motion_id) {
    if (motion_id < 0 || motion_id >= Settings::NativeMotion::NumMotions
        || timeout_timer->isActive()) {
        return;
    }
    if (motion_texts_.size() < Settings::NativeMotion::NumMotions) {
        UpdateBindingTexts();
    }
    motion_texts_[motion_id] = tr("Shake!");
    emit bindingsChanged();

    StartPolling(
        motion_id,
        [this, motion_id](const Common::ParamPackage& params) {
            emulated_controller->SetMotionParam(motion_id, params);
        },
        InputCommon::Polling::InputType::Motion);
}

void ConfigureInputPlayer::openMousePanningDialog() {
    if (player_index != 0 || input_subsystem == nullptr) {
        return;
    }
    const auto right_stick_param =
        emulated_controller->GetStickParam(Settings::NativeAnalog::RStick);
    ConfigureMousePanning dialog(this, input_subsystem,
                                 right_stick_param.Get("deadzone", 0.0f),
                                 right_stick_param.Get("range", 1.0f));
    if (dialog.exec() == QDialog::Accepted) {
        dialog.ApplyConfiguration();
    }
}

void ConfigureInputPlayer::showButtonMenu(int button_id, int global_x, int global_y) {
    if (button_id < 0 || button_id >= Settings::NativeButton::NumButtons) {
        return;
    }
    QMenu context_menu(this);
    Common::ParamPackage param = emulated_controller->GetButtonParam(button_id);
    context_menu.addAction(tr("Clear"), [&] {
        emulated_controller->SetButtonParam(button_id, {});
        UpdateUI();
    });
    if (param.Has("code") || param.Has("button") || param.Has("hat")) {
        context_menu.addAction(tr("Invert button"), [&] {
            const bool invert_value = !param.Get("inverted", false);
            param.Set("inverted", invert_value);
            emulated_controller->SetButtonParam(button_id, param);
            UpdateUI();
        });
        context_menu.addAction(tr("Toggle button"), [&] {
            const bool toggle_value = !param.Get("toggle", false);
            param.Set("toggle", toggle_value);
            emulated_controller->SetButtonParam(button_id, param);
            UpdateUI();
        });
        context_menu.addAction(tr("Turbo button"), [&] {
            const bool turbo_value = !param.Get("turbo", false);
            param.Set("turbo", turbo_value);
            emulated_controller->SetButtonParam(button_id, param);
            UpdateUI();
        });
    }
    if (param.Has("axis")) {
        context_menu.addAction(tr("Invert axis"), [&] {
            const bool toggle_value = !(param.Get("invert", "+") == "-");
            param.Set("invert", toggle_value ? "-" : "+");
            emulated_controller->SetButtonParam(button_id, param);
            UpdateUI();
        });
        context_menu.addAction(tr("Invert button"), [&] {
            const bool invert_value = !param.Get("inverted", false);
            param.Set("inverted", invert_value);
            emulated_controller->SetButtonParam(button_id, param);
            UpdateUI();
        });
        context_menu.addAction(tr("Set threshold"), [&] {
            const int button_threshold =
                static_cast<int>(param.Get("threshold", 0.5f) * 100.0f);
            const int new_threshold = QInputDialog::getInt(
                this, tr("Set threshold"), tr("Choose a value between 0% and 100%"),
                button_threshold, 0, 100);
            param.Set("threshold", new_threshold / 100.0f);
            if (button_id == Settings::NativeButton::ZL) {
                zl_threshold_ = new_threshold;
            }
            if (button_id == Settings::NativeButton::ZR) {
                zr_threshold_ = new_threshold;
            }
            emulated_controller->SetButtonParam(button_id, param);
            UpdateUI();
        });
        context_menu.addAction(tr("Toggle axis"), [&] {
            const bool toggle_value = !param.Get("toggle", false);
            param.Set("toggle", toggle_value);
            emulated_controller->SetButtonParam(button_id, param);
            UpdateUI();
        });
    }
    context_menu.exec(QPoint(global_x, global_y));
}

void ConfigureInputPlayer::showAnalogMenu(int analog_id, int sub_button_id, int global_x,
                                          int global_y) {
    if (analog_id < 0 || analog_id >= Settings::NativeAnalog::NumAnalogs || sub_button_id < 0
        || sub_button_id >= ANALOG_SUB_BUTTONS_NUM) {
        return;
    }
    QMenu context_menu(this);
    Common::ParamPackage param = emulated_controller->GetStickParam(analog_id);
    context_menu.addAction(tr("Clear"), [&] {
        if (param.Get("engine", "") != "analog_from_button") {
            emulated_controller->SetStickParam(analog_id, {});
            UpdateUI();
            return;
        }
        switch (sub_button_id) {
        case 0:
            param.Erase("up");
            break;
        case 1:
            param.Erase("down");
            break;
        case 2:
            param.Erase("left");
            break;
        case 3:
            param.Erase("right");
            break;
        }
        emulated_controller->SetStickParam(analog_id, param);
        UpdateUI();
    });
    context_menu.addAction(tr("Center axis"), [&] {
        const auto stick_value = emulated_controller->GetSticksValues()[analog_id];
        const float offset_x = stick_value.x.properties.offset;
        const float offset_y = stick_value.y.properties.offset;
        float raw_value_x = stick_value.x.raw_value;
        float raw_value_y = stick_value.y.raw_value;
        if (std::abs(offset_x) < 0.5f) {
            if (raw_value_x > 0) {
                raw_value_x *= 1 + offset_x;
            } else {
                raw_value_x *= 1 - offset_x;
            }
        }
        if (std::abs(offset_x) < 0.5f) {
            if (raw_value_y > 0) {
                raw_value_y *= 1 + offset_y;
            } else {
                raw_value_y *= 1 - offset_y;
            }
        }
        param.Set("offset_x", -raw_value_x + offset_x);
        param.Set("offset_y", -raw_value_y + offset_y);
        emulated_controller->SetStickParam(analog_id, param);
    });
    context_menu.addAction(tr("Invert axis"), [&] {
        if (sub_button_id == 2 || sub_button_id == 3) {
            const bool invert_value = param.Get("invert_x", "+") == "-";
            param.Set("invert_x", invert_value ? "+" : "-");
            emulated_controller->SetStickParam(analog_id, param);
        }
        if (sub_button_id == 0 || sub_button_id == 1) {
            const bool invert_value = param.Get("invert_y", "+") == "-";
            param.Set("invert_y", invert_value ? "+" : "-");
            emulated_controller->SetStickParam(analog_id, param);
        }
        UpdateUI();
    });
    context_menu.exec(QPoint(global_x, global_y));
}

void ConfigureInputPlayer::showModifierMenu(int analog_id, int global_x, int global_y) {
    if (analog_id < 0 || analog_id >= Settings::NativeAnalog::NumAnalogs) {
        return;
    }
    QMenu context_menu(this);
    Common::ParamPackage param = emulated_controller->GetStickParam(analog_id);
    context_menu.addAction(tr("Clear"), [&] {
        param.Set("modifier", "");
        emulated_controller->SetStickParam(analog_id, param);
        UpdateUI();
    });
    context_menu.addAction(tr("Toggle button"), [&] {
        Common::ParamPackage modifier_param{param.Get("modifier", "")};
        const bool toggle_value = !modifier_param.Get("toggle", false);
        modifier_param.Set("toggle", toggle_value);
        param.Set("modifier", modifier_param.Serialize());
        emulated_controller->SetStickParam(analog_id, param);
        UpdateUI();
    });
    context_menu.addAction(tr("Invert button"), [&] {
        Common::ParamPackage modifier_param{param.Get("modifier", "")};
        const bool invert_value = !modifier_param.Get("inverted", false);
        modifier_param.Set("inverted", invert_value);
        param.Set("modifier", modifier_param.Serialize());
        emulated_controller->SetStickParam(analog_id, param);
        UpdateUI();
    });
    context_menu.exec(QPoint(global_x, global_y));
}

void ConfigureInputPlayer::showMotionMenu(int motion_id, int global_x, int global_y) {
    if (motion_id < 0 || motion_id >= Settings::NativeMotion::NumMotions) {
        return;
    }
    QMenu context_menu(this);
    Common::ParamPackage param = emulated_controller->GetMotionParam(motion_id);
    context_menu.addAction(tr("Clear"), [&] {
        emulated_controller->SetMotionParam(motion_id, {});
        UpdateUI();
    });
    if (param.Has("motion")) {
        context_menu.addAction(tr("Set gyro threshold"), [&] {
            const int gyro_threshold = static_cast<int>(param.Get("threshold", 0.007f) * 1000.0f);
            const int new_threshold = QInputDialog::getInt(
                this, tr("Set threshold"), tr("Choose a value between 0% and 100%"),
                gyro_threshold, 0, 100);
            param.Set("threshold", new_threshold / 1000.0f);
            emulated_controller->SetMotionParam(motion_id, param);
        });
        context_menu.addAction(tr("Calibrate sensor"), [&] {
            emulated_controller->StartMotionCalibration();
        });
    }
    context_menu.exec(QPoint(global_x, global_y));
}

void ConfigureInputPlayer::setTriggerThreshold(int button_id, int value) {
    if (button_id == Settings::NativeButton::ZL) {
        zl_threshold_ = value;
    } else if (button_id == Settings::NativeButton::ZR) {
        zr_threshold_ = value;
    } else {
        return;
    }
    Common::ParamPackage param = emulated_controller->GetButtonParam(button_id);
    if (param.Has("threshold")) {
        param.Set("threshold", value / 100.0f);
        emulated_controller->SetButtonParam(button_id, param);
    }
    emit bindingsChanged();
}

void ConfigureInputPlayer::setAnalogDeadzone(int analog_id, int value) {
    if (analog_id < 0 || analog_id >= Settings::NativeAnalog::NumAnalogs) {
        return;
    }
    Common::ParamPackage param = emulated_controller->GetStickParam(analog_id);
    param.Set("deadzone", value / 100.0f);
    emulated_controller->SetStickParam(analog_id, param);
    UpdateAnalogData();
    emit bindingsChanged();
}

void ConfigureInputPlayer::setAnalogModifierRange(int analog_id, int value) {
    if (analog_id < 0 || analog_id >= Settings::NativeAnalog::NumAnalogs) {
        return;
    }
    Common::ParamPackage param = emulated_controller->GetStickParam(analog_id);
    param.Set("modifier_scale", value / 100.0f);
    emulated_controller->SetStickParam(analog_id, param);
    UpdateAnalogData();
    emit bindingsChanged();
}

void ConfigureInputPlayer::setAnalogRange(int analog_id, int value) {
    if (analog_id < 0 || analog_id >= Settings::NativeAnalog::NumAnalogs) {
        return;
    }
    Common::ParamPackage param = emulated_controller->GetStickParam(analog_id);
    param.Set("range", value / 100.0f);
    emulated_controller->SetStickParam(analog_id, param);
    UpdateAnalogData();
    emit bindingsChanged();
}

void ConfigureInputPlayer::mousePressEvent(QMouseEvent* event) {
    if (!input_setter || !event) {
        return;
    }
    const auto button = GRenderWindow::QtButtonToMouseButton(event->button());
    input_subsystem->GetMouse()->PressButton(0, 0, button);
    input_subsystem->GetMouse()->NotifyChanged();
}

void ConfigureInputPlayer::wheelEvent(QWheelEvent* event) {
    if (!input_setter || !event) {
        return;
    }
    const int x = event->angleDelta().x();
    const int y = event->angleDelta().y();
    input_subsystem->GetMouse()->MouseWheelChange(x, y);
    input_subsystem->GetMouse()->NotifyChanged();
}

void ConfigureInputPlayer::keyPressEvent(QKeyEvent* event) {
    if (!input_setter || !event) {
        return;
    }
    event->ignore();
    if (event->key() != Qt::Key_Escape) {
        input_subsystem->GetKeyboard()->PressKey(event->key());
    }
}

bool ConfigureInputPlayer::eventFilter(QObject* object, QEvent* event) {
    if (object == View() && input_setter) {
        switch (event->type()) {
        case QEvent::KeyPress:
            keyPressEvent(static_cast<QKeyEvent*>(event));
            return true;
        case QEvent::MouseButtonPress:
            mousePressEvent(static_cast<QMouseEvent*>(event));
            return true;
        case QEvent::MouseButtonRelease:
            return true;
        case QEvent::Wheel:
            wheelEvent(static_cast<QWheelEvent*>(event));
            return true;
        default:
            break;
        }
    }
    return QmlTab::eventFilter(object, event);
}

void ConfigureInputPlayer::loadProfile(int index) {
    profile_index_ = index;
    emit selectionChanged();
    LoadProfile();
}

void ConfigureInputPlayer::newProfile() {
    CreateProfile();
}

void ConfigureInputPlayer::deleteProfile() {
    DeleteProfile();
}

void ConfigureInputPlayer::saveProfile() {
    SaveProfile();
}

QString ConfigureInputPlayer::CurrentProfileName() const {
    if (profiles == nullptr || profile_index_ < 0) {
        return {};
    }
    const auto names = profiles->GetInputProfileNames();
    if (static_cast<size_t>(profile_index_) >= names.size()) {
        return {};
    }
    return QString::fromStdString(names[static_cast<size_t>(profile_index_)]);
}

void ConfigureInputPlayer::CreateProfile() {
    const auto profile_name =
        LimitableInputDialog::GetText(this, tr("New Profile"), tr("Enter a profile name:"), 1, 30,
                                      LimitableInputDialog::InputLimiter::Filesystem);
    if (profile_name.isEmpty()) {
        return;
    }
    if (!InputProfiles::IsProfileNameValid(profile_name.toStdString())) {
        QMessageBox::critical(this, tr("Create Input Profile"),
                              tr("The given profile name is not valid!"));
        return;
    }
    ApplyConfiguration();
    if (!profiles->CreateProfile(profile_name.toStdString(), player_index)) {
        QMessageBox::critical(this, tr("Create Input Profile"),
                              tr("Failed to create the input profile \"%1\"").arg(profile_name));
        UpdateInputProfiles();
        emit RefreshInputProfiles(player_index);
        return;
    }
    emit RefreshInputProfiles(player_index);
    UpdateInputProfiles();
    profile_index_ = static_cast<int>(profiles->GetInputProfileNames().size()) - 1;
    emit selectionChanged();
}

void ConfigureInputPlayer::DeleteProfile() {
    const QString profile_name = CurrentProfileName();
    if (profile_name.isEmpty()) {
        return;
    }
    if (!profiles->DeleteProfile(profile_name.toStdString())) {
        QMessageBox::critical(this, tr("Delete Input Profile"),
                              tr("Failed to delete the input profile \"%1\"").arg(profile_name));
        UpdateInputProfiles();
        emit RefreshInputProfiles(player_index);
        return;
    }
    emit RefreshInputProfiles(player_index);
    UpdateInputProfiles();
    profile_index_ = -1;
    emit selectionChanged();
}

void ConfigureInputPlayer::LoadProfile() {
    const QString profile_name = CurrentProfileName();
    if (profile_name.isEmpty()) {
        return;
    }
    ApplyConfiguration();
    if (!profiles->LoadProfile(profile_name.toStdString(), player_index)) {
        QMessageBox::critical(this, tr("Load Input Profile"),
                              tr("Failed to load the input profile \"%1\"").arg(profile_name));
        UpdateInputProfiles();
        emit RefreshInputProfiles(player_index);
        return;
    }
    LoadConfiguration();
}

void ConfigureInputPlayer::SaveProfile() {
    static constexpr size_t HANDHELD_INDEX = 8;
    const QString profile_name = CurrentProfileName();
    if (profile_name.isEmpty()) {
        return;
    }
    ApplyConfiguration();
    const bool is_handheld = player_index == 0 && emulated_controller->GetNpadIdType() ==
                                                      Core::HID::NpadIdType::Handheld;
    const auto profile_player_index = is_handheld ? HANDHELD_INDEX : player_index;
    if (!profiles->SaveProfile(profile_name.toStdString(), profile_player_index)) {
        QMessageBox::critical(this, tr("Save Input Profile"),
                              tr("Failed to save the input profile \"%1\"").arg(profile_name));
        UpdateInputProfiles();
        emit RefreshInputProfiles(player_index);
        return;
    }
}
