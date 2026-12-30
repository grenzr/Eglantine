// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <memory>

#include <QList>
#include <QString>
#include <QVariantList>
#include <QWidget>

#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

namespace Common {
class ParamPackage;
}

namespace InputCommon {
class InputSubsystem;
}

class QEvent;
class QKeySequence;
class QTimer;

class ConfigureInputAdvanced;
class ConfigureInputPlayer;
class ConfigureHotkeys;
class InputProfiles;

void OnDockedModeChanged(bool last_state, bool new_state, Core::System& system);

class ConfigureInput : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(bool consoleDocked READ consoleDocked WRITE setConsoleDocked NOTIFY consoleSettingsChanged)
    Q_PROPERTY(bool consoleModeLocked READ consoleModeLocked NOTIFY consoleSettingsChanged)
    Q_PROPERTY(bool vibrationEnabled READ vibrationEnabled WRITE setVibrationEnabled NOTIFY consoleSettingsChanged)
    Q_PROPERTY(bool motionEnabled READ motionEnabled WRITE setMotionEnabled NOTIFY consoleSettingsChanged)
    Q_PROPERTY(QVariantList connectedPlayers READ connectedPlayers NOTIFY connectedPlayersChanged)
    Q_PROPERTY(bool sw2Available READ sw2Available CONSTANT)
    Q_PROPERTY(QString sw2StatusText READ sw2StatusText NOTIFY sw2StateChanged)
    Q_PROPERTY(QString sw2ScannerBadge READ sw2ScannerBadge NOTIFY sw2StateChanged)
    Q_PROPERTY(bool sw2Scanning READ sw2Scanning NOTIFY sw2StateChanged)
    Q_PROPERTY(bool sw2MouseEnabled READ sw2MouseEnabled WRITE setSw2MouseEnabled NOTIFY sw2SettingsChanged)
    Q_PROPERTY(int sw2MouseSource READ sw2MouseSource WRITE setSw2MouseSource NOTIFY sw2SettingsChanged)
    Q_PROPERTY(int sw2MouseHand READ sw2MouseHand WRITE setSw2MouseHand NOTIFY sw2SettingsChanged)
    Q_PROPERTY(int sw2MouseSensitivity READ sw2MouseSensitivity WRITE setSw2MouseSensitivity NOTIFY sw2SettingsChanged)
    Q_PROPERTY(int sw2GlAction READ sw2GlAction WRITE setSw2GlAction NOTIFY sw2SettingsChanged)
    Q_PROPERTY(int sw2GrAction READ sw2GrAction WRITE setSw2GrAction NOTIFY sw2SettingsChanged)
    Q_PROPERTY(int sw2CAction READ sw2CAction WRITE setSw2CAction NOTIFY sw2SettingsChanged)
    Q_PROPERTY(QVariantList players READ players NOTIFY playersChanged)
    Q_PROPERTY(QObject* advanced READ advancedObject CONSTANT)
    Q_PROPERTY(QObject* hotkeys READ hotkeysObject CONSTANT)

