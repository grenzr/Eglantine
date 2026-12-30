// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>

#include <QApplication>
#include <QCursor>
#include <QKeyEvent>
#include <QQuickWidget>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include "common/param_package.h"
#include "common/settings.h"
#include "core/frontend/framebuffer_layout.h"
#include "input_common/main.h"
#include "yuzu/configuration/configure_touch_from_button.h"
#include "yuzu/configuration/input_binding.h"
#include "yuzu/util/qml_message_box.h"

namespace {

QString ButtonToText(const Common::ParamPackage& param) {
    if (!param.Has("engine")) {
        return QObject::tr("[not set]");
    }

    if (param.Get("engine", "") == "keyboard") {
        return InputBinding::GetKeyName(param.Get("code", 0));
    }

    if (param.Get("engine", "") == "sdl") {
        if (param.Has("hat")) {
            const QString hat_str = QString::fromStdString(param.Get("hat", ""));
            const QString direction_str = QString::fromStdString(param.Get("direction", ""));

            return QObject::tr("Hat %1 %2").arg(hat_str, direction_str);
        }

        if (param.Has("axis")) {
            const QString axis_str = QString::fromStdString(param.Get("axis", ""));
            const QString direction_str = QString::fromStdString(param.Get("direction", ""));

            return QObject::tr("Axis %1%2").arg(axis_str, direction_str);
        }

        if (param.Has("button")) {
            const QString button_str = QString::fromStdString(param.Get("button", ""));

            return QObject::tr("Button %1").arg(button_str);
        }

        return {};
    }

    return QObject::tr("[unknown]");
}

}

