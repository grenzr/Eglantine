// SPDX-FileCopyrightText: 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>

#include <QString>
#include <QVariantList>

#include "yuzu/util/qml_dialog.h"

namespace InputCommon {
class InputSubsystem;
}

class ConfigureMousePanning : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(bool panningEnabled READ panningEnabled WRITE setPanningEnabled NOTIFY valuesChanged)
    Q_PROPERTY(QVariantList values READ values NOTIFY valuesChanged)
    Q_PROPERTY(QString warning READ warning CONSTANT)

public:
    explicit ConfigureMousePanning(QWidget* parent, InputCommon::InputSubsystem* input_subsystem_,
                                   float right_stick_deadzone, float right_stick_range);
    ~ConfigureMousePanning() override;

    [[nodiscard]] bool panningEnabled() const {
        return enabled;
    }
    void setPanningEnabled(bool value);
    [[nodiscard]] QVariantList values() const;
    [[nodiscard]] QString warning() const {
        return warning_text;
    }

    Q_INVOKABLE void setValue(int index, int value);
    Q_INVOKABLE void restoreDefaults();
    Q_INVOKABLE void confirm();

public slots:
    void ApplyConfiguration();

signals:
    void valuesChanged();

private:
    static constexpr std::size_t FieldCount = 5;

    void SetConfiguration(float right_stick_deadzone, float right_stick_range);

    bool enabled{};
    std::array<int, FieldCount> field_values{};
    QString warning_text;
};
