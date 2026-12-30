// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>

#include <QUrl>

#include "frontend_common/play_time_manager.h"
#include "yuzu/set_play_time_dialog.h"

SetPlayTimeDialog::SetPlayTimeDialog(QWidget* parent, u64 current_play_time) : QmlDialog(parent) {
    setObjectName(QStringLiteral("setPlayTimeDialog"));
    setWindowTitle(tr("Set Play Time Data"));
    setModal(true);

    hours_ = std::clamp(
        QString::fromStdString(PlayTime::PlayTimeManager::GetPlayTimeHours(current_play_time))
            .toInt(),
        0, MaxHours);
    minutes_ = std::clamp(
        QString::fromStdString(PlayTime::PlayTimeManager::GetPlayTimeMinutes(current_play_time))
            .toInt(),
        0, 59);
    seconds_ = std::clamp(
        QString::fromStdString(PlayTime::PlayTimeManager::GetPlayTimeSeconds(current_play_time))
            .toInt(),
        0, 59);

    LoadQml(QUrl{QStringLiteral("qrc:/qml/SetPlayTime.qml")});
}

SetPlayTimeDialog::~SetPlayTimeDialog() = default;

u64 SetPlayTimeDialog::GetTotalSeconds() const {
    return static_cast<u64>(hours_) * 3600 + static_cast<u64>(minutes_) * 60 +
           static_cast<u64>(seconds_);
}

QString SetPlayTimeDialog::error() const {
    constexpr u64 max_reasonable_time = 9999ULL * 3600;
    if (GetTotalSeconds() > max_reasonable_time) {
        return tr("Total play time reached maximum.");
    }
    return {};
}

void SetPlayTimeDialog::Set(int& field, int value, int maximum) {
    value = std::clamp(value, 0, maximum);
    if (field == value) {
        return;
    }
    field = value;
    emit timeChanged();
}

void SetPlayTimeDialog::setHours(int value) {
    Set(hours_, value, MaxHours);
}

void SetPlayTimeDialog::setMinutes(int value) {
    Set(minutes_, value, 59);
}

void SetPlayTimeDialog::setSeconds(int value) {
    Set(seconds_, value, 59);
}
