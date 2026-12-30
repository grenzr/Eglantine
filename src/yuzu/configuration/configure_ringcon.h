// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>

#include <QString>
#include <QStringList>

#include "common/param_package.h"
#include "input_common/main.h"
#include "yuzu/util/qml_dialog.h"

class QTimer;

namespace InputCommon {
class InputSubsystem;
}

namespace Core::HID {
class HIDCore;
class EmulatedController;
enum class ControllerTriggerType;
}

class ConfigureRingController : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QStringList analogTexts READ analogTexts NOTIFY mappingChanged)
    Q_PROPERTY(int deadzone READ deadzone WRITE setDeadzone NOTIFY mappingChanged)
    Q_PROPERTY(QString sensorText READ sensorText NOTIFY driverChanged)
    Q_PROPERTY(QString enableText READ enableText NOTIFY driverChanged)
    Q_PROPERTY(bool enableButtonEnabled READ enableButtonEnabled NOTIFY driverChanged)

public:
    explicit ConfigureRingController(QWidget* parent, InputCommon::InputSubsystem* input_subsystem_,
                                     Core::HID::HIDCore& hid_core_);
    ~ConfigureRingController() override;

    void ApplyConfiguration();

    [[nodiscard]] QStringList analogTexts() const;
    [[nodiscard]] int deadzone() const {
        return deadzone_value;
    }
    void setDeadzone(int value);
    [[nodiscard]] QString sensorText() const {
        return sensor_text;
    }
    [[nodiscard]] QString enableText() const {
        return enable_text;
    }
    [[nodiscard]] bool enableButtonEnabled() const {
        return enable_button_enabled;
    }

    Q_INVOKABLE void configureAnalog(int sub_button_id);
    Q_INVOKABLE void showAnalogMenu(int sub_button_id, int global_x, int global_y);
    Q_INVOKABLE void restoreDefaults();
    Q_INVOKABLE void enableRingController();

signals:
    void mappingChanged();
    void driverChanged();

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    void changeEvent(QEvent* event) override;
    void UpdateUI();
    void LoadConfiguration();
    void SetDriverState(const QString& sensor, const QString& button, bool button_enabled);
    void ControllerUpdate(Core::HID::ControllerTriggerType type);
    void HandleClick(std::function<void(const Common::ParamPackage&)> new_input_setter,
                     InputCommon::Polling::InputType type);
    void SetPollingResult(const Common::ParamPackage& params, bool abort);
    bool IsInputAcceptable(const Common::ParamPackage& params) const;

    static constexpr int ANALOG_SUB_BUTTONS_NUM = 2;

    static const std::array<std::string, ANALOG_SUB_BUTTONS_NUM> analog_sub_buttons;

    std::unique_ptr<QTimer> timeout_timer;
    std::unique_ptr<QTimer> poll_timer;

    std::optional<std::function<void(const Common::ParamPackage&)>> input_setter;

    InputCommon::InputSubsystem* input_subsystem;
    Core::HID::EmulatedController* emulated_controller;

    std::array<QString, ANALOG_SUB_BUTTONS_NUM> analog_texts;
    int deadzone_value{};
    QString sensor_text;
    QString enable_text;
    bool enable_button_enabled{true};

    bool is_ring_enabled{};
    bool is_controller_set{};
    int callback_key{};
};
