// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <iterator>
#include <thread>

#include <QCoreApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QUrl>
#include <QVariantMap>

#include "common/assert.h"
#include "common/settings.h"
#include "common/settings_enums.h"
#include "common/string_util.h"
#include "core/core.h"
#include "core/hle/service/sm.h"
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#include "hid_core/hid_types.h"
#include "hid_core/resources/npad/npad.h"
#include "yuzu/applets/qt_controller.h"
#include "yuzu/configuration/configure_input.h"
#include "yuzu/configuration/configure_input_profile_dialog.h"
#include "yuzu/configuration/configure_motion_touch.h"
#include "yuzu/configuration/configure_vibration.h"
#include "yuzu/configuration/input_profiles.h"
#include "yuzu/main_window.h"
#include "yuzu/util/controller_navigation.h"

namespace {

void UpdateController(Core::HID::EmulatedController* controller,
                      Core::HID::NpadStyleIndex controller_type, bool connected) {
    if (controller->IsConnected(true)) {
        controller->Disconnect();
    }
    controller->SetNpadStyleIndex(controller_type);
    if (connected) {
        controller->Connect(true);
    }
}

bool IsControllerCompatible(Core::HID::NpadStyleIndex controller_type,
                            Core::Frontend::ControllerParameters parameters) {
    switch (controller_type) {
    case Core::HID::NpadStyleIndex::Fullkey:
        return parameters.allow_pro_controller;
    case Core::HID::NpadStyleIndex::JoyconDual:
        return parameters.AllowsJoyDual();
    case Core::HID::NpadStyleIndex::JoyconLeft:
        return parameters.allow_left_joycon;
    case Core::HID::NpadStyleIndex::JoyconRight:
        return parameters.allow_right_joycon;
    case Core::HID::NpadStyleIndex::Handheld:
        return parameters.enable_single_mode && parameters.allow_handheld;
    case Core::HID::NpadStyleIndex::GameCube:
        return parameters.allow_gamecube_controller;
    default:
        return false;
    }
}

}

QtControllerSelectorDialog::QtControllerSelectorDialog(
    QWidget* parent, Core::Frontend::ControllerParameters parameters_,
    InputCommon::InputSubsystem* input_subsystem_, Core::System& system_)
    : QmlDialog(parent), parameters(std::move(parameters_)), input_subsystem{input_subsystem_},
      input_profiles(std::make_unique<InputProfiles>()), system{system_} {
    setObjectName(QStringLiteral("controllerSelectorDialog"));
    setWindowTitle(tr("Controller Applet"));

    SetSupportedControllers();
    DisableUnsupportedPlayers();

    for (std::size_t player_index = 0; player_index < NUM_PLAYERS; ++player_index) {
        SetEmulatedControllers(player_index);
    }

    LoadConfiguration();

    controller_navigation = new ControllerNavigation(system.HIDCore(), this);

    for (std::size_t i = 0; i < NUM_PLAYERS; ++i) {
        SetExplainText(i);
        UpdateControllerIcon(i);
        UpdateLEDPattern(i);
        UpdateBorderColor(i);
    }

    connect(controller_navigation, &ControllerNavigation::TriggerKeyboardEvent, this,
            [this](Qt::Key key) {
                QKeyEvent* event = new QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier);
                QCoreApplication::postEvent(this, event);
            });

    Expose(QStringLiteral("controllers"), this);

    if (!(CheckIfParametersMet() && parameters.enable_single_mode) &&
        !parameters.keep_controllers_connected) {
        for (std::size_t i = 0; i < NUM_PLAYERS; ++i) {
            if (!player_states[i].connected) {
                continue;
            }
            const bool reconnect_first = i < NUM_PLAYERS - 1 && player_states[i + 1].connected;
            PropagatePlayerNumberChanged(i, false, reconnect_first);
        }
    }

    LoadQml(QUrl{QStringLiteral("qrc:/qml/ControllerSelector.qml")});
}

