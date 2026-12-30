// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <limits>
#include <optional>
#include <vector>

#include <QFlags>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include "yuzu/util/qml_dialog.h"

class QShowEvent;

class QmlMessageBox : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString text READ text NOTIFY contentChanged)
    Q_PROPERTY(QString informativeText READ informativeText NOTIFY contentChanged)
    Q_PROPERTY(QString detailedText READ detailedText NOTIFY contentChanged)
    Q_PROPERTY(QString iconName READ iconName NOTIFY contentChanged)
    Q_PROPERTY(QString iconColor READ iconColor NOTIFY contentChanged)
    Q_PROPERTY(int textFormat READ textFormat NOTIFY contentChanged)
    Q_PROPERTY(bool richText READ richText NOTIFY contentChanged)
    Q_PROPERTY(QVariantList buttons READ buttons NOTIFY contentChanged)
    Q_PROPERTY(int defaultButton READ defaultButton NOTIFY contentChanged)
    Q_PROPERTY(QString checkBoxText READ checkBoxText NOTIFY contentChanged)
    Q_PROPERTY(bool checked READ checked WRITE setChecked NOTIFY checkedChanged)
    Q_PROPERTY(QString inputKind READ inputKind NOTIFY contentChanged)
    Q_PROPERTY(QString inputLabel READ inputLabel NOTIFY contentChanged)
    Q_PROPERTY(QString inputPlaceholder READ inputPlaceholder NOTIFY contentChanged)
    Q_PROPERTY(QStringList inputItems READ inputItems NOTIFY contentChanged)
    Q_PROPERTY(int inputMinimum READ inputMinimum NOTIFY contentChanged)
    Q_PROPERTY(int inputMaximum READ inputMaximum NOTIFY contentChanged)
    Q_PROPERTY(QString inputText READ inputText WRITE setInputText NOTIFY inputChanged)
    Q_PROPERTY(int inputIndex READ inputIndex WRITE setInputIndex NOTIFY inputChanged)
    Q_PROPERTY(int inputValue READ inputValue WRITE setInputValue NOTIFY inputChanged)

