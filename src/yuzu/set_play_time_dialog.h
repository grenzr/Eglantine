// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include "common/common_types.h"
#include "yuzu/util/qml_dialog.h"

class SetPlayTimeDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(int hours READ hours WRITE setHours NOTIFY timeChanged)
    Q_PROPERTY(int minutes READ minutes WRITE setMinutes NOTIFY timeChanged)
    Q_PROPERTY(int seconds READ seconds WRITE setSeconds NOTIFY timeChanged)
    Q_PROPERTY(QString error READ error NOTIFY timeChanged)

public:
    static constexpr int MaxHours = 9999;

    explicit SetPlayTimeDialog(QWidget* parent, u64 current_play_time);
    ~SetPlayTimeDialog() override;

    [[nodiscard]] u64 GetTotalSeconds() const;

    [[nodiscard]] int hours() const {
        return hours_;
    }
    [[nodiscard]] int minutes() const {
        return minutes_;
    }
    [[nodiscard]] int seconds() const {
        return seconds_;
    }
    [[nodiscard]] QString error() const;

    void setHours(int value);
    void setMinutes(int value);
    void setSeconds(int value);

signals:
    void timeChanged();

private:
    void Set(int& field, int value, int maximum);

    int hours_{};
    int minutes_{};
    int seconds_{};
};