QtControllerSelectorDialog::~QtControllerSelectorDialog() {
    controller_navigation->UnloadController();
    system.HIDCore().DisableAllControllerConfiguration();
}

int QtControllerSelectorDialog::exec() {
    if (parameters_met && parameters.enable_single_mode) {
        return QDialog::Accepted;
    }
    return QDialog::exec();
}

QVariantList QtControllerSelectorDialog::players() const {
    QVariantList list;
    for (const auto& player : player_states) {
        QVariantMap entry;
        entry.insert(QStringLiteral("connected"), player.connected);
        entry.insert(QStringLiteral("enabled"), player.enabled);
        entry.insert(QStringLiteral("visible"), player.visible);
        entry.insert(QStringLiteral("connectedBoxVisible"), player.connected_box_visible);
        entry.insert(QStringLiteral("emulatedIndex"), player.emulated_index);
        entry.insert(QStringLiteral("emulatedNames"), player.emulated_names);
        entry.insert(QStringLiteral("icon"), player.icon);
        entry.insert(QStringLiteral("explain"), player.explain);
        entry.insert(QStringLiteral("border"), player.border);
        entry.insert(QStringLiteral("hasBorder"), player.border.isValid());
        QVariantList leds;
        for (const bool led : player.leds) {
            leds.append(led);
        }
        entry.insert(QStringLiteral("leds"), leds);
        list.append(entry);
    }
    return list;
}

void QtControllerSelectorDialog::setDocked(bool value) {
    if (docked_ == value) {
        return;
    }
    docked_ = value;
    emit dockedChanged();
}

void QtControllerSelectorDialog::setVibrationEnabled(bool value) {
    if (vibration_enabled == value) {
        return;
    }
    vibration_enabled = value;
    emit optionsChanged();
}

void QtControllerSelectorDialog::setMotionEnabled(bool value) {
    if (motion_enabled == value) {
        return;
    }
    motion_enabled = value;
    emit optionsChanged();
}

void QtControllerSelectorDialog::togglePlayer(int player_index, bool checked) {
    if (player_index < 0 || player_index >= static_cast<int>(NUM_PLAYERS)) {
        return;
    }
    const auto i = static_cast<std::size_t>(player_index);
    if (!player_states[i].enabled || player_states[i].connected == checked) {
        return;
    }
    const bool reconnect_first = !checked && i < NUM_PLAYERS - 1 && player_states[i + 1].connected;
    PropagatePlayerNumberChanged(i, checked, reconnect_first);
}

void QtControllerSelectorDialog::setEmulatedIndex(int player_index, int index) {
    if (player_index < 0 || player_index >= static_cast<int>(NUM_PLAYERS)) {
        return;
    }
    const auto i = static_cast<std::size_t>(player_index);
    auto& player = player_states[i];
    if (index < 0 || index >= player.emulated_names.size() || player.emulated_index == index) {
        return;
    }
    player.emulated_index = index;

    UpdateControllerIcon(i);
    UpdateControllerState(i);
    UpdateLEDPattern(i);
    CheckIfParametersMet();

    if (i == 0) {
        UpdateDockedState(GetControllerTypeFromIndex(index, i) ==
                          Core::HID::NpadStyleIndex::Handheld);
    }
    emit playersChanged();
}

void QtControllerSelectorDialog::acceptConfiguration() {
    if (!parameters_met) {
        SetErrorVisible(true);
        return;
    }
    ApplyConfiguration();
    accept();
}

void QtControllerSelectorDialog::ApplyConfiguration() {
    const bool pre_docked_mode = Settings::IsDockedMode();
    Settings::values.use_docked_mode.SetValue(docked_ ? Settings::ConsoleMode::Docked
                                                      : Settings::ConsoleMode::Handheld);
    OnDockedModeChanged(pre_docked_mode, docked_, system);

    Settings::values.vibration_enabled.SetValue(vibration_enabled);
    Settings::values.motion_enabled.SetValue(motion_enabled);
}

