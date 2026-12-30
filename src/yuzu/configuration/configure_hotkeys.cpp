// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_hotkeys.h"

#include <algorithm>
#include <utility>

#include <QAction>
#include <QCoreApplication>
#include <QEvent>
#include <QFont>
#include <QFontInfo>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QMenu>
#include <QPoint>
#include <QTimer>
#include <QUrl>
#include <QVariant>

#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/hotkeys.h"
#include "yuzu/util/qml_menu.h"
#include "yuzu/util/qml_message_box.h"
#include "yuzu/util/sequence_dialog/sequence_dialog.h"

namespace {

QString TranslateHotkeyKey(const QString& key) {
    const QByteArray utf8 = key.toUtf8();
    return QCoreApplication::translate("Hotkeys", utf8.constData());
}

const UISettings::Shortcut* FindDefaultHotkey(const HotkeyGroup* group, const HotkeyAction* action) {
    const std::string group_key = group->key().toStdString();
    const std::string action_key = action->key().toStdString();
    for (const auto& shortcut : UISettings::default_hotkeys) {
        if (shortcut.group == group_key && shortcut.name == action_key) {
            return &shortcut;
        }
    }
    return nullptr;
}

}

HotkeyAction::HotkeyAction(QString action_key, QString action_name, QString hotkey,
                           QString controller_hotkey, QObject* parent)
    : QObject(parent), key_{std::move(action_key)}, action_name_{std::move(action_name)},
      hotkey_{std::move(hotkey)}, controller_hotkey_{std::move(controller_hotkey)} {}

void HotkeyAction::setActionName(const QString& name) {
    if (action_name_ == name) {
        return;
    }
    action_name_ = name;
    emit actionNameChanged();
}

void HotkeyAction::setHotkey(const QString& hotkey) {
    if (hotkey_ == hotkey) {
        return;
    }
    hotkey_ = hotkey;
    emit hotkeyChanged();
}

void HotkeyAction::setControllerHotkey(const QString& hotkey) {
    if (controller_hotkey_ == hotkey) {
        return;
    }
    controller_hotkey_ = hotkey;
    emit controllerHotkeyChanged();
}

HotkeyGroup::HotkeyGroup(QString key, QString name, QObject* parent)
    : QObject(parent), key_{std::move(key)}, name_{std::move(name)} {}

void HotkeyGroup::setName(const QString& name) {
    if (name_ == name) {
        return;
    }
    name_ = name;
    emit nameChanged();
}

void HotkeyGroup::appendAction(HotkeyAction* action) {
    action_objects_.push_back(action);
}

QVariantList HotkeyGroup::actions() const {
    QVariantList list;
    list.reserve(action_objects_.size());
    for (auto* action : action_objects_) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(action)));
    }
    return list;
}

ConfigureHotkeys::ConfigureHotkeys(Core::HID::HIDCore& hid_core, QWidget* parent)
    : QmlTab(nullptr, parent), timeout_timer(std::make_unique<QTimer>()),
      poll_timer(std::make_unique<QTimer>()) {
    setAccessibleName(tr("Hotkeys"));
    setFocusPolicy(Qt::ClickFocus);

    controller = hid_core.GetEmulatedController(Core::HID::NpadIdType::Player1);

    connect(timeout_timer.get(), &QTimer::timeout, this, [this] {
        const bool is_button_pressed = pressed_buttons_ != Core::HID::NpadButton::None ||
                                       pressed_home_button_ || pressed_capture_button_;
        SetPollingResult(!is_button_pressed);
    });

    connect(poll_timer.get(), &QTimer::timeout, this, [this] {
        pressed_buttons_ |= controller->GetNpadButtons().raw;
        pressed_home_button_ |= controller->GetHomeButtons().home != 0;
        pressed_capture_button_ |= controller->GetCaptureButtons().capture != 0;
        if (pressed_buttons_ != Core::HID::NpadButton::None || pressed_home_button_ ||
            pressed_capture_button_) {
            if (polling_action_ != nullptr) {
                polling_action_->setControllerHotkey(
                    GetButtonCombinationName(pressed_buttons_, pressed_home_button_,
                                             pressed_capture_button_) +
                    QStringLiteral("..."));
            }
        }
    });

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureHotkeys.qml")));
}

ConfigureHotkeys::~ConfigureHotkeys() = default;

void ConfigureHotkeys::ApplyConfiguration() {}

void ConfigureHotkeys::SetConfiguration() {}

