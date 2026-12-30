// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "yuzu/util/qml_dialog.h"

class ConfigureTouchscreenAdvanced : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(int diameterX READ diameterX WRITE setDiameterX NOTIFY valuesChanged)
    Q_PROPERTY(int diameterY READ diameterY WRITE setDiameterY NOTIFY valuesChanged)
    Q_PROPERTY(int rotationAngle READ rotationAngle WRITE setRotationAngle NOTIFY valuesChanged)

public:
    static constexpr int MaxValue = 99;

    explicit ConfigureTouchscreenAdvanced(QWidget* parent);
    ~ConfigureTouchscreenAdvanced() override;

    void ApplyConfiguration();

    [[nodiscard]] int diameterX() const {
        return diameter_x;
    }
    [[nodiscard]] int diameterY() const {
        return diameter_y;
    }
    [[nodiscard]] int rotationAngle() const {
        return rotation_angle;
    }

    void setDiameterX(int value);
    void setDiameterY(int value);
    void setRotationAngle(int value);

    Q_INVOKABLE void restoreDefaults();

signals:
    void valuesChanged();

private:
    void changeEvent(QEvent* event) override;
    void LoadConfiguration();
    void Set(int& field, int value);

    int diameter_x{};
    int diameter_y{};
    int rotation_angle{};
};
