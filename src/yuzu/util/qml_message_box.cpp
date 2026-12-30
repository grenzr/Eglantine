// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/util/qml_message_box.h"

#include <algorithm>
#include <array>

#include <QShowEvent>
#include <QUrl>
#include <QVariantMap>

namespace {

struct StandardButtonInfo {
    QmlMessageBox::StandardButton button;
    QmlMessageBox::Role role;
    const char* label;
    const char* object_name;
};

constexpr std::array STANDARD_BUTTONS{
    StandardButtonInfo{QmlMessageBox::Ok, QmlMessageBox::Role::Accept,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "OK"), "okButton"},
    StandardButtonInfo{QmlMessageBox::Save, QmlMessageBox::Role::Accept,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Save"), "saveButton"},
    StandardButtonInfo{QmlMessageBox::SaveAll, QmlMessageBox::Role::Accept,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Save All"), "saveAllButton"},
    StandardButtonInfo{QmlMessageBox::Open, QmlMessageBox::Role::Accept,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Open"), "openButton"},
    StandardButtonInfo{QmlMessageBox::Yes, QmlMessageBox::Role::Yes,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Yes"), "yesButton"},
    StandardButtonInfo{QmlMessageBox::YesToAll, QmlMessageBox::Role::Yes,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Yes to All"), "yesToAllButton"},
    StandardButtonInfo{QmlMessageBox::No, QmlMessageBox::Role::No,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "No"), "noButton"},
    StandardButtonInfo{QmlMessageBox::NoToAll, QmlMessageBox::Role::No,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "No to All"), "noToAllButton"},
    StandardButtonInfo{QmlMessageBox::Abort, QmlMessageBox::Role::Reject,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Abort"), "abortButton"},
    StandardButtonInfo{QmlMessageBox::Retry, QmlMessageBox::Role::Accept,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Retry"), "retryButton"},
    StandardButtonInfo{QmlMessageBox::Ignore, QmlMessageBox::Role::Accept,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Ignore"), "ignoreButton"},
    StandardButtonInfo{QmlMessageBox::Close, QmlMessageBox::Role::Reject,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Close"), "closeButton"},
    StandardButtonInfo{QmlMessageBox::Cancel, QmlMessageBox::Role::Reject,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Cancel"), "cancelButton"},
    StandardButtonInfo{QmlMessageBox::Discard, QmlMessageBox::Role::Destructive,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Discard"), "discardButton"},
    StandardButtonInfo{QmlMessageBox::Help, QmlMessageBox::Role::Help,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Help"), "helpButton"},
    StandardButtonInfo{QmlMessageBox::Apply, QmlMessageBox::Role::Apply,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Apply"), "applyButton"},
    StandardButtonInfo{QmlMessageBox::Reset, QmlMessageBox::Role::Reset,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Reset"), "resetButton"},
    StandardButtonInfo{QmlMessageBox::RestoreDefaults, QmlMessageBox::Role::Reset,
                       QT_TRANSLATE_NOOP("QmlMessageBox", "Restore Defaults"),
                       "restoreDefaultsButton"},
};

const StandardButtonInfo* FindStandardButton(QmlMessageBox::StandardButton button) {
    const auto it =
        std::find_if(STANDARD_BUTTONS.begin(), STANDARD_BUTTONS.end(),
                     [button](const StandardButtonInfo& info) { return info.button == button; });
    return it != STANDARD_BUTTONS.end() ? &*it : nullptr;
}

bool AcceptsDialog(QmlMessageBox::Role role) {
    return role == QmlMessageBox::Role::Accept || role == QmlMessageBox::Role::Yes ||
           role == QmlMessageBox::Role::Apply;
}

}

QmlMessageBox::QmlMessageBox(QWidget* parent, Icon icon, const QString& title, const QString& text,
                             StandardButtons buttons)
    : QmlDialog(parent), icon_{icon}, text_{text} {
    setObjectName(QStringLiteral("qmlMessageBox"));
    setWindowTitle(title);
    setModal(true);
    SetStandardButtons(buttons);
}

QmlMessageBox::~QmlMessageBox() = default;

bool QmlMessageBox::ValidId(int id) const {
    return id >= 0 && id < static_cast<int>(buttons_.size());
}

int QmlMessageBox::AddButton(const QString& label, Role role, const QString& object_name) {
    buttons_.push_back({label, role, object_name, NoButton, true});
    emit contentChanged();
    return static_cast<int>(buttons_.size()) - 1;
}

int QmlMessageBox::AddButton(StandardButton button) {
    const int existing = Button(button);
    if (existing >= 0) {
        return existing;
    }
    const StandardButtonInfo* info = FindStandardButton(button);
    if (info == nullptr) {
        return -1;
    }
    buttons_.push_back(
        {tr(info->label), info->role, QString::fromLatin1(info->object_name), button, true});
    emit contentChanged();
    return static_cast<int>(buttons_.size()) - 1;
}

void QmlMessageBox::SetStandardButtons(StandardButtons buttons) {
    for (const StandardButtonInfo& info : STANDARD_BUTTONS) {
        if (buttons.testFlag(info.button)) {
            AddButton(info.button);
        }
    }
}

void QmlMessageBox::SetButtonVisible(int id, bool visible) {
    if (!ValidId(id)) {
        return;
    }
    buttons_[static_cast<size_t>(id)].visible = visible;
    emit contentChanged();
}

void QmlMessageBox::SetDefaultButton(int id) {
    default_ = id;
    emit contentChanged();
}

void QmlMessageBox::SetDefaultButton(StandardButton button) {
    SetDefaultButton(Button(button));
}

void QmlMessageBox::SetEscapeButton(int id) {
    escape_ = id;
}

void QmlMessageBox::SetEscapeButton(StandardButton button) {
    escape_ = Button(button);
}

void QmlMessageBox::SetText(const QString& text) {
    text_ = text;
    emit contentChanged();
}

void QmlMessageBox::SetInformativeText(const QString& informative) {
    informative_ = informative;
    emit contentChanged();
}

void QmlMessageBox::SetDetailedText(const QString& detailed) {
    detailed_ = detailed;
    emit contentChanged();
}

void QmlMessageBox::SetTextFormat(Qt::TextFormat format) {
    text_format_ = format;
    emit contentChanged();
}

void QmlMessageBox::SetRichText(bool rich) {
    SetTextFormat(rich ? Qt::RichText : Qt::PlainText);
}

void QmlMessageBox::SetIconColor(const QString& color) {
    icon_color_ = color;
    emit contentChanged();
}

void QmlMessageBox::SetCheckBox(const QString& label, bool checked) {
    check_box_text_ = label;
    checked_ = checked;
    emit contentChanged();
    emit checkedChanged();
}

void QmlMessageBox::SetTextInput(const QString& label, const QString& text, bool password) {
    input_ = password ? Input::Password : Input::Text;
    input_label_ = label;
    input_text_ = text;
    emit contentChanged();
    emit inputChanged();
}

void QmlMessageBox::SetInputPlaceholder(const QString& placeholder) {
    input_placeholder_ = placeholder;
    emit contentChanged();
}

void QmlMessageBox::SetItemInput(const QString& label, const QStringList& items, int current) {
    input_ = Input::Item;
    input_label_ = label;
    input_items_ = items;
    const int last = static_cast<int>(items.size()) - 1;
    input_index_ = items.isEmpty() ? -1 : std::clamp(current, 0, last);
    input_text_ = input_index_ >= 0 ? items[input_index_] : QString{};
    emit contentChanged();
    emit inputChanged();
}

void QmlMessageBox::SetIntInput(const QString& label, int value, int minimum, int maximum) {
    input_ = Input::Integer;
    input_label_ = label;
    input_minimum_ = minimum;
    input_maximum_ = std::max(minimum, maximum);
    input_value_ = std::clamp(value, input_minimum_, input_maximum_);
    emit contentChanged();
    emit inputChanged();
}

void QmlMessageBox::setChecked(bool checked) {
    if (checked_ == checked) {
        return;
    }
    checked_ = checked;
    emit checkedChanged();
}

void QmlMessageBox::setInputText(const QString& text) {
    if (input_text_ == text) {
        return;
    }
    input_text_ = text;
    emit inputChanged();
}

void QmlMessageBox::setInputIndex(int index) {
    if (index < 0 || index >= input_items_.size() || index == input_index_) {
        return;
    }
    input_index_ = index;
    input_text_ = input_items_[index];
    emit inputChanged();
}

void QmlMessageBox::setInputValue(int value) {
    const int clamped = std::clamp(value, input_minimum_, input_maximum_);
    if (clamped == input_value_) {
        return;
    }
    input_value_ = clamped;
    emit inputChanged();
}

int QmlMessageBox::DetectedEscapeButton() const {
    if (ValidId(escape_)) {
        return escape_;
    }
    const int cancel = Button(Cancel);
    if (cancel >= 0) {
        return cancel;
    }
    if (buttons_.size() == 1) {
        return 0;
    }
    const auto single_with_role = [this](Role role) {
        int found = -1;
        for (size_t i = 0; i < buttons_.size(); ++i) {
            if (buttons_[i].role != role) {
                continue;
            }
            if (found >= 0) {
                return -1;
            }
            found = static_cast<int>(i);
        }
        return found;
    };
    const int reject = single_with_role(Role::Reject);
    if (reject >= 0) {
        return reject;
    }
    return single_with_role(Role::No);
}

int QmlMessageBox::DetectedDefaultButton() const {
    if (ValidId(default_)) {
        return default_;
    }
    for (size_t i = 0; i < buttons_.size(); ++i) {
        if (buttons_[i].role == Role::Accept || buttons_[i].role == Role::Yes) {
            return static_cast<int>(i);
        }
    }
    return buttons_.empty() ? -1 : 0;
}

int QmlMessageBox::EscapeButton() const {
    return DetectedEscapeButton();
}

int QmlMessageBox::defaultButton() const {
    return DetectedDefaultButton();
}

void QmlMessageBox::Load() {
    if (loaded_) {
        return;
    }
    loaded_ = true;
    if (buttons_.empty()) {
        AddButton(Ok);
    }
    Expose(QStringLiteral("messageBox"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/MessageBox.qml")});
}

void QmlMessageBox::showEvent(QShowEvent* event) {
    Load();
    QmlDialog::showEvent(event);
}

int QmlMessageBox::Exec() {
    Load();
    clicked_ = -1;
    exec();
    if (clicked_ < 0) {
        clicked_ = DetectedEscapeButton();
    }
    return clicked_;
}

int QmlMessageBox::Button(StandardButton button) const {
    if (button == NoButton) {
        return -1;
    }
    for (size_t i = 0; i < buttons_.size(); ++i) {
        if (buttons_[i].standard == button) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

QmlMessageBox::StandardButton QmlMessageBox::StandardButtonOf(int id) const {
    if (!ValidId(id)) {
        return NoButton;
    }
    return buttons_[static_cast<size_t>(id)].standard;
}

QStringList QmlMessageBox::ButtonTexts() const {
    QStringList texts;
    for (const ButtonEntry& button : buttons_) {
        if (button.visible) {
            texts.push_back(button.label);
        }
    }
    return texts;
}

QString QmlMessageBox::DefaultButtonObjectName() const {
    const int id = DetectedDefaultButton();
    if (!ValidId(id)) {
        return {};
    }
    return buttons_[static_cast<size_t>(id)].object_name;
}

QString QmlMessageBox::iconName() const {
    switch (icon_) {
    case Icon::Information:
        return QStringLiteral("information");
    case Icon::Warning:
        return QStringLiteral("warning");
    case Icon::Critical:
        return QStringLiteral("critical");
    case Icon::Question:
        return QStringLiteral("question");
    case Icon::None:
        break;
    }
    return {};
}

QString QmlMessageBox::iconColor() const {
    if (!icon_color_.isEmpty()) {
        return icon_color_;
    }
    switch (icon_) {
    case Icon::Information:
    case Icon::Question:
        return QStringLiteral("#1f6feb");
    case Icon::Warning:
        return QStringLiteral("#d29922");
    case Icon::Critical:
        return QStringLiteral("#d32f2f");
    case Icon::None:
        break;
    }
    return {};
}

QString QmlMessageBox::inputKind() const {
    switch (input_) {
    case Input::Text:
        return QStringLiteral("text");
    case Input::Password:
        return QStringLiteral("password");
    case Input::Item:
        return QStringLiteral("item");
    case Input::Integer:
        return QStringLiteral("integer");
    case Input::None:
        break;
    }
    return {};
}

QVariantList QmlMessageBox::buttons() const {
    QVariantList list;
    for (const ButtonEntry& button : buttons_) {
        QVariantMap entry;
        entry.insert(QStringLiteral("text"), button.label);
        entry.insert(QStringLiteral("objectName"), button.object_name);
        entry.insert(QStringLiteral("destructive"), button.role == Role::Destructive);
        entry.insert(QStringLiteral("visible"), button.visible);
        list.push_back(entry);
    }
    return list;
}

void QmlMessageBox::click(int id) {
    if (!ValidId(id) || !buttons_[static_cast<size_t>(id)].visible) {
        return;
    }
    clicked_ = id;
    emit buttonClicked(id);
    if (AcceptsDialog(buttons_[static_cast<size_t>(id)].role)) {
        accept();
    } else {
        reject();
    }
}

void QmlMessageBox::escape() {
    const int id = DetectedEscapeButton();
    if (id >= 0) {
        click(id);
    }
}

QmlMessageBox::StandardButton QmlMessageBox::Show(QWidget* parent, Icon icon, const QString& title,
                                                  const QString& text, StandardButtons buttons,
                                                  StandardButton default_button) {
    QmlMessageBox box{parent, icon, title, text, buttons};
    box.SetDefaultButton(default_button);
    return box.StandardButtonOf(box.Exec());
}

QmlMessageBox::StandardButton QmlMessageBox::information(QWidget* parent, const QString& title,
                                                         const QString& text,
                                                         StandardButtons buttons,
                                                         StandardButton default_button) {
    return Show(parent, Icon::Information, title, text, buttons, default_button);
}

QmlMessageBox::StandardButton QmlMessageBox::warning(QWidget* parent, const QString& title,
                                                     const QString& text, StandardButtons buttons,
                                                     StandardButton default_button) {
    return Show(parent, Icon::Warning, title, text, buttons, default_button);
}

QmlMessageBox::StandardButton QmlMessageBox::critical(QWidget* parent, const QString& title,
                                                      const QString& text, StandardButtons buttons,
                                                      StandardButton default_button) {
    return Show(parent, Icon::Critical, title, text, buttons, default_button);
}

QmlMessageBox::StandardButton QmlMessageBox::question(QWidget* parent, const QString& title,
                                                      const QString& text, StandardButtons buttons,
                                                      StandardButton default_button) {
    return Show(parent, Icon::Question, title, text, buttons, default_button);
}

void QmlMessageBox::Information(QWidget* parent, const QString& title, const QString& text) {
    information(parent, title, text);
}

void QmlMessageBox::Warning(QWidget* parent, const QString& title, const QString& text) {
    warning(parent, title, text);
}

void QmlMessageBox::Critical(QWidget* parent, const QString& title, const QString& text) {
    critical(parent, title, text);
}

bool QmlMessageBox::Question(QWidget* parent, const QString& title, const QString& text,
                             bool default_yes) {
    return question(parent, title, text, StandardButtons{Yes, No}, default_yes ? Yes : No) == Yes;
}

bool QmlMessageBox::Confirm(QWidget* parent, const QString& title, const QString& text) {
    return question(parent, title, text, StandardButtons{Ok, Cancel}, Ok) == Ok;
}

bool QmlMessageBox::WarningOkCancel(QWidget* parent, const QString& title, const QString& text) {
    return warning(parent, title, text, StandardButtons{Ok, Cancel}, Ok) == Ok;
}

std::optional<QString> QmlMessageBox::GetText(QWidget* parent, const QString& title,
                                              const QString& label, const QString& text) {
    QmlMessageBox box{parent, Icon::None, title, {}, StandardButtons{Ok, Cancel}};
    box.SetTextInput(label, text);
    if (box.StandardButtonOf(box.Exec()) != Ok) {
        return std::nullopt;
    }
    return box.inputText();
}

std::optional<QString> QmlMessageBox::GetPassword(QWidget* parent, const QString& title,
                                                  const QString& label) {
    QmlMessageBox box{parent, Icon::None, title, {}, StandardButtons{Ok, Cancel}};
    box.SetTextInput(label, {}, true);
    if (box.StandardButtonOf(box.Exec()) != Ok) {
        return std::nullopt;
    }
    return box.inputText();
}

std::optional<int> QmlMessageBox::GetItem(QWidget* parent, const QString& title,
                                          const QString& label, const QStringList& items,
                                          int current) {
    QmlMessageBox box{parent, Icon::None, title, {}, StandardButtons{Ok, Cancel}};
    box.SetItemInput(label, items, current);
    if (box.StandardButtonOf(box.Exec()) != Ok || box.inputIndex() < 0) {
        return std::nullopt;
    }
    return box.inputIndex();
}

std::optional<int> QmlMessageBox::GetInt(QWidget* parent, const QString& title,
                                         const QString& label, int value, int minimum,
                                         int maximum) {
    QmlMessageBox box{parent, Icon::None, title, {}, StandardButtons{Ok, Cancel}};
    box.SetIntInput(label, value, minimum, maximum);
    if (box.StandardButtonOf(box.Exec()) != Ok) {
        return std::nullopt;
    }
    return box.inputValue();
}