void ConfigureHotkeys::Populate(const HotkeyRegistry& registry) {
    for (auto* group : group_objects_) {
        delete group;
    }
    group_objects_.clear();
    hotkey_groups_.clear();
    ClearSearchItems();

    for (const auto& [group_key, group_actions] : registry.hotkey_groups) {
        const QString group_key_q = QString::fromStdString(group_key);
        auto* group = new HotkeyGroup(group_key_q, TranslateHotkeyKey(group_key_q), this);

        for (const auto& [action_key, hotkey] : group_actions) {
            const QString action_key_q = QString::fromStdString(action_key);
            const QString action_name = TranslateHotkeyKey(action_key_q);
            const QString seq = hotkey.keyseq.toString(QKeySequence::NativeText);
            const QString ctrl_seq = QString::fromStdString(hotkey.controller_keyseq);
            auto* action = new HotkeyAction(action_key_q, action_name, seq, ctrl_seq, group);
            connect(action, &HotkeyAction::hotkeyChanged, this,
                    &ConfigureHotkeys::UpdateColumnWidths);
            connect(action, &HotkeyAction::controllerHotkeyChanged, this,
                    &ConfigureHotkeys::UpdateColumnWidths);
            group->appendAction(action);
            AddSearchItem(action_name, tr("Hotkey Settings"),
                          group->name() + QLatin1Char(' ') + seq + QLatin1Char(' ') + ctrl_seq);
        }

        group_objects_.push_back(group);
        hotkey_groups_.push_back(QVariant::fromValue(static_cast<QObject*>(group)));
    }

    UpdateColumnWidths();
    emit hotkeyGroupsChanged();
}

void ConfigureHotkeys::UpdateColumnWidths() {
    QFont font = QGuiApplication::font();
    const QFontInfo info(font);
    if (info.pixelSize() > 0) {
        font.setPixelSize(info.pixelSize());
    }
    const QFontMetrics metrics(font);
    int hotkey_width = 0;
    int controller_width = 0;
    for (auto* group : group_objects_) {
        for (auto* action : group->actionObjects()) {
            hotkey_width = std::max(hotkey_width, metrics.horizontalAdvance(action->hotkey()));
            controller_width = std::max(
                controller_width, metrics.horizontalAdvance(action->controllerHotkey()));
        }
    }
    const int hotkey_hint = hotkey_width + 24;
    const int controller_hint = controller_width + 24;
    if (hotkey_hint == hotkey_width_hint_ && controller_hint == controller_width_hint_) {
        return;
    }
    hotkey_width_hint_ = hotkey_hint;
    controller_width_hint_ = controller_hint;
    emit columnWidthsChanged();
}

void ConfigureHotkeys::RetranslateUI() {
    for (auto* group : group_objects_) {
        group->setName(TranslateHotkeyKey(group->key()));
        for (auto* action : group->actionObjects()) {
            action->setActionName(TranslateHotkeyKey(action->key()));
        }
    }
}

void ConfigureHotkeys::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        RetranslateUI();
    }
    QmlTab::changeEvent(event);
}

HotkeyAction* ConfigureHotkeys::ActionAt(int group_index, int action_index) const {
    if (group_index < 0 || static_cast<size_t>(group_index) >= group_objects_.size()) {
        return nullptr;
    }
    auto* group = group_objects_[static_cast<size_t>(group_index)];
    const auto& actions = group->actionObjects();
    if (action_index < 0 || action_index >= actions.size()) {
        return nullptr;
    }
    return actions[action_index];
}

void ConfigureHotkeys::configureHotkey(int group_index, int action_index) {
    auto* target = ActionAt(group_index, action_index);
    if (target == nullptr) {
        return;
    }

    const QString previous_key = target->hotkey();
    SequenceDialog hotkey_dialog{this};
    const int return_code = hotkey_dialog.exec();
    const auto key_sequence = hotkey_dialog.GetSequence();
    if (return_code == QDialog::Rejected || key_sequence.isEmpty()) {
        return;
    }

    const auto [key_sequence_used, used_action] = IsUsedKey(key_sequence);
    if (key_sequence_used && key_sequence != QKeySequence(previous_key)) {
        QmlMessageBox::warning(
            this, tr("Conflicting Key Sequence"),
            tr("The entered key sequence is already assigned to: %1").arg(used_action));
    } else {
        target->setHotkey(key_sequence.toString(QKeySequence::NativeText));
    }
}

void ConfigureHotkeys::configureController(int group_index, int action_index) {
    if (timeout_timer->isActive()) {
        return;
    }
    auto* target = ActionAt(group_index, action_index);
    if (target == nullptr) {
        return;
    }

    const QString previous_key = target->controllerHotkey();
    input_setter = [this, target, previous_key](const bool cancel) {
        if (cancel) {
            target->setControllerHotkey(previous_key);
            return;
        }

        const QString button_string =
            GetButtonCombinationName(pressed_buttons_, pressed_home_button_, pressed_capture_button_);
        const auto [key_sequence_used, used_action] = IsUsedControllerKey(button_string);
        if (key_sequence_used) {
            QmlMessageBox::warning(
                this, tr("Conflicting Key Sequence"),
                tr("The entered key sequence is already assigned to: %1").arg(used_action));
            target->setControllerHotkey(previous_key);
        } else {
            target->setControllerHotkey(button_string);
        }
    };

    polling_action_ = target;
    pressed_buttons_ = Core::HID::NpadButton::None;
    pressed_home_button_ = false;
    pressed_capture_button_ = false;
    target->setControllerHotkey(tr("[waiting]"));
    timeout_timer->start(2500);
    poll_timer->start(100);
    controller->DisableConfiguration();
}