void QtControllerSelectorDialog::LoadConfiguration() {
    system.HIDCore().EnableAllControllerConfiguration();

    const auto* handheld = system.HIDCore().GetEmulatedController(Core::HID::NpadIdType::Handheld);
    for (std::size_t index = 0; index < NUM_PLAYERS; ++index) {
        const auto* controller = system.HIDCore().GetEmulatedControllerByIndex(index);
        const auto connected =
            controller->IsConnected(true) || (index == 0 && handheld->IsConnected(true));
        player_states[index].connected = connected;
        player_states[index].emulated_index =
            GetIndexFromControllerType(controller->GetNpadStyleIndex(true), index);
    }

    UpdateDockedState(handheld->IsConnected(true));

    vibration_enabled = Settings::values.vibration_enabled.GetValue();
    motion_enabled = Settings::values.motion_enabled.GetValue();
}

void QtControllerSelectorDialog::configureVibration() {
    ConfigureVibration dialog(this, system.HIDCore());

    dialog.setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint |
                          Qt::WindowSystemMenuHint);
    dialog.setWindowModality(Qt::WindowModal);

    if (dialog.exec() == QDialog::Accepted) {
        dialog.ApplyConfiguration();
    }
}

void QtControllerSelectorDialog::configureMotionTouch() {
    ConfigureMotionTouch dialog(this, input_subsystem);

    dialog.setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint |
                          Qt::WindowSystemMenuHint);
    dialog.setWindowModality(Qt::WindowModal);

    if (dialog.exec() == QDialog::Accepted) {
        dialog.ApplyConfiguration();
    }
}

void QtControllerSelectorDialog::configureInputProfiles() {
    ConfigureInputProfileDialog dialog(this, input_subsystem, input_profiles.get(), system);

    dialog.setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint |
                          Qt::WindowSystemMenuHint);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.exec();
}

int QtControllerSelectorDialog::ConnectedPlayerCount() const {
    return static_cast<int>(std::count_if(player_states.begin(), player_states.end(),
                                          [](const Player& player) { return player.connected; }));
}

void QtControllerSelectorDialog::keyPressEvent(QKeyEvent* evt) {
    const auto num_connected_players = ConnectedPlayerCount();

    const auto min_supported_players = parameters.enable_single_mode ? 1 : parameters.min_players;
    const auto max_supported_players = parameters.enable_single_mode ? 1 : parameters.max_players;

    if (evt->key() == Qt::Key_Enter || evt->key() == Qt::Key_Return) {
        acceptConfiguration();
        return;
    } else if (evt->key() == Qt::Key_Left && num_connected_players > min_supported_players) {
        SetConnected(static_cast<std::size_t>(num_connected_players - 1), false);
        emit playersChanged();
        return;
    } else if (evt->key() == Qt::Key_Right && num_connected_players < max_supported_players) {
        SetErrorVisible(false);
        SetConnected(static_cast<std::size_t>(num_connected_players), true);
        emit playersChanged();
        return;
    }
    QDialog::keyPressEvent(evt);
}

bool QtControllerSelectorDialog::CheckIfParametersMet() {
    const auto num_connected_players = ConnectedPlayerCount();

    const auto min_supported_players = parameters.enable_single_mode ? 1 : parameters.min_players;
    const auto max_supported_players = parameters.enable_single_mode ? 1 : parameters.max_players;

    if (num_connected_players < min_supported_players ||
        num_connected_players > max_supported_players) {
        parameters_met = false;
        return parameters_met;
    }

    const auto all_controllers_compatible = [this] {
        for (std::size_t index = 0; index < NUM_PLAYERS; ++index) {
            const auto& player = player_states[index];
            if (!player.connected || !player.enabled) {
                continue;
            }

            const auto compatible = IsControllerCompatible(
                GetControllerTypeFromIndex(player.emulated_index, index), parameters);

            if (!compatible) {
                return false;
            }
        }

        return true;
    }();

    parameters_met = all_controllers_compatible;
    return parameters_met;
}

