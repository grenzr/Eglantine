// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QPointer>
#include <QVariantList>
#include <QVariantMap>
#include <QWidget>

#include "common/param_package.h"
#include "common/settings.h"
#include "yuzu/configuration/qml_tab.h"

class QEvent;
class QKeyEvent;
class QMouseEvent;
class QTimer;
class QWheelEvent;

class ConfigureInput;
class InputProfiles;
class PlayerControlPreview;

namespace InputCommon {
class InputSubsystem;
}

namespace InputCommon::Polling {
enum class InputType;
}

namespace Core::HID {
class HIDCore;
class EmulatedController;
enum class NpadStyleIndex : u8;
}

class ConfigureInputPlayer : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QObject* consoleInput READ consoleInput CONSTANT)
    Q_PROPERTY(QString playerName READ playerName NOTIFY playerNameChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(bool connectedCheckable READ connectedCheckable CONSTANT)
    Q_PROPERTY(QVariantList controllerTypes READ controllerTypes NOTIFY selectionChanged)
    Q_PROPERTY(int controllerTypeIndex READ controllerTypeIndex NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY selectionChanged)
    Q_PROPERTY(int deviceIndex READ deviceIndex NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList profileOptions READ profileOptions NOTIFY selectionChanged)
    Q_PROPERTY(int profileIndex READ profileIndex NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList buttonTexts READ buttonTexts NOTIFY bindingsChanged)
    Q_PROPERTY(QVariantList buttonConflicts READ buttonConflicts NOTIFY bindingsChanged)
    Q_PROPERTY(QVariantList buttonEnabled READ buttonEnabled NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList buttonVisible READ buttonVisible NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList buttonLabels READ buttonLabels NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList analogData READ analogData NOTIFY bindingsChanged)
    Q_PROPERTY(QVariantList motionTexts READ motionTexts NOTIFY bindingsChanged)
    Q_PROPERTY(int zlThreshold READ zlThreshold NOTIFY bindingsChanged)
    Q_PROPERTY(int zrThreshold READ zrThreshold NOTIFY bindingsChanged)
    Q_PROPERTY(bool gameCubeLayout READ gameCubeLayout NOTIFY layoutChanged)
    Q_PROPERTY(bool showLeftStick READ showLeftStick NOTIFY layoutChanged)
    Q_PROPERTY(bool showRightStick READ showRightStick NOTIFY layoutChanged)
    Q_PROPERTY(bool showDpad READ showDpad NOTIFY layoutChanged)
    Q_PROPERTY(bool showFaceButtons READ showFaceButtons NOTIFY layoutChanged)
    Q_PROPERTY(bool showLeftShoulder READ showLeftShoulder NOTIFY layoutChanged)
    Q_PROPERTY(bool showRightShoulder READ showRightShoulder NOTIFY layoutChanged)
    Q_PROPERTY(bool showMotionLeft READ showMotionLeft NOTIFY layoutChanged)
    Q_PROPERTY(bool showMotionRight READ showMotionRight NOTIFY layoutChanged)
    Q_PROPERTY(bool showMousePanning READ showMousePanning NOTIFY layoutChanged)
    Q_PROPERTY(int dialogButtons READ dialogButtons NOTIFY dialogButtonsChanged)
    Q_PROPERTY(int previewRevision READ previewRevision NOTIFY previewChanged)
    Q_PROPERTY(QVariantList models READ models NOTIFY modelsChanged)
    Q_PROPERTY(QString modelId READ modelId NOTIFY selectionChanged)
    Q_PROPERTY(int modelIndex READ modelIndex NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap liveState READ liveState NOTIFY previewChanged)
    Q_PROPERTY(QString connectionMeta READ connectionMeta NOTIFY selectionChanged)
    Q_PROPERTY(bool vibrationEnabled READ vibrationEnabled WRITE setVibrationEnabled NOTIFY playerSettingsChanged)

public:
    enum class DialogButtons { None, Ok, OkCancel };

    explicit ConfigureInputPlayer(QWidget* parent, std::size_t player_index, QWidget* bottom_row,
                                  InputCommon::InputSubsystem* input_subsystem_,
                                  InputProfiles* profiles_, Core::HID::HIDCore& hid_core_,
                                  bool is_powered_on_, bool debug = false);
    ~ConfigureInputPlayer() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override {}

    Q_INVOKABLE void RestoreDefaults();
    Q_INVOKABLE void ClearAll();

    void SetDialogButtons(DialogButtons buttons);
    [[nodiscard]] int dialogButtons() const {
        return static_cast<int>(dialog_buttons_);
    }
    Q_INVOKABLE void acceptDialog();
    Q_INVOKABLE void rejectDialog();

    void UpdateInputDeviceCombobox();
    void UpdateInputProfiles();

    [[nodiscard]] QObject* consoleInput() const {
        return console_input_;
    }
    [[nodiscard]] QString playerName() const;
    [[nodiscard]] bool connected() const {
        return connected_;
    }
    [[nodiscard]] bool connectedCheckable() const {
        return !debug && player_index != 9;
    }
    [[nodiscard]] QVariantList controllerTypes() const;
    [[nodiscard]] int controllerTypeIndex() const {
        return controller_type_index_;
    }
    [[nodiscard]] QVariantList devices() const;
    [[nodiscard]] int deviceIndex() const {
        return device_index_;
    }
    [[nodiscard]] QVariantList profileOptions() const;
    [[nodiscard]] int profileIndex() const {
        return profile_index_;
    }
    [[nodiscard]] QVariantList buttonTexts() const {
        return button_texts_;
    }
    [[nodiscard]] QVariantList buttonConflicts() const {
        return button_conflicts_;
    }
    [[nodiscard]] QVariantList buttonEnabled() const {
        return button_enabled_;
    }
    [[nodiscard]] QVariantList buttonVisible() const {
        return button_visible_;
    }
    [[nodiscard]] QVariantList buttonLabels() const {
        return button_labels_;
    }
    Q_INVOKABLE QVariantList buttonGroup(const QString& group) const;
    [[nodiscard]] QVariantList analogData() const {
        return analog_data_;
    }
    [[nodiscard]] QVariantList motionTexts() const {
        return motion_texts_;
    }
    [[nodiscard]] int zlThreshold() const {
        return zl_threshold_;
    }
    [[nodiscard]] int zrThreshold() const {
        return zr_threshold_;
    }
    [[nodiscard]] bool gameCubeLayout() const {
        return game_cube_layout_;
    }
    [[nodiscard]] bool showLeftStick() const {
        return show_left_stick_;
    }
    [[nodiscard]] bool showRightStick() const {
        return show_right_stick_;
    }
    [[nodiscard]] bool showDpad() const {
        return show_dpad_;
    }
    [[nodiscard]] bool showFaceButtons() const {
        return show_face_buttons_;
    }
    [[nodiscard]] bool showLeftShoulder() const {
        return show_left_shoulder_;
    }
    [[nodiscard]] bool showRightShoulder() const {
        return show_right_shoulder_;
    }
    [[nodiscard]] bool showMotionLeft() const {
        return show_motion_left_;
    }
    [[nodiscard]] bool showMotionRight() const {
        return show_motion_right_;
    }
    [[nodiscard]] bool showMousePanning() const {
        return show_mouse_panning_;
    }
    [[nodiscard]] int previewRevision() const {
        return preview_revision_;
    }
    [[nodiscard]] QVariantList models() const;
    [[nodiscard]] QString modelId() const {
        return model_id_;
    }
    [[nodiscard]] int modelIndex() const;
    [[nodiscard]] QVariantMap liveState() const;
    Q_INVOKABLE bool cButtonPressed() const;
    [[nodiscard]] QString connectionMeta() const;
    [[nodiscard]] bool vibrationEnabled() const {
        return vibration_enabled_;
    }
    void setVibrationEnabled(bool enabled);

    Q_INVOKABLE void setConnected(bool connected);
    Q_INVOKABLE void setModel(int index);
    Q_INVOKABLE void CancelPolling();
    Q_INVOKABLE void resetButtonDefault(int button_id);
    Q_INVOKABLE void resetAnalogDefault(int analog_id);
    Q_INVOKABLE void resetAnalogModifierDefault(int analog_id);
    Q_INVOKABLE void resetMotionDefault(int motion_id);
    Q_INVOKABLE bool isDefaultButton(int button_id) const;
    Q_INVOKABLE bool isDefaultAnalogDirection(int analog_id, int direction) const;
    Q_INVOKABLE bool isDefaultAnalogModifier(int analog_id) const;
    Q_INVOKABLE bool isDefaultMotion(int motion_id) const;
    Q_INVOKABLE bool beginSetupPreview(int model_index, int device_index);
    Q_INVOKABLE void finishSetupPreview(bool accept);
    Q_INVOKABLE void ReloadPlayerSettings();
    void SetEnableAllControllers(bool enabled);
    void SetInputHost(QWidget* host);
    [[nodiscard]] bool IsPollingInput() const;
    bool HandleHostEvent(QEvent* event);
    Q_INVOKABLE void ConnectPlayer(bool connected);
    Q_INVOKABLE void setControllerType(int index);
    Q_INVOKABLE void activateDevice(int index);
    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void loadProfile(int index);
    Q_INVOKABLE void newProfile();
    Q_INVOKABLE void deleteProfile();
    Q_INVOKABLE void saveProfile();

    Q_INVOKABLE void configureButton(int button_id);
    Q_INVOKABLE void configureAnalogButton(int analog_id, int sub_button_id);
    Q_INVOKABLE void configureModifier(int analog_id);
    Q_INVOKABLE void configureMotion(int motion_id);
    Q_INVOKABLE void openMousePanningDialog();
    Q_INVOKABLE void showButtonMenu(int button_id, int global_x, int global_y);
    Q_INVOKABLE void showAnalogMenu(int analog_id, int sub_button_id, int global_x, int global_y);
    Q_INVOKABLE void showModifierMenu(int analog_id, int global_x, int global_y);
    Q_INVOKABLE void showMotionMenu(int motion_id, int global_x, int global_y);
    Q_INVOKABLE void setTriggerThreshold(int button_id, int value);
    Q_INVOKABLE void setAnalogDeadzone(int analog_id, int value);
    Q_INVOKABLE void setAnalogModifierRange(int analog_id, int value);
    Q_INVOKABLE void setAnalogRange(int analog_id, int value);
    Q_INVOKABLE void attachPreview(QObject* item);

signals:
    void Connected(bool connected);
    void HandheldStateChanged(bool is_handheld);
    void RefreshInputDevices();
    void RefreshInputProfiles(std::size_t player_index);

    void playerNameChanged();
    void connectedChanged();
    void selectionChanged();
    void bindingsChanged();
    void layoutChanged();
    void dialogButtonsChanged();
    void dialogAccepted();
    void dialogRejected();
    void previewChanged();
    void modelsChanged();
    void playerSettingsChanged();
    void toast(const QString& message, bool error);

protected:
    void changeEvent(QEvent* event) override;

private:
    void RetranslateUI();


    void LoadConfiguration();
    void StartPolling(int button_id, std::function<void(const Common::ParamPackage&)> new_input_setter,
                      InputCommon::Polling::InputType type);
    void SetPollingResult(const Common::ParamPackage& params, bool abort);
    bool IsInputAcceptable(const Common::ParamPackage& params) const;

    void UpdateUI();
    void UpdateBindingTexts();
    void UpdateBindingConflicts();
    void UpdateAnalogData();
    void UpdateLayoutFlags();
    void SetConnectableControllers();
    [[nodiscard]] Core::HID::NpadStyleIndex GetControllerTypeFromIndex(int index) const;
    [[nodiscard]] int GetIndexFromControllerType(Core::HID::NpadStyleIndex type) const;
    [[nodiscard]] Core::HID::NpadStyleIndex CurrentControllerType() const;

    void UpdateInputDevices();
    void UpdateMappingWithDefaults();

    void CreateProfile();
    void DeleteProfile();
    void LoadProfile();
    void SaveProfile();
    [[nodiscard]] QString CurrentProfileName() const;
    [[nodiscard]] QString ResolveProfileName(int index) const;
    [[nodiscard]] bool Sw2Available() const;
    [[nodiscard]] Core::HID::NpadStyleIndex ModelTypeForId(const QString& id) const;
    [[nodiscard]] QString ModelIdForType(Core::HID::NpadStyleIndex type) const;
    [[nodiscard]] QString InferModelId() const;
    void SyncModelFromType();
    [[nodiscard]] Core::HID::NpadStyleIndex DefaultControllerType() const;
    [[nodiscard]] Common::ParamPackage DefaultButtonParam(int button_id) const;
    [[nodiscard]] Common::ParamPackage DefaultAnalogParam(int analog_id) const;
    [[nodiscard]] Common::ParamPackage DefaultMotionParam(int motion_id) const;

    struct SetupControllerSnapshot {
        Core::HID::EmulatedController* controller{};
        Core::HID::NpadStyleIndex type{};
        bool connected{};
        std::array<Common::ParamPackage, Settings::NativeButton::NumButtons> buttons;
        std::array<Common::ParamPackage, Settings::NativeAnalog::NumAnalogs> sticks;
        std::array<Common::ParamPackage, Settings::NativeMotion::NumMotions> motions;
    };

    struct SetupSnapshot {
        std::vector<SetupControllerSnapshot> controllers;
        Core::HID::EmulatedController* active_controller{};
        int type_index{};
        int device_index{};
        QString model_id;
        bool console_docked{};
    };

    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* object, QEvent* event) override;

    QObject* console_input_{};
    QWidget* host_widget_{};
    std::size_t player_index;
    bool debug;
    bool is_powered_on;

    InputCommon::InputSubsystem* input_subsystem;
    InputProfiles* profiles;
    QPointer<PlayerControlPreview> preview_;
    bool preview_owned_{};
    DialogButtons dialog_buttons_{DialogButtons::None};

    std::unique_ptr<QTimer> timeout_timer;
    std::unique_ptr<QTimer> poll_timer;

    std::vector<std::pair<int, Core::HID::NpadStyleIndex>> index_controller_type_pairs;

    std::optional<std::function<void(const Common::ParamPackage&)>> input_setter;

    Core::HID::EmulatedController* emulated_controller;

    static constexpr int ANALOG_SUB_BUTTONS_NUM = 4;

    static const std::array<std::string, ANALOG_SUB_BUTTONS_NUM> analog_sub_buttons;

    bool map_analog_stick_accepted{};

    std::vector<Common::ParamPackage> input_devices;

    Core::HID::HIDCore& hid_core;

    int controller_type_index_{-1};
    int device_index_{-1};
    int profile_index_{-1};
    bool connected_{};

    QVariantList button_texts_;
    QVariantList button_conflicts_;
    QVariantList button_enabled_;
    QVariantList button_visible_;
    QVariantList button_labels_;
    QVariantList analog_data_;
    QVariantList motion_texts_;

    int zl_threshold_{};
    int zr_threshold_{};
    int preview_revision_{};
    QString model_id_;
    bool vibration_enabled_{true};
    bool enable_all_controllers_{false};
    std::optional<SetupSnapshot> setup_snapshot_;

    bool game_cube_layout_{};
    bool show_left_stick_{true};
    bool show_right_stick_{true};
    bool show_dpad_{true};
    bool show_face_buttons_{true};
    bool show_left_shoulder_{true};
    bool show_right_shoulder_{true};
    bool show_motion_left_{true};
    bool show_motion_right_{true};
    bool show_mouse_panning_{};
};