void ConfigureHotkeys::SetPollingResult(const bool cancel) {
    timeout_timer->stop();
    poll_timer->stop();
    if (input_setter) {
        (*input_setter)(cancel);
    }
    if (controller != nullptr) {
        controller->EnableConfiguration();
    }
    input_setter = std::nullopt;
    polling_action_ = nullptr;
}

QString ConfigureHotkeys::GetButtonCombinationName(Core::HID::NpadButton button, const bool home,
                                                   const bool capture) const {
    Core::HID::NpadButtonState state{button};
    QString button_combination;
    if (home) {
        button_combination.append(QStringLiteral("Home+"));
    }
    if (capture) {
        button_combination.append(QStringLiteral("Screenshot+"));
    }
    if (state.a) {
        button_combination.append(QStringLiteral("A+"));
    }
    if (state.b) {
        button_combination.append(QStringLiteral("B+"));
    }
    if (state.x) {
        button_combination.append(QStringLiteral("X+"));
    }
    if (state.y) {
        button_combination.append(QStringLiteral("Y+"));
    }
    if (state.l || state.right_sl || state.left_sl) {
        button_combination.append(QStringLiteral("L+"));
    }
    if (state.r || state.right_sr || state.left_sr) {
        button_combination.append(QStringLiteral("R+"));
    }
    if (state.zl) {
        button_combination.append(QStringLiteral("ZL+"));
    }
    if (state.zr) {
        button_combination.append(QStringLiteral("ZR+"));
    }
    if (state.left) {
        button_combination.append(QStringLiteral("Dpad_Left+"));
    }
    if (state.right) {
        button_combination.append(QStringLiteral("Dpad_Right+"));
    }
    if (state.up) {
        button_combination.append(QStringLiteral("Dpad_Up+"));
    }
    if (state.down) {
        button_combination.append(QStringLiteral("Dpad_Down+"));
    }
    if (state.stick_l) {
        button_combination.append(QStringLiteral("Left_Stick+"));
    }
    if (state.stick_r) {
        button_combination.append(QStringLiteral("Right_Stick+"));
    }
    if (state.minus) {
        button_combination.append(QStringLiteral("Minus+"));
    }
    if (state.plus) {
        button_combination.append(QStringLiteral("Plus+"));
    }
    if (button_combination.isEmpty()) {
        return tr("Invalid");
    }
    button_combination.chop(1);
    return button_combination;
}

std::pair<bool, QString> ConfigureHotkeys::IsUsedKey(const QKeySequence& key_sequence) const {
    for (auto* group : group_objects_) {
        for (auto* action : group->actionObjects()) {
            const auto key_seq = QKeySequence::fromString(action->hotkey(), QKeySequence::NativeText);
            if (key_sequence == key_seq) {
                return std::make_pair(true, action->actionName());
            }
        }
    }
    return std::make_pair(false, QString());
}

std::pair<bool, QString> ConfigureHotkeys::IsUsedControllerKey(const QString& key_sequence) const {
    for (auto* group : group_objects_) {
        for (auto* action : group->actionObjects()) {
            if (key_sequence == action->controllerHotkey()) {
                return std::make_pair(true, action->actionName());
            }
        }
    }
    return std::make_pair(false, QString());
}

void ConfigureHotkeys::ApplyConfiguration(HotkeyRegistry& registry) {
    for (auto* group : group_objects_) {
        const auto group_it = registry.hotkey_groups.find(group->key().toStdString());
        if (group_it == registry.hotkey_groups.end()) {
            continue;
        }
        for (auto* action : group->actionObjects()) {
            const auto action_it = group_it->second.find(action->key().toStdString());
            if (action_it == group_it->second.end()) {
                continue;
            }
            action_it->second.keyseq = QKeySequence(action->hotkey());
            action_it->second.controller_keyseq = action->controllerHotkey().toStdString();
        }
    }
    registry.SaveHotkeys();
}