void QtControllerSelectorDialog::SetSupportedControllers() {
    const QString icon_theme = [] {
        if (QIcon::themeName().contains(QStringLiteral("dark"))) {
            return QStringLiteral("_dark");
        } else if (QIcon::themeName().contains(QStringLiteral("midnight"))) {
            return QStringLiteral("_midnight");
        } else {
            return QString{};
        }
    }();

    const auto icon = [&icon_theme](const char* name, bool allowed) {
        return QStringLiteral("qrc:/controller/%1%2%3")
            .arg(QLatin1String(name), icon_theme,
                 allowed ? QString{} : QStringLiteral("_disabled"));
    };

    supported_icons = {
        icon("applet_handheld", parameters.enable_single_mode && parameters.allow_handheld),
        icon("applet_dual_joycon", parameters.AllowsJoyDual()),
        icon("applet_joycon_left", parameters.allow_left_joycon),
        icon("applet_joycon_right", parameters.allow_right_joycon),
        icon("applet_pro_controller",
             parameters.allow_pro_controller || parameters.allow_gamecube_controller),
    };

    if (parameters.enable_single_mode) {
        players_supported = QStringLiteral("1");
        return;
    }

    if (parameters.min_players == parameters.max_players) {
        players_supported = QStringLiteral("%1").arg(parameters.max_players);
    } else {
        players_supported =
            QStringLiteral("%1 - %2").arg(parameters.min_players).arg(parameters.max_players);
    }
}

void QtControllerSelectorDialog::SetEmulatedControllers(std::size_t player_index) {
    const auto npad_style_set = system.HIDCore().GetSupportedStyleTag();
    auto& player = player_states[player_index];

    player.emulated_names.clear();
    player.emulated_types.clear();

    const auto add_item = [&](Core::HID::NpadStyleIndex controller_type,
                              const QString& controller_name) {
        player.emulated_types.push_back(controller_type);
        player.emulated_names.append(controller_name);
    };

    if (npad_style_set.fullkey == 1) {
        add_item(Core::HID::NpadStyleIndex::Fullkey, tr("Pro Controller"));
    }

    if (npad_style_set.SupportsJoyDual()) {
        add_item(Core::HID::NpadStyleIndex::JoyconDual,
                 npad_style_set.RequestsJoyDual2() ? tr("Joy-Con 2 Pair") : tr("Dual Joycons"));
    }

    if (npad_style_set.SupportsJoyLeft()) {
        add_item(Core::HID::NpadStyleIndex::JoyconLeft, tr("Left Joycon"));
    }

    if (npad_style_set.SupportsJoyRight()) {
        add_item(Core::HID::NpadStyleIndex::JoyconRight, tr("Right Joycon"));
    }

    if (player_index == 0 && npad_style_set.handheld == 1) {
        add_item(Core::HID::NpadStyleIndex::Handheld, tr("Handheld"));
    }

    if (npad_style_set.gamecube == 1) {
        add_item(Core::HID::NpadStyleIndex::GameCube, tr("GameCube Controller"));
    }

    if (!Settings::values.enable_all_controllers) {
        return;
    }

    if (npad_style_set.palma == 1) {
        add_item(Core::HID::NpadStyleIndex::Pokeball, tr("Poke Ball Plus"));
    }

    if (npad_style_set.lark == 1) {
        add_item(Core::HID::NpadStyleIndex::NES, tr("NES Controller"));
    }

    if (npad_style_set.lucia == 1) {
        add_item(Core::HID::NpadStyleIndex::SNES, tr("SNES Controller"));
    }

    if (npad_style_set.lagoon == 1) {
        add_item(Core::HID::NpadStyleIndex::N64, tr("N64 Controller"));
    }

    if (npad_style_set.lager == 1) {
        add_item(Core::HID::NpadStyleIndex::SegaGenesis, tr("Sega Genesis"));
    }
}

