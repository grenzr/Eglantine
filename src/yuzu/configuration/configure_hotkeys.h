// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <QKeySequence>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>

#include "common/common_types.h"
#include "yuzu/configuration/qml_tab.h"

class QEvent;
class QTimer;
class HotkeyRegistry;

namespace Core::HID {
class EmulatedController;
class HIDCore;
enum class NpadButton : u64;
}

class HotkeyAction : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString key READ key CONSTANT)
    Q_PROPERTY(QString actionName READ actionName NOTIFY actionNameChanged)
    Q_PROPERTY(QString hotkey READ hotkey WRITE setHotkey NOTIFY hotkeyChanged)
    Q_PROPERTY(QString controllerHotkey READ controllerHotkey WRITE setControllerHotkey
                   NOTIFY controllerHotkeyChanged)

public:
    HotkeyAction(QString action_key, QString action_name, QString hotkey,
                 QString controller_hotkey, QObject* parent = nullptr);

    [[nodiscard]] QString key() const {
        return key_;
    }
    [[nodiscard]] QString actionName() const {
        return action_name_;
    }
    void setActionName(const QString& name);
    [[nodiscard]] QString hotkey() const {
        return hotkey_;
    }
    void setHotkey(const QString& hotkey);
    [[nodiscard]] QString controllerHotkey() const {
        return controller_hotkey_;
    }
    void setControllerHotkey(const QString& hotkey);

signals:
    void actionNameChanged();
    void hotkeyChanged();
    void controllerHotkeyChanged();

private:
    QString key_;
    QString action_name_;
    QString hotkey_;
    QString controller_hotkey_;
};

class HotkeyGroup : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString key READ key CONSTANT)
    Q_PROPERTY(QString name READ name NOTIFY nameChanged)
    Q_PROPERTY(QVariantList actions READ actions CONSTANT)

public:
    HotkeyGroup(QString key, QString name, QObject* parent = nullptr);

    [[nodiscard]] QString key() const {
        return key_;
    }
    [[nodiscard]] QString name() const {
        return name_;
    }
    void setName(const QString& name);
    [[nodiscard]] QVariantList actions() const;
    [[nodiscard]] const QList<HotkeyAction*>& actionObjects() const {
        return action_objects_;
    }
    void appendAction(HotkeyAction* action);

signals:
    void nameChanged();

private:
    QString key_;
    QString name_;
    QList<HotkeyAction*> action_objects_;
};

class ConfigureHotkeys : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList hotkeyGroups READ hotkeyGroups NOTIFY hotkeyGroupsChanged)
    Q_PROPERTY(int hotkeyWidthHint READ hotkeyWidthHint NOTIFY columnWidthsChanged)
    Q_PROPERTY(int controllerWidthHint READ controllerWidthHint NOTIFY columnWidthsChanged)

public:
    explicit ConfigureHotkeys(Core::HID::HIDCore& hid_core_, QWidget* parent = nullptr);
    ~ConfigureHotkeys() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;
    void ApplyConfiguration(HotkeyRegistry& registry);
    void Populate(const HotkeyRegistry& registry);

    [[nodiscard]] QVariantList hotkeyGroups() const {
        return hotkey_groups_;
    }
    [[nodiscard]] int hotkeyWidthHint() const {
        return hotkey_width_hint_;
    }
    [[nodiscard]] int controllerWidthHint() const {
        return controller_width_hint_;
    }

    Q_INVOKABLE void configureHotkey(int group_index, int action_index);
    Q_INVOKABLE void configureController(int group_index, int action_index);
    Q_INVOKABLE void showContextMenu(int group_index, int action_index, int column, int global_x,
                                     int global_y);
    Q_INVOKABLE void restoreDefaults();
    Q_INVOKABLE void clearAll();
    Q_INVOKABLE QString assignHotkey(int group_index, int action_index, const QString& sequence);
    Q_INVOKABLE void resetHotkey(int group_index, int action_index);
    Q_INVOKABLE void clearHotkey(int group_index, int action_index);

signals:
    void hotkeyGroupsChanged();
    void columnWidthsChanged();

private:
    void changeEvent(QEvent* event) override;
    void RetranslateUI();
    void UpdateColumnWidths();

    [[nodiscard]] HotkeyAction* ActionAt(int group_index, int action_index) const;
    [[nodiscard]] std::pair<bool, QString> IsUsedKey(const QKeySequence& key_sequence) const;
    [[nodiscard]] std::pair<bool, QString> IsUsedControllerKey(const QString& key_sequence) const;
    void SetPollingResult(bool cancel);
    void RestoreControllerHotkey(int group_index, int action_index);
    void RestoreHotkey(int group_index, int action_index);
    [[nodiscard]] QString GetButtonCombinationName(Core::HID::NpadButton button, bool home,
                                                   bool capture) const;

    std::vector<HotkeyGroup*> group_objects_;
    QVariantList hotkey_groups_;
    int hotkey_width_hint_{};
    int controller_width_hint_{};
    bool pressed_home_button_{};
    bool pressed_capture_button_{};
    Core::HID::NpadButton pressed_buttons_{};
    HotkeyAction* polling_action_{};
    Core::HID::EmulatedController* controller{};
    std::unique_ptr<QTimer> timeout_timer;
    std::unique_ptr<QTimer> poll_timer;
    std::optional<std::function<void(bool)>> input_setter;
};
