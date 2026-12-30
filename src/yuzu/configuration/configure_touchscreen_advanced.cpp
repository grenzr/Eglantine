// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>

#include <QEvent>
#include <QUrl>

#include "common/settings.h"
#include "yuzu/configuration/configure_touchscreen_advanced.h"

ConfigureTouchscreenAdvanced::ConfigureTouchscreenAdvanced(QWidget* parent) : QmlDialog(parent) {
    setObjectName(QStringLiteral("ConfigureTouchscreenAdvanced"));
    setWindowTitle(tr("Configure Touchscreen"));
    LoadConfiguration();
    Expose(QStringLiteral("touchscreen"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ConfigureTouchscreenAdvanced.qml")});
}

ConfigureTouchscreenAdvanced::~ConfigureTouchscreenAdvanced() = default;

void ConfigureTouchscreenAdvanced::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        setWindowTitle(tr("Configure Touchscreen"));
    }
    QmlDialog::changeEvent(event);
}

void ConfigureTouchscreenAdvanced::ApplyConfiguration() {
    Settings::values.touchscreen.diameter_x = diameter_x;
    Settings::values.touchscreen.diameter_y = diameter_y;
    Settings::values.touchscreen.rotation_angle = rotation_angle;
}

void ConfigureTouchscreenAdvanced::LoadConfiguration() {
    diameter_x = std::clamp(static_cast<int>(Settings::values.touchscreen.diameter_x), 0, MaxValue);
    diameter_y = std::clamp(static_cast<int>(Settings::values.touchscreen.diameter_y), 0, MaxValue);
    rotation_angle =
        std::clamp(static_cast<int>(Settings::values.touchscreen.rotation_angle), 0, MaxValue);
}

void ConfigureTouchscreenAdvanced::Set(int& field, int value) {
    value = std::clamp(value, 0, MaxValue);
    if (field == value) {
        return;
    }
    field = value;
    emit valuesChanged();
}

void ConfigureTouchscreenAdvanced::setDiameterX(int value) {
    Set(diameter_x, value);
}

void ConfigureTouchscreenAdvanced::setDiameterY(int value) {
    Set(diameter_y, value);
}

void ConfigureTouchscreenAdvanced::setRotationAngle(int value) {
    Set(rotation_angle, value);
}

void ConfigureTouchscreenAdvanced::restoreDefaults() {
    diameter_x = 15;
    diameter_y = 15;
    rotation_angle = 0;
    emit valuesChanged();
}