public:
    explicit ConfigureInput(Core::System& system_, QWidget* parent = nullptr);
    ~ConfigureInput() override;

    void Initialize(InputCommon::InputSubsystem* input_subsystem_, std::size_t max_players = 8);

    void ApplyConfiguration() override;
    void SetConfiguration() override {}

    QList<QWidget*> GetSubTabs() const;

    [[nodiscard]] QVariantList players() const;
    [[nodiscard]] QObject* advancedObject() const;
    [[nodiscard]] QObject* hotkeysObject() const;
    void setHotkeys(ConfigureHotkeys* hotkeys);

    [[nodiscard]] bool consoleDocked() const {
        return console_docked_;
    }
    void setConsoleDocked(bool docked);
    [[nodiscard]] bool consoleModeLocked() const {
        return console_mode_locked_;
    }
    [[nodiscard]] bool vibrationEnabled() const {
        return vibration_enabled_;
    }
    void setVibrationEnabled(bool enabled);
    [[nodiscard]] bool motionEnabled() const {
        return motion_enabled_;
    }
    void setMotionEnabled(bool enabled);
    [[nodiscard]] QVariantList connectedPlayers() const;

    [[nodiscard]] bool sw2Available() const;
    [[nodiscard]] QString sw2StatusText() const {
        return sw2_status_text_;
    }
    [[nodiscard]] QString sw2ScannerBadge() const {
        return sw2_scanner_badge_;
    }
    [[nodiscard]] bool sw2Scanning() const {
        return sw2_scanning_;
    }
    [[nodiscard]] bool sw2MouseEnabled() const {
        return sw2_mouse_enabled_;
    }
    void setSw2MouseEnabled(bool enabled);
    [[nodiscard]] int sw2MouseSource() const {
        return sw2_mouse_source_;
    }
    void setSw2MouseSource(int source);
    [[nodiscard]] int sw2MouseHand() const {
        return sw2_mouse_hand_;
    }
    void setSw2MouseHand(int hand);
    [[nodiscard]] int sw2MouseSensitivity() const {
        return sw2_mouse_sensitivity_;
    }
    void setSw2MouseSensitivity(int sensitivity);
    [[nodiscard]] int sw2GlAction() const {
        return sw2_gl_action_;
    }
    void setSw2GlAction(int action);
    [[nodiscard]] int sw2GrAction() const {
        return sw2_gr_action_;
    }
    void setSw2GrAction(int action);
    [[nodiscard]] int sw2CAction() const {
        return sw2_c_action_;
    }
    void setSw2CAction(int action);

    Q_INVOKABLE void setPlayerConnected(int player_index, bool connected);
    Q_INVOKABLE void restoreConsoleDefaults();
    Q_INVOKABLE void openVibrationDialog();
    Q_INVOKABLE void openMotionDialog();
    Q_INVOKABLE void toggleSw2Scan();
    Q_INVOKABLE void toggleSw2JoinSplit();
    Q_INVOKABLE void openSwitch2ConfigDialog();
    Q_INVOKABLE void openTouchscreenConfigDialog();
    Q_INVOKABLE void openDebugControllerDialog();
    Q_INVOKABLE void openRingControllerDialog();
    Q_INVOKABLE void openCameraDialog();
    Q_INVOKABLE void openMousePanningDialog();
    Q_INVOKABLE void refreshDevices();

signals:
    void consoleSettingsChanged();
    void connectedPlayersChanged();
    void sw2StateChanged();
    void sw2SettingsChanged();
    void playersChanged();
    void hotkeyTriggered(const QString& name);

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    void UpdateDockedState(bool is_handheld);
    void UpdateAllInputDevices();
    void UpdateAllInputProfiles(std::size_t player_index);
    void PropagatePlayerNumberChanged(std::size_t player_index, bool checked,
                                      bool reconnect_current = false);
    void SetConnectedFlag(std::size_t player_index, bool checked);

    void LoadConfiguration();
    void LoadPlayerControllerIndices();
    void LoadSwitch2QuickControls();
    void ApplySwitch2QuickControls();
    void RefreshSwitch2QuickStatus();
    [[nodiscard]] QString FindHotkeyName(const QKeySequence& pressed) const;
    void CloseDialogs();

    std::unique_ptr<InputProfiles> profiles;

    std::array<ConfigureInputPlayer*, 8> player_controllers{};
    ConfigureInputAdvanced* advanced = nullptr;
    ConfigureHotkeys* hotkeys_ = nullptr;
    InputCommon::InputSubsystem* input_subsystem = nullptr;

    std::size_t max_players = 8;
    bool console_docked_ = true;
    bool console_mode_locked_ = false;
    bool vibration_enabled_ = true;
    bool motion_enabled_ = true;
    std::array<bool, 8> connected_flags_{};

    QString sw2_status_text_;
    QString sw2_scanner_badge_;
    bool sw2_scanning_ = false;
    bool sw2_mouse_enabled_ = true;
    int sw2_mouse_source_ = 0;
    int sw2_mouse_hand_ = 0;
    int sw2_mouse_sensitivity_ = 100;
    int sw2_gl_action_ = 0;
    int sw2_gr_action_ = 0;
    int sw2_c_action_ = 0;
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    QTimer* sw2_status_timer_ = nullptr;
#endif

    Core::System& system;
};
