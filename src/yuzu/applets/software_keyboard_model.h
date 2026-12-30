// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <string>
#include <vector>

#include <QObject>
#include <QString>
#include <QVariantList>

#include "core/frontend/applets/software_keyboard.h"

namespace Core::HID {
enum class NpadButton : u64;
}

class SoftwareKeyboardModel final : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList layouts READ layouts CONSTANT)
    Q_PROPERTY(QVariantList keys READ keys NOTIFY keysChanged)
    Q_PROPERTY(QVariantList keyEnabled READ keyEnabled NOTIFY keysChanged)
    Q_PROPERTY(QVariantList keyVisible READ keyVisible NOTIFY keysChanged)
    Q_PROPERTY(int layoutIndex READ layoutIndex NOTIFY layoutChanged)
    Q_PROPERTY(bool capsLock READ capsLock NOTIFY layoutChanged)
    Q_PROPERTY(int focusedKey READ focusedKey NOTIFY focusedKeyChanged)
    Q_PROPERTY(QString text READ text NOTIFY textStateChanged)
    Q_PROPERTY(int cursorPosition READ cursorPosition NOTIFY textStateChanged)
    Q_PROPERTY(QString charactersText READ charactersText NOTIFY textStateChanged)
    Q_PROPERTY(bool isInline READ isInline CONSTANT)
    Q_PROPERTY(bool boxMode READ boxMode CONSTANT)
    Q_PROPERTY(bool passwordMode READ passwordMode NOTIFY appearanceChanged)
    Q_PROPERTY(bool wideLine READ wideLine CONSTANT)
    Q_PROPERTY(int maxLength READ maxLength NOTIFY appearanceChanged)
    Q_PROPERTY(QString headerText READ headerText CONSTANT)
    Q_PROPERTY(QString subText READ subText CONSTANT)
    Q_PROPERTY(QString guideText READ guideText CONSTANT)
    Q_PROPERTY(QString controllerImage READ controllerImage NOTIFY appearanceChanged)
    Q_PROPERTY(QString iconSuffix READ iconSuffix NOTIFY appearanceChanged)

public:
    enum class Direction {
        Left,
        Up,
        Right,
        Down,
    };

    enum class Layout {
        LowerCase,
        UpperCase,
        NumberPad,
    };

    SoftwareKeyboardModel(bool is_inline_,
                          Core::Frontend::KeyboardInitializeParameters initialize_parameters_,
                          QObject* parent = nullptr);
    ~SoftwareKeyboardModel() override;

    [[nodiscard]] QVariantList layouts() const;
    [[nodiscard]] QVariantList keys() const;
    [[nodiscard]] QVariantList keyEnabled() const;
    [[nodiscard]] QVariantList keyVisible() const;
    [[nodiscard]] int layoutIndex() const {
        return static_cast<int>(layout);
    }
    [[nodiscard]] bool capsLock() const {
        return caps_lock_enabled;
    }
    [[nodiscard]] int focusedKey() const;
    [[nodiscard]] QString text() const {
        return text_;
    }
    [[nodiscard]] int cursorPosition() const {
        return cursor_;
    }
    [[nodiscard]] QString charactersText() const;
    [[nodiscard]] bool isInline() const {
        return is_inline;
    }
    [[nodiscard]] bool boxMode() const;
    [[nodiscard]] bool passwordMode() const;
    [[nodiscard]] bool wideLine() const;
    [[nodiscard]] int maxLength() const;
    [[nodiscard]] QString headerText() const;
    [[nodiscard]] QString subText() const;
    [[nodiscard]] QString guideText() const;
    [[nodiscard]] QString controllerImage() const {
        return controller_image;
    }
    [[nodiscard]] QString iconSuffix() const {
        return icon_suffix;
    }

    Q_INVOKABLE void pressKey(int key);
    Q_INVOKABLE void hoverKey(int key);
    Q_INVOKABLE void editText(const QString& new_text, int new_cursor);
    Q_INVOKABLE void moveCursor(int new_cursor);
    Q_INVOKABLE bool inlineKeyPressed(int key, const QString& entered_text);
    Q_INVOKABLE void submitFromReturn();

    void Show();
    void ApplyAppearParameters(const Core::Frontend::InlineAppearParameters& appear_parameters);
    void SetInlineText(const std::u16string& new_text, s32 new_cursor);
    void ResetNavigation();
    void TranslateButtonPress(Core::HID::NpadButton button);
    void SetControllerImage(QString image, QString suffix);
    [[nodiscard]] std::u16string CurrentText() const;
    [[nodiscard]] int KeyIndex(Layout key_layout, const char* name) const;
    [[nodiscard]] bool IsKeyEnabled(int key) const;

signals:
    void keysChanged();
    void layoutChanged();
    void focusedKeyChanged();
    void textStateChanged();
    void appearanceChanged();

    void SubmitNormalText(Service::AM::Frontend::SwkbdResult result, std::u16string submitted_text,
                          bool confirmed) const;
    void SubmitInlineText(Service::AM::Frontend::SwkbdReplyType reply_type,
                          std::u16string submitted_text, s32 cursor_position) const;

private:
    struct NavigationGrid {
        int first_row{};
        int first_column{};
        int rows{};
        int columns{};
        std::vector<int> cells;
    };

    void BuildNavigationGrids();
    [[nodiscard]] int GridKey(std::size_t row, std::size_t column) const;
    [[nodiscard]] int LayoutKey(int role) const;
    void SetKeyboardType();
    void ChangeLayout();
    void UpdateBackspaceOkEnabled();
    void UpdateNormalState();
    bool ValidateInputText(const QString& input_text) const;
    void NormalKeyPressed(int key);
    void InlineKeyPressed(int key);
    void InlineTextInsertString(const QString& string);
    void NormalTextInsertString(const QString& string);
    void NormalBackspace();
    void SetText(QString new_text, int new_cursor);
    void MoveButtonDirection(Direction direction);
    void MoveTextCursorDirection(Direction direction);
    void ClickLayoutKey(int role);
    void EmitSubmitNormal(Service::AM::Frontend::SwkbdResult result, bool confirmed = false);

    bool is_inline;
    Core::Frontend::KeyboardInitializeParameters initialize_parameters;

    QString text_;
    int cursor_{};

    Layout layout{Layout::LowerCase};
    bool caps_lock_enabled{};
    bool ok_enabled{true};
    bool backspace_enabled{true};

    std::size_t row{};
    std::size_t column{};
    std::array<NavigationGrid, 3> grids;

    QString controller_image;
    QString icon_suffix;
};