void ConfigureHotkeys::restoreDefaults() {
    for (auto* group : group_objects_) {
        for (auto* action : group->actionObjects()) {
            if (FindDefaultHotkey(group, action) == nullptr) {
                QmlMessageBox::warning(
                    this, tr("Invalid hotkey settings"),
                    tr("An error occurred. Please report this issue on github."));
                return;
            }
        }
    }
    for (auto* group : group_objects_) {
        for (auto* action : group->actionObjects()) {
            const auto* default_hotkey = FindDefaultHotkey(group, action);
            action->setHotkey(QString::fromStdString(default_hotkey->shortcut.keyseq));
            action->setControllerHotkey(
                QString::fromStdString(default_hotkey->shortcut.controller_keyseq));
        }
    }
}

QString ConfigureHotkeys::assignHotkey(int group_index, int action_index,
                                       const QString& sequence) {
    auto* target = ActionAt(group_index, action_index);
    if (target == nullptr) {
        return QStringLiteral("Invalid action");
    }
    const QKeySequence key_sequence = QKeySequence::fromString(sequence, QKeySequence::NativeText);
    if (key_sequence.isEmpty()) {
        return QStringLiteral("Invalid key sequence");
    }
    target->setHotkey(key_sequence.toString(QKeySequence::NativeText));
    return {};
}

void ConfigureHotkeys::resetHotkey(int group_index, int action_index) {
    auto* target = ActionAt(group_index, action_index);
    if (target == nullptr) {
        return;
    }
    auto* group = group_objects_[static_cast<std::size_t>(group_index)];
    const auto* default_hotkey = FindDefaultHotkey(group, target);
    if (default_hotkey == nullptr) {
        return;
    }
    const auto default_sequence = QKeySequence::fromString(
        QString::fromStdString(default_hotkey->shortcut.keyseq), QKeySequence::NativeText);
    target->setHotkey(default_sequence.toString(QKeySequence::NativeText));
}

void ConfigureHotkeys::clearHotkey(int group_index, int action_index) {
    if (auto* target = ActionAt(group_index, action_index)) {
        target->setHotkey(QString{});
    }
}

void ConfigureHotkeys::clearAll() {
    for (auto* group : group_objects_) {
        for (auto* action : group->actionObjects()) {
            action->setHotkey(QString{});
            action->setControllerHotkey(QString{});
        }
    }
}

void ConfigureHotkeys::showContextMenu(int group_index, int action_index, int column,
                                       int global_x, int global_y) {
    if (ActionAt(group_index, action_index) == nullptr) {
        return;
    }

    QMenu context_menu(this);
    QAction* restore_default = context_menu.addAction(tr("Restore Default"));
    QAction* clear = context_menu.addAction(tr("Clear"));
    QAction* chosen = QmlMenu::Exec(&context_menu, QPoint(global_x, global_y), this);

    if (chosen == restore_default) {
        if (column == 2) {
            RestoreControllerHotkey(group_index, action_index);
        } else {
            RestoreHotkey(group_index, action_index);
        }
    } else if (chosen == clear) {
        if (auto* target = ActionAt(group_index, action_index)) {
            if (column == 2) {
                target->setControllerHotkey(QString{});
            } else {
                target->setHotkey(QString{});
            }
        }
    }
}

void ConfigureHotkeys::RestoreControllerHotkey(int group_index, int action_index) {
    auto* target = ActionAt(group_index, action_index);
    if (target == nullptr) {
        return;
    }
    auto* group = group_objects_[static_cast<size_t>(group_index)];
    const auto* default_hotkey = FindDefaultHotkey(group, target);
    if (default_hotkey == nullptr) {
        return;
    }

    const QString default_key_sequence =
        QString::fromStdString(default_hotkey->shortcut.controller_keyseq);
    const auto [key_sequence_used, used_action] = IsUsedControllerKey(default_key_sequence);
    if (key_sequence_used && default_key_sequence != target->controllerHotkey()) {
        QmlMessageBox::warning(
            this, tr("Conflicting Button Sequence"),
            tr("The default button sequence is already assigned to: %1").arg(used_action));
    } else {
        target->setControllerHotkey(default_key_sequence);
    }
}

void ConfigureHotkeys::RestoreHotkey(int group_index, int action_index) {
    auto* target = ActionAt(group_index, action_index);
    if (target == nullptr) {
        return;
    }
    auto* group = group_objects_[static_cast<size_t>(group_index)];
    const auto* default_hotkey = FindDefaultHotkey(group, target);
    if (default_hotkey == nullptr) {
        return;
    }

    const QKeySequence default_key_sequence = QKeySequence::fromString(
        QString::fromStdString(default_hotkey->shortcut.keyseq), QKeySequence::NativeText);
    const auto [key_sequence_used, used_action] = IsUsedKey(default_key_sequence);
    if (key_sequence_used && default_key_sequence != QKeySequence(target->hotkey())) {
        QmlMessageBox::warning(
            this, tr("Conflicting Key Sequence"),
            tr("The default key sequence is already assigned to: %1").arg(used_action));
    } else {
        target->setHotkey(default_key_sequence.toString(QKeySequence::NativeText));
    }
}