ConfigureTouchFromButton::ConfigureTouchFromButton(
    QWidget* parent, const std::vector<Settings::TouchFromButtonMap>& touch_maps_,
    InputCommon::InputSubsystem* input_subsystem_, const int default_index)
    : QmlDialog(parent), touch_maps{touch_maps_}, input_subsystem{input_subsystem_},
      selected_index{default_index}, timeout_timer(std::make_unique<QTimer>()),
      poll_timer(std::make_unique<QTimer>()) {
    setObjectName(QStringLiteral("ConfigureTouchFromButton"));
    setWindowTitle(tr("Configure Touchscreen Mappings"));

    if (touch_maps.empty()) {
        touch_maps.emplace_back(Settings::TouchFromButtonMap{"default", {}});
    }
    selected_index = std::clamp(selected_index, 0, static_cast<int>(touch_maps.size()) - 1);
    LoadBindings();

    timeout_timer->setSingleShot(true);
    connect(timeout_timer.get(), &QTimer::timeout, this, [this] { SetPollingResult({}, true); });
    connect(poll_timer.get(), &QTimer::timeout, this, [this] {
        const auto& params = input_subsystem->GetNextInput();
        if (params.Has("engine")) {
            SetPollingResult(params, false);
        }
    });

    Expose(QStringLiteral("touchFromButton"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ConfigureTouchFromButton.qml")});
    View()->installEventFilter(this);
}

ConfigureTouchFromButton::~ConfigureTouchFromButton() = default;

int ConfigureTouchFromButton::screenWidth() const {
    return static_cast<int>(Layout::ScreenUndocked::Width);
}

int ConfigureTouchFromButton::screenHeight() const {
    return static_cast<int>(Layout::ScreenUndocked::Height);
}

QStringList ConfigureTouchFromButton::mappings() const {
    QStringList names;
    for (const auto& touch_map : touch_maps) {
        names.append(QString::fromStdString(touch_map.name));
    }
    return names;
}

void ConfigureTouchFromButton::LoadBindings() {
    binding_rows.clear();
    for (const auto& button_str : touch_maps[static_cast<std::size_t>(selected_index)].buttons) {
        const Common::ParamPackage package{button_str};
        binding_rows.push_back({button_str, package.Get("x", 0), package.Get("y", 0)});
    }
    current_binding = -1;
}

QVariantList ConfigureTouchFromButton::bindings() const {
    QVariantList list;
    for (std::size_t i = 0; i < binding_rows.size(); ++i) {
        const auto& row = binding_rows[i];
        const QString text = static_cast<int>(i) == polling_row
                                 ? tr("[press key]")
                                 : ButtonToText(Common::ParamPackage{row.param});
        list.append(QVariantMap{
            {QStringLiteral("button"), text},
            {QStringLiteral("x"), row.x},
            {QStringLiteral("y"), row.y},
        });
    }
    return list;
}

void ConfigureTouchFromButton::setMappingIndex(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= touch_maps.size() ||
        index == selected_index || polling()) {
        return;
    }
    SaveCurrentMapping();
    selected_index = index;
    LoadBindings();
    emit mappingsChanged();
    emit bindingsChanged();
}

void ConfigureTouchFromButton::setCurrentBinding(int row) {
    if (row < -1 || row >= static_cast<int>(binding_rows.size()) || row == current_binding) {
        return;
    }
    current_binding = row;
    emit bindingsChanged();
}

void ConfigureTouchFromButton::SaveCurrentMapping() {
    auto& map = touch_maps[static_cast<std::size_t>(selected_index)];
    map.buttons.clear();
    for (const auto& row : binding_rows) {
        if (row.param.empty()) {
            continue;
        }
        Common::ParamPackage params{row.param};
        if (!params.Has("engine")) {
            continue;
        }
        params.Set("x", row.x);
        params.Set("y", row.y);
        map.buttons.emplace_back(params.Serialize());
    }
}

void ConfigureTouchFromButton::newMapping() {
    const QString name =
        QmlMessageBox::GetText(this, tr("New Profile"), tr("Enter the name for the new profile."))
            .value_or(QString{});
    if (name.isEmpty()) {
        return;
    }
    SaveCurrentMapping();
    touch_maps.emplace_back(Settings::TouchFromButtonMap{name.toStdString(), {}});
    selected_index = static_cast<int>(touch_maps.size()) - 1;
    LoadBindings();
    emit mappingsChanged();
    emit bindingsChanged();
}

void ConfigureTouchFromButton::deleteMapping() {
    if (touch_maps.size() <= 1) {
        return;
    }
    const QString name =
        QString::fromStdString(touch_maps[static_cast<std::size_t>(selected_index)].name);
    const auto answer =
        QmlMessageBox::question(this, tr("Delete Profile"), tr("Delete profile %1?").arg(name));
    if (answer != QmlMessageBox::Yes) {
        return;
    }
    touch_maps.erase(touch_maps.begin() + selected_index);
    selected_index = std::min(selected_index, static_cast<int>(touch_maps.size()) - 1);
    LoadBindings();
    emit mappingsChanged();
    emit bindingsChanged();
}

void ConfigureTouchFromButton::renameMapping() {
    const QString new_name =
        QmlMessageBox::GetText(this, tr("Rename Profile"), tr("New name:")).value_or(QString{});
    if (new_name.isEmpty()) {
        return;
    }
    touch_maps[static_cast<std::size_t>(selected_index)].name = new_name.toStdString();
    emit mappingsChanged();
}

void ConfigureTouchFromButton::GetButtonInput(const int row_index, const bool is_new) {
    if (timeout_timer->isActive()) {
        return;
    }
    polling_row = row_index;

    input_setter = [this, row_index, is_new](const Common::ParamPackage& params,
                                             const bool cancel) {
        if (row_index < 0 || row_index >= static_cast<int>(binding_rows.size())) {
            return;
        }
        if (cancel) {
            if (is_new) {
                binding_rows.erase(binding_rows.begin() + row_index);
                current_binding = -1;
            }
        } else {
            binding_rows[static_cast<std::size_t>(row_index)].param = params.Serialize();
        }
    };
    emit bindingsChanged();

    input_subsystem->BeginMapping(InputCommon::Polling::InputType::Button);

    View()->grabKeyboard();
    View()->grabMouse();
    View()->setFocus();
    QApplication::setOverrideCursor(QCursor(Qt::CursorShape::ArrowCursor));
    timeout_timer->start(5000);
    poll_timer->start(200);
}

void ConfigureTouchFromButton::newBinding(int x, int y) {
    if (polling()) {
        return;
    }
    binding_rows.push_back({std::string{}, std::clamp(x, 0, screenWidth() - 1),
                            std::clamp(y, 0, screenHeight() - 1)});
    current_binding = static_cast<int>(binding_rows.size()) - 1;
    GetButtonInput(current_binding, true);
}

void ConfigureTouchFromButton::editBinding(int row) {
    if (row >= 0 && row < static_cast<int>(binding_rows.size())) {
        GetButtonInput(row, false);
    }
}

void ConfigureTouchFromButton::deleteBinding() {
    if (polling() || current_binding < 0 ||
        current_binding >= static_cast<int>(binding_rows.size())) {
        return;
    }
    binding_rows.erase(binding_rows.begin() + current_binding);
    current_binding = -1;
    emit bindingsChanged();
}

void ConfigureTouchFromButton::setCoordinates(int row, int x, int y) {
    if (row < 0 || row >= static_cast<int>(binding_rows.size())) {
        return;
    }
    auto& binding = binding_rows[static_cast<std::size_t>(row)];
    binding.x = std::clamp(x, 0, screenWidth() - 1);
    binding.y = std::clamp(y, 0, screenHeight() - 1);
    emit bindingsChanged();
}

void ConfigureTouchFromButton::SetPollingResult(const Common::ParamPackage& params,
                                                const bool cancel) {
    timeout_timer->stop();
    poll_timer->stop();
    input_subsystem->StopMapping();

    View()->releaseKeyboard();
    View()->releaseMouse();
    QApplication::restoreOverrideCursor();

    polling_row = -1;
    if (input_setter) {
        (*input_setter)(params, cancel);
        input_setter.reset();
    }
    emit bindingsChanged();
}

bool ConfigureTouchFromButton::eventFilter(QObject* object, QEvent* event) {
    if (object == View() && input_setter) {
        switch (event->type()) {
        case QEvent::KeyPress: {
            const int key = static_cast<QKeyEvent*>(event)->key();
            if (key != Qt::Key_Escape) {
                SetPollingResult(Common::ParamPackage{InputCommon::GenerateKeyboardParam(key)},
                                 false);
            } else {
                SetPollingResult({}, true);
            }
            return true;
        }
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
            return true;
        default:
            break;
        }
    }
    return QmlDialog::eventFilter(object, event);
}

void ConfigureTouchFromButton::ApplyConfiguration() {
    SaveCurrentMapping();
    accept();
}

int ConfigureTouchFromButton::GetSelectedIndex() const {
    return selected_index;
}

std::vector<Settings::TouchFromButtonMap> ConfigureTouchFromButton::GetMaps() const {
    return touch_maps;
}