public:
    enum StandardButton : int {
        NoButton = 0x00000000,
        Ok = 0x00000400,
        Save = 0x00000800,
        SaveAll = 0x00001000,
        Open = 0x00002000,
        Yes = 0x00004000,
        YesToAll = 0x00008000,
        No = 0x00010000,
        NoToAll = 0x00020000,
        Abort = 0x00040000,
        Retry = 0x00080000,
        Ignore = 0x00100000,
        Close = 0x00200000,
        Cancel = 0x00400000,
        Discard = 0x00800000,
        Help = 0x01000000,
        Apply = 0x02000000,
        Reset = 0x04000000,
        RestoreDefaults = 0x08000000,
    };
    Q_DECLARE_FLAGS(StandardButtons, StandardButton)

    enum class Icon { None, Information, Warning, Critical, Question };
    enum class Role { Accept, Reject, Destructive, Action, Help, Yes, No, Apply, Reset };
    enum class Input { None, Text, Password, Item, Integer };

    explicit QmlMessageBox(QWidget* parent, Icon icon, const QString& title, const QString& text,
                           StandardButtons buttons = NoButton);
    ~QmlMessageBox() override;

    int AddButton(const QString& label, Role role, const QString& object_name = {});
    int AddButton(StandardButton button);
    void SetStandardButtons(StandardButtons buttons);
    void SetButtonVisible(int id, bool visible);
    void SetDefaultButton(int id);
    void SetDefaultButton(StandardButton button);
    void SetEscapeButton(int id);
    void SetEscapeButton(StandardButton button);
    void SetText(const QString& text);
    void SetInformativeText(const QString& informative);
    void SetDetailedText(const QString& detailed);
    void SetTextFormat(Qt::TextFormat format);
    void SetRichText(bool rich);
    void SetIconColor(const QString& color);
    void SetCheckBox(const QString& label, bool checked = false);
    void SetTextInput(const QString& label, const QString& text = {}, bool password = false);
    void SetInputPlaceholder(const QString& placeholder);
    void SetItemInput(const QString& label, const QStringList& items, int current = 0);
    void SetIntInput(const QString& label, int value, int minimum, int maximum);

    int Exec();
    [[nodiscard]] int ClickedButton() const {
        return clicked_;
    }
    [[nodiscard]] StandardButton ClickedStandardButton() const {
        return StandardButtonOf(clicked_);
    }
    [[nodiscard]] int Button(StandardButton button) const;
    [[nodiscard]] StandardButton StandardButtonOf(int id) const;
    [[nodiscard]] QStringList ButtonTexts() const;
    [[nodiscard]] QString DefaultButtonObjectName() const;
    [[nodiscard]] int EscapeButton() const;
    [[nodiscard]] bool IsChecked() const {
        return checked_;
    }

    [[nodiscard]] QString text() const {
        return text_;
    }
    [[nodiscard]] QString informativeText() const {
        return informative_;
    }
    [[nodiscard]] QString detailedText() const {
        return detailed_;
    }
    [[nodiscard]] QString iconName() const;
    [[nodiscard]] QString iconColor() const;
    [[nodiscard]] int textFormat() const {
        return static_cast<int>(text_format_);
    }
    [[nodiscard]] bool richText() const {
        return text_format_ == Qt::RichText;
    }
    [[nodiscard]] QVariantList buttons() const;
    [[nodiscard]] int defaultButton() const;
    [[nodiscard]] QString checkBoxText() const {
        return check_box_text_;
    }
    [[nodiscard]] bool checked() const {
        return checked_;
    }
    void setChecked(bool checked);
    [[nodiscard]] QString inputKind() const;
    [[nodiscard]] QString inputLabel() const {
        return input_label_;
    }
    [[nodiscard]] QString inputPlaceholder() const {
        return input_placeholder_;
    }
    [[nodiscard]] QStringList inputItems() const {
        return input_items_;
    }
    [[nodiscard]] int inputMinimum() const {
        return input_minimum_;
    }
    [[nodiscard]] int inputMaximum() const {
        return input_maximum_;
    }
    [[nodiscard]] QString inputText() const {
        return input_text_;
    }
    void setInputText(const QString& text);
    [[nodiscard]] int inputIndex() const {
        return input_index_;
    }
    void setInputIndex(int index);
    [[nodiscard]] int inputValue() const {
        return input_value_;
    }
    void setInputValue(int value);

    Q_INVOKABLE void click(int id);
    Q_INVOKABLE void escape();

    static StandardButton information(QWidget* parent, const QString& title, const QString& text,
                                      StandardButtons buttons = Ok,
                                      StandardButton default_button = NoButton);
    static StandardButton warning(QWidget* parent, const QString& title, const QString& text,
                                  StandardButtons buttons = Ok,
                                  StandardButton default_button = NoButton);
    static StandardButton critical(QWidget* parent, const QString& title, const QString& text,
                                   StandardButtons buttons = Ok,
                                   StandardButton default_button = NoButton);
    static StandardButton question(QWidget* parent, const QString& title, const QString& text,
                                   StandardButtons buttons = StandardButtons{Yes, No},
                                   StandardButton default_button = NoButton);

    static void Information(QWidget* parent, const QString& title, const QString& text);
    static void Warning(QWidget* parent, const QString& title, const QString& text);
    static void Critical(QWidget* parent, const QString& title, const QString& text);
    static bool Question(QWidget* parent, const QString& title, const QString& text,
                         bool default_yes = false);
    static bool Question(QWidget* parent, const QString& title, const QString& text,
                         StandardButton) = delete;
    static bool Confirm(QWidget* parent, const QString& title, const QString& text);
    static bool WarningOkCancel(QWidget* parent, const QString& title, const QString& text);

    static std::optional<QString> GetText(QWidget* parent, const QString& title,
                                          const QString& label, const QString& text = {});
    static std::optional<QString> GetPassword(QWidget* parent, const QString& title,
                                              const QString& label);
    static std::optional<int> GetItem(QWidget* parent, const QString& title, const QString& label,
                                      const QStringList& items, int current = 0);
    static std::optional<int> GetInt(QWidget* parent, const QString& title, const QString& label,
                                     int value = 0,
                                     int minimum = std::numeric_limits<int>::min() + 1,
                                     int maximum = std::numeric_limits<int>::max());

signals:
    void contentChanged();
    void checkedChanged();
    void inputChanged();
    void buttonClicked(int id);

protected:
    void showEvent(QShowEvent* event) override;

private:
    struct ButtonEntry {
        QString label;
        Role role;
        QString object_name;
        StandardButton standard;
        bool visible;
    };

    static StandardButton Show(QWidget* parent, Icon icon, const QString& title,
                               const QString& text, StandardButtons buttons,
                               StandardButton default_button);
    void Load();
    [[nodiscard]] int DetectedEscapeButton() const;
    [[nodiscard]] int DetectedDefaultButton() const;
    [[nodiscard]] bool ValidId(int id) const;

    Icon icon_;
    QString text_;
    QString informative_;
    QString detailed_;
    QString icon_color_;
    Qt::TextFormat text_format_{Qt::AutoText};
    std::vector<ButtonEntry> buttons_;
    int default_{-1};
    int escape_{-1};
    int clicked_{-1};
    QString check_box_text_;
    bool checked_{};
    Input input_{Input::None};
    QString input_label_;
    QString input_placeholder_;
    QStringList input_items_;
    QString input_text_;
    int input_index_{};
    int input_value_{};
    int input_minimum_{};
    int input_maximum_{};
    bool loaded_{};
};

Q_DECLARE_OPERATORS_FOR_FLAGS(QmlMessageBox::StandardButtons)
