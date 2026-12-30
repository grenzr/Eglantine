// SPDX-FileCopyrightText: 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>

#include <QCoreApplication>
#include <QUrl>
#include <QVariantMap>

#include "common/settings.h"
#include "yuzu/configuration/configure_mouse_panning.h"
#include "yuzu/util/qml_message_box.h"

namespace {
struct PanningField {
    Settings::Setting<u8, true>* setting;
    const char* group;
    const char* group_tooltip;
    const char* label;
};

std::array<PanningField, 5> Fields() {
    return {{
        {&Settings::values.mouse_panning_x_sensitivity,
         QT_TRANSLATE_NOOP("ConfigureMousePanning", "Sensitivity"), "",
         QT_TRANSLATE_NOOP("ConfigureMousePanning", "Horizontal")},
        {&Settings::values.mouse_panning_y_sensitivity,
         QT_TRANSLATE_NOOP("ConfigureMousePanning", "Sensitivity"), "",
         QT_TRANSLATE_NOOP("ConfigureMousePanning", "Vertical")},
        {&Settings::values.mouse_panning_deadzone_counterweight,
         QT_TRANSLATE_NOOP("ConfigureMousePanning", "Deadzone counterweight"),
         QT_TRANSLATE_NOOP("ConfigureMousePanning", "Counteracts a game's built-in deadzone"),
         QT_TRANSLATE_NOOP("ConfigureMousePanning", "Deadzone")},
        {&Settings::values.mouse_panning_decay_strength,
         QT_TRANSLATE_NOOP("ConfigureMousePanning", "Stick decay"), "",
         QT_TRANSLATE_NOOP("ConfigureMousePanning", "Strength")},
        {&Settings::values.mouse_panning_min_decay,
         QT_TRANSLATE_NOOP("ConfigureMousePanning", "Stick decay"), "",
         QT_TRANSLATE_NOOP("ConfigureMousePanning", "Minimum")},
    }};
}

int Minimum(const PanningField& field) {
    return QString::fromStdString(field.setting->MinVal()).toInt();
}

int Maximum(const PanningField& field) {
    return QString::fromStdString(field.setting->MaxVal()).toInt();
}

QString Translate(const char* text) {
    return *text == '\0' ? QString{} : QCoreApplication::translate("ConfigureMousePanning", text);
}
}

ConfigureMousePanning::ConfigureMousePanning(QWidget* parent, InputCommon::InputSubsystem*,
                                             float right_stick_deadzone, float right_stick_range)
    : QmlDialog(parent) {
    setObjectName(QStringLiteral("configure_mouse_panning"));
    setWindowTitle(tr("Configure mouse panning"));
    SetConfiguration(right_stick_deadzone, right_stick_range);
    Expose(QStringLiteral("panning"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ConfigureMousePanning.qml")});
}

ConfigureMousePanning::~ConfigureMousePanning() = default;

void ConfigureMousePanning::SetConfiguration(float right_stick_deadzone, float right_stick_range) {
    enabled = Settings::values.mouse_panning.GetValue();
    const auto fields = Fields();
    for (std::size_t i = 0; i < fields.size(); ++i) {
        field_values[i] = fields[i].setting->GetValue();
    }

    if (right_stick_deadzone > 0.0f || right_stick_range != 1.0f) {
        warning_text =
            tr("Mouse panning works better with a deadzone of 0% and a range of 100%.\nCurrent "
               "values are %1% and %2% respectively.")
                .arg(QString::number(static_cast<int>(right_stick_deadzone * 100.0f)),
                     QString::number(static_cast<int>(right_stick_range * 100.0f)));
    }

    if (Settings::values.mouse_enabled) {
        warning_text = tr("Emulated mouse is enabled. This is incompatible with mouse panning.");
    }
}

void ConfigureMousePanning::setPanningEnabled(bool value) {
    if (enabled == value) {
        return;
    }
    enabled = value;
    emit valuesChanged();
}

QVariantList ConfigureMousePanning::values() const {
    QVariantList list;
    const auto fields = Fields();
    for (std::size_t i = 0; i < fields.size(); ++i) {
        list.append(QVariantMap{
            {QStringLiteral("group"), Translate(fields[i].group)},
            {QStringLiteral("groupToolTip"), Translate(fields[i].group_tooltip)},
            {QStringLiteral("label"), Translate(fields[i].label)},
            {QStringLiteral("minimum"), Minimum(fields[i])},
            {QStringLiteral("maximum"), Maximum(fields[i])},
            {QStringLiteral("value"), field_values[i]},
        });
    }
    return list;
}

void ConfigureMousePanning::setValue(int index, int value) {
    const auto fields = Fields();
    if (index < 0 || static_cast<std::size_t>(index) >= fields.size()) {
        return;
    }
    const auto& field = fields[static_cast<std::size_t>(index)];
    value = std::clamp(value, Minimum(field), Maximum(field));
    if (field_values[static_cast<std::size_t>(index)] == value) {
        return;
    }
    field_values[static_cast<std::size_t>(index)] = value;
    emit valuesChanged();
}

void ConfigureMousePanning::restoreDefaults() {
    const auto fields = Fields();
    for (std::size_t i = 0; i < fields.size(); ++i) {
        field_values[i] = fields[i].setting->GetDefault();
    }
    emit valuesChanged();
}

void ConfigureMousePanning::confirm() {
    ApplyConfiguration();

    if (Settings::values.mouse_enabled && enabled) {
        enabled = false;
        emit valuesChanged();
        QmlMessageBox::critical(
            this, tr("Emulated mouse is enabled"),
            tr("Real mouse input and mouse panning are incompatible. Please disable the "
               "emulated mouse in input advanced settings to allow mouse panning."));
        return;
    }

    accept();
}

void ConfigureMousePanning::ApplyConfiguration() {
    Settings::values.mouse_panning = enabled;
    const auto fields = Fields();
    for (std::size_t i = 0; i < fields.size(); ++i) {
        fields[i].setting->SetValue(static_cast<u8>(field_values[i]));
    }
    if (Settings::values.mouse_enabled && Settings::values.mouse_panning) {
        Settings::values.mouse_panning = false;
    }
}