Core::HID::NpadStyleIndex QtControllerSelectorDialog::GetControllerTypeFromIndex(
    int index, std::size_t player_index) const {
    const auto& types = player_states[player_index].emulated_types;

    if (index < 0 || static_cast<std::size_t>(index) >= types.size()) {
        return Core::HID::NpadStyleIndex::Fullkey;
    }

    return types[static_cast<std::size_t>(index)];
}

int QtControllerSelectorDialog::GetIndexFromControllerType(Core::HID::NpadStyleIndex type,
                                                           std::size_t player_index) const {
    const auto& types = player_states[player_index].emulated_types;

    const auto it = std::find(types.begin(), types.end(), type);

    if (it == types.end()) {
        return 0;
    }

    return static_cast<int>(std::distance(types.begin(), it));
}

void QtControllerSelectorDialog::UpdateControllerIcon(std::size_t player_index) {
    auto& player = player_states[player_index];
    if (!player.connected) {
        player.icon.clear();
        return;
    }

    const QString name = [this, &player, player_index] {
        switch (GetControllerTypeFromIndex(player.emulated_index, player_index)) {
        case Core::HID::NpadStyleIndex::Fullkey:
        case Core::HID::NpadStyleIndex::GameCube:
            return QStringLiteral("applet_pro_controller");
        case Core::HID::NpadStyleIndex::JoyconDual:
            return QStringLiteral("applet_dual_joycon");
        case Core::HID::NpadStyleIndex::JoyconLeft:
            return QStringLiteral("applet_joycon_left");
        case Core::HID::NpadStyleIndex::JoyconRight:
            return QStringLiteral("applet_joycon_right");
        case Core::HID::NpadStyleIndex::Handheld:
            return QStringLiteral("applet_handheld");
        default:
            return QString{};
        }
    }();

    if (name.isEmpty()) {
        player.icon.clear();
        return;
    }

    const QString icon_theme = [] {
        if (QIcon::themeName().contains(QStringLiteral("dark"))) {
            return QStringLiteral("_dark");
        } else if (QIcon::themeName().contains(QStringLiteral("midnight"))) {
            return QStringLiteral("_midnight");
        } else {
            return QString{};
        }
    }();

    player.icon = QStringLiteral("qrc:/controller/%1%2").arg(name, icon_theme);
}

void QtControllerSelectorDialog::UpdateControllerState(std::size_t player_index) {
    auto* controller = system.HIDCore().GetEmulatedControllerByIndex(player_index);
    const auto& player = player_states[player_index];

    const auto controller_type = GetControllerTypeFromIndex(player.emulated_index, player_index);
    const auto player_connected =
        player.connected && controller_type != Core::HID::NpadStyleIndex::Handheld;

    if (controller->GetNpadStyleIndex(true) == controller_type &&
        controller->IsConnected(true) == player_connected) {
        return;
    }

    UpdateController(controller, controller_type, false);

    if (player_index == 0) {
        if (controller_type == Core::HID::NpadStyleIndex::Handheld) {
            auto* handheld =
                system.HIDCore().GetEmulatedController(Core::HID::NpadIdType::Handheld);
            UpdateController(handheld, Core::HID::NpadStyleIndex::Handheld, player.connected);
        }
    }

    UpdateController(controller, controller_type, player_connected);
}

void QtControllerSelectorDialog::UpdateLEDPattern(std::size_t player_index) {
    auto& player = player_states[player_index];
    if (!player.connected || GetControllerTypeFromIndex(player.emulated_index, player_index) ==
                                 Core::HID::NpadStyleIndex::Handheld) {
        player.leds = {};
        return;
    }

    const auto* controller = system.HIDCore().GetEmulatedControllerByIndex(player_index);
    const auto led_pattern = controller->GetLedPattern();
    player.leds = {led_pattern.position1 != 0, led_pattern.position2 != 0,
                   led_pattern.position3 != 0, led_pattern.position4 != 0};
}

void QtControllerSelectorDialog::UpdateBorderColor(std::size_t player_index) {
    auto& player = player_states[player_index];
    if (!parameters.enable_border_color ||
        player_index >= static_cast<std::size_t>(parameters.max_players) ||
        player_index >= parameters.border_colors.size() || player.border.isValid()) {
        return;
    }

    const auto& color = parameters.border_colors[player_index];
    player.border = QColor(color[0], color[1], color[2], color[3]);
}

