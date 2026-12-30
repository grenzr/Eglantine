// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <memory>
#include <vector>
#include <QColor>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include "core/frontend/applets/controller.h"
#include "yuzu/util/qml_dialog.h"

class MainWindow;
class QKeyEvent;

class InputProfiles;

namespace InputCommon {
class InputSubsystem;
}

namespace Core {
class System;
}

namespace Core::HID {
class HIDCore;
enum class NpadStyleIndex : u8;
}

class ControllerNavigation;

class QtControllerSelectorDialog final : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QStringList supportedIcons READ supportedIcons CONSTANT)
    Q_PROPERTY(QString playersSupported READ playersSupported CONSTANT)
    Q_PROPERTY(QVariantList players READ players NOTIFY playersChanged)
    Q_PROPERTY(bool parametersMet READ parametersMet NOTIFY playersChanged)
    Q_PROPERTY(bool errorVisible READ errorVisible NOTIFY errorVisibleChanged)
    Q_PROPERTY(bool docked READ docked WRITE setDocked NOTIFY dockedChanged)
    Q_PROPERTY(bool dockedEnabled READ dockedEnabled NOTIFY dockedChanged)
    Q_PROPERTY(
        bool vibrationEnabled READ vibrationEnabled WRITE setVibrationEnabled NOTIFY optionsChanged)
    Q_PROPERTY(bool motionEnabled READ motionEnabled WRITE setMotionEnabled NOTIFY optionsChanged)

public:
    explicit QtControllerSelectorDialog(QWidget* parent,
                                        Core::Frontend::ControllerParameters parameters_,
                                        InputCommon::InputSubsystem* input_subsystem_,
                                        Core::System& system_);
    ~QtControllerSelectorDialog() override;

    int exec() override;

    void keyPressEvent(QKeyEvent* evt) override;

    [[nodiscard]] QStringList supportedIcons() const {
        return supported_icons;
    }
    [[nodiscard]] QString playersSupported() const {
        return players_supported;
    }
    [[nodiscard]] QVariantList players() const;
    [[nodiscard]] bool parametersMet() const {
        return parameters_met;
    }
    [[nodiscard]] bool errorVisible() const {
        return error_visible;
    }
    [[nodiscard]] bool docked() const {
        return docked_;
    }
    [[nodiscard]] bool dockedEnabled() const {
        return docked_enabled;
    }
    [[nodiscard]] bool vibrationEnabled() const {
        return vibration_enabled;
    }
    [[nodiscard]] bool motionEnabled() const {
        return motion_enabled;
    }

    void setDocked(bool value);
    void setVibrationEnabled(bool value);
    void setMotionEnabled(bool value);

    Q_INVOKABLE void togglePlayer(int player_index, bool checked);
    Q_INVOKABLE void setEmulatedIndex(int player_index, int index);
    Q_INVOKABLE void acceptConfiguration();
    Q_INVOKABLE void configureVibration();
    Q_INVOKABLE void configureMotionTouch();
    Q_INVOKABLE void configureInputProfiles();

signals:
    void playersChanged();
    void errorVisibleChanged();
    void dockedChanged();
    void optionsChanged();

private:
    static constexpr std::size_t NUM_PLAYERS = 8;

    struct Player {
        bool connected{};
        bool enabled{true};
        bool visible{true};
        bool connected_box_visible{true};
        int emulated_index{};
        QString icon;
        std::array<bool, 4> leds{};
        QString explain;
        QColor border;
        QStringList emulated_names;
        std::vector<Core::HID::NpadStyleIndex> emulated_types;
    };

    void ApplyConfiguration();

    void LoadConfiguration();

    bool CheckIfParametersMet();

    void SetSupportedControllers();

    void SetEmulatedControllers(std::size_t player_index);

    Core::HID::NpadStyleIndex GetControllerTypeFromIndex(int index, std::size_t player_index) const;

    int GetIndexFromControllerType(Core::HID::NpadStyleIndex type, std::size_t player_index) const;

    void UpdateControllerIcon(std::size_t player_index);

    void UpdateControllerState(std::size_t player_index);

    void UpdateLEDPattern(std::size_t player_index);

    void UpdateBorderColor(std::size_t player_index);

    void SetExplainText(std::size_t player_index);

    void UpdateDockedState(bool is_handheld);

    void SetConnected(std::size_t player_index, bool connected);

    void PropagatePlayerNumberChanged(size_t player_index, bool checked,
                                      bool reconnect_current = false);

    void DisableUnsupportedPlayers();

    void SetErrorVisible(bool visible);

    int ConnectedPlayerCount() const;

    Core::Frontend::ControllerParameters parameters;

    InputCommon::InputSubsystem* input_subsystem;

    std::unique_ptr<InputProfiles> input_profiles;

    Core::System& system;

    ControllerNavigation* controller_navigation = nullptr;

    bool parameters_met{false};
    bool error_visible{false};
    bool docked_{true};
    bool docked_enabled{true};
    bool vibration_enabled{};
    bool motion_enabled{};

    QStringList supported_icons;
    QString players_supported;

    std::array<Player, NUM_PLAYERS> player_states;
};

class QtControllerSelector final : public QObject, public Core::Frontend::ControllerApplet {
    Q_OBJECT

public:
    explicit QtControllerSelector(MainWindow& parent);
    ~QtControllerSelector() override;

    void Close() const override;
    void ReconfigureControllers(
        ReconfigureCallback callback_,
        const Core::Frontend::ControllerParameters& parameters) const override;

signals:
    void MainWindowReconfigureControllers(
        const Core::Frontend::ControllerParameters& parameters) const;
    void MainWindowRequestExit() const;

private:
    void MainWindowReconfigureFinished(bool is_success);

    mutable ReconfigureCallback callback;
};
