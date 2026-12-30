// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <atomic>

#include <QVariantList>

#include "yuzu/util/qml_dialog.h"

namespace Core::HID {
enum class ControllerTriggerType;
class HIDCore;
}

class ConfigureVibration : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QVariantList players READ players NOTIFY playersChanged)
    Q_PROPERTY(bool accurateVibration READ accurateVibration WRITE setAccurateVibration NOTIFY
                   settingsChanged)
    Q_PROPERTY(bool accurateVibrationEditable READ accurateVibrationEditable CONSTANT)
    Q_PROPERTY(bool hdRumbleBuilt READ hdRumbleBuilt CONSTANT)
    Q_PROPERTY(bool hdRumble READ hdRumble WRITE setHdRumble NOTIFY settingsChanged)

public:
    explicit ConfigureVibration(QWidget* parent, Core::HID::HIDCore& hid_core_);
    ~ConfigureVibration() override;

    void ApplyConfiguration();

    [[nodiscard]] QVariantList players() const;
    [[nodiscard]] bool accurateVibration() const {
        return accurate_vibration;
    }
    void setAccurateVibration(bool value);
    [[nodiscard]] bool accurateVibrationEditable() const;
    [[nodiscard]] bool hdRumbleBuilt() const;
    [[nodiscard]] bool hdRumble() const {
        return hd_rumble;
    }
    void setHdRumble(bool value);

    Q_INVOKABLE void setPlayerEnabled(int player_index, bool enabled);
    Q_INVOKABLE void setPlayerStrength(int player_index, int strength);
    Q_INVOKABLE void openHdRumbleSettings();

signals:
    void playersChanged();
    void settingsChanged();

private:
    void changeEvent(QEvent* event) override;
    void VibrateController(Core::HID::ControllerTriggerType type, std::size_t player_index);
    void StopVibrations();

    static constexpr std::size_t NUM_PLAYERS = 8;

    std::array<bool, NUM_PLAYERS> vibration_enabled{};
    std::array<std::atomic<int>, NUM_PLAYERS> vibration_strength{};
    std::array<int, NUM_PLAYERS> controller_callback_key{};
    bool accurate_vibration{};
    bool hd_rumble{};
    bool hd_rumble_from_config{};

    Core::HID::HIDCore& hid_core;
};