void QtControllerSelectorDialog::SetExplainText(std::size_t player_index) {
    if (!parameters.enable_explain_text ||
        player_index >= static_cast<std::size_t>(parameters.max_players) ||
        player_index >= parameters.explain_text.size()) {
        return;
    }

    player_states[player_index].explain = QString::fromStdString(
        Common::StringFromFixedZeroTerminatedBuffer(parameters.explain_text[player_index].data(),
                                                    parameters.explain_text[player_index].size()));
}

void QtControllerSelectorDialog::UpdateDockedState(bool is_handheld) {
    docked_enabled = !is_handheld;
    docked_ = is_handheld ? false : Settings::IsDockedMode();
    emit dockedChanged();
}

void QtControllerSelectorDialog::SetErrorVisible(bool visible) {
    if (error_visible == visible) {
        return;
    }
    error_visible = visible;
    emit errorVisibleChanged();
}

void QtControllerSelectorDialog::SetConnected(std::size_t player_index, bool connected) {
    if (player_states[player_index].connected == connected) {
        return;
    }
    player_states[player_index].connected = connected;

    UpdateControllerIcon(player_index);
    UpdateControllerState(player_index);
    UpdateLEDPattern(player_index);
    UpdateBorderColor(player_index);
    CheckIfParametersMet();
}

void QtControllerSelectorDialog::PropagatePlayerNumberChanged(size_t player_index, bool checked,
                                                              bool reconnect_current) {
    SetConnected(player_index, checked);
    SetErrorVisible(false);

    if (checked) {
        if (player_index > 0) {
            PropagatePlayerNumberChanged(player_index - 1, checked);
        }
    } else {
        if (player_index < NUM_PLAYERS - 1) {
            PropagatePlayerNumberChanged(player_index + 1, checked);
        }
    }

    if (reconnect_current) {
        SetConnected(player_index, true);
    }
    emit playersChanged();
}

void QtControllerSelectorDialog::DisableUnsupportedPlayers() {
    const auto max_supported_players = parameters.enable_single_mode ? 1 : parameters.max_players;

    if (max_supported_players <= 0 || max_supported_players > static_cast<int>(NUM_PLAYERS)) {
        ASSERT(false);
        return;
    }

    for (std::size_t index = max_supported_players; index < NUM_PLAYERS; ++index) {
        auto* controller = system.HIDCore().GetEmulatedControllerByIndex(index);
        UpdateController(controller, controller->GetNpadStyleIndex(true), false);
        auto& player = player_states[index];
        if (max_supported_players <= 4) {
            player.visible = false;
        }
        player.enabled = false;
        player.connected_box_visible = false;
    }
}

QtControllerSelector::QtControllerSelector(MainWindow& parent) {
    connect(this, &QtControllerSelector::MainWindowReconfigureControllers, &parent,
            &MainWindow::ControllerSelectorReconfigureControllers, Qt::QueuedConnection);
    connect(this, &QtControllerSelector::MainWindowRequestExit, &parent,
            &MainWindow::ControllerSelectorRequestExit, Qt::QueuedConnection);
    connect(&parent, &MainWindow::ControllerSelectorReconfigureFinished, this,
            &QtControllerSelector::MainWindowReconfigureFinished, Qt::QueuedConnection);
}

QtControllerSelector::~QtControllerSelector() = default;

void QtControllerSelector::Close() const {
    callback = {};
    emit MainWindowRequestExit();
}

void QtControllerSelector::ReconfigureControllers(
    ReconfigureCallback callback_, const Core::Frontend::ControllerParameters& parameters) const {
    callback = std::move(callback_);
    emit MainWindowReconfigureControllers(parameters);
}

void QtControllerSelector::MainWindowReconfigureFinished(bool is_success) {
    if (callback) {
        callback(is_success);
    }
}
