// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cstring>
#include <span>

#include <QCoreApplication>
#include <QVariantMap>

#include "common/string_util.h"
#include "hid_core/hid_types.h"
#include "yuzu/applets/software_keyboard_model.h"

namespace {

#include "yuzu/applets/software_keyboard.inc"

using namespace Service::AM::Frontend;

constexpr std::size_t NUM_LAYOUTS = software_keyboard_layouts.size();

int RoleValue(SoftwareKeyboardKeyRole role) {
    return static_cast<int>(role);
}

QString RoleName(SoftwareKeyboardKeyRole role) {
    switch (role) {
    case SoftwareKeyboardKeyRole::Character:
        return QStringLiteral("character");
    case SoftwareKeyboardKeyRole::Backspace:
        return QStringLiteral("backspace");
    case SoftwareKeyboardKeyRole::Return:
        return QStringLiteral("return");
    case SoftwareKeyboardKeyRole::Ok:
        return QStringLiteral("ok");
    case SoftwareKeyboardKeyRole::Shift:
        return QStringLiteral("shift");
    case SoftwareKeyboardKeyRole::Space:
        return QStringLiteral("space");
    case SoftwareKeyboardKeyRole::LeftOptional:
        return QStringLiteral("leftOptional");
    case SoftwareKeyboardKeyRole::RightOptional:
        return QStringLiteral("rightOptional");
    }
    return {};
}

QVariantList IntList(std::span<const int> values) {
    QVariantList list;
    for (const int value : values) {
        list.append(value);
    }
    return list;
}

}

SoftwareKeyboardModel::SoftwareKeyboardModel(
    bool is_inline_, Core::Frontend::KeyboardInitializeParameters initialize_parameters_,
    QObject* parent)
    : QObject(parent), is_inline{is_inline_},
      initialize_parameters{std::move(initialize_parameters_)} {
    static_assert(NUM_LAYOUTS == 3);
    BuildNavigationGrids();

    text_ = QString::fromStdU16String(initialize_parameters.initial_text);
    if (is_inline || !boxMode()) {
        if (!is_inline) {
            text_ = text_.left(maxLength());
        }
        cursor_ = std::clamp(initialize_parameters.initial_cursor_position, 0,
                             static_cast<int>(text_.size()));
    } else {
        cursor_ =
            initialize_parameters.initial_cursor_position == 0 ? 0 : static_cast<int>(text_.size());
    }
}

SoftwareKeyboardModel::~SoftwareKeyboardModel() = default;

void SoftwareKeyboardModel::BuildNavigationGrids() {
    for (std::size_t index = 0; index < NUM_LAYOUTS; ++index) {
        auto& grid = grids[index];
        int first_row = 1 << 16;
        int first_column = 1 << 16;
        int last_row = 0;
        int last_column = 0;
        for (const auto& key : software_keyboard_keys) {
            if (key.layout != static_cast<int>(index)) {
                continue;
            }
            first_row = std::min(first_row, key.row);
            first_column = std::min(first_column, key.column);
            last_row = std::max(last_row, key.row + key.row_span);
            last_column = std::max(last_column, key.column + key.column_span);
        }
        grid.first_row = first_row;
        grid.first_column = first_column;
        grid.rows = last_row - first_row;
        grid.columns = last_column - first_column;
        grid.cells.assign(static_cast<std::size_t>(grid.rows * grid.columns), -1);
        for (std::size_t key_index = 0; key_index < software_keyboard_keys.size(); ++key_index) {
            const auto& key = software_keyboard_keys[key_index];
            if (key.layout != static_cast<int>(index)) {
                continue;
            }
            for (int r = key.row; r < key.row + key.row_span; ++r) {
                for (int c = key.column; c < key.column + key.column_span; ++c) {
                    grid.cells[static_cast<std::size_t>((r - first_row) * grid.columns +
                                                        (c - first_column))] =
                        static_cast<int>(key_index);
                }
            }
        }
    }
}

QVariantList SoftwareKeyboardModel::layouts() const {
    QVariantList list;
    for (std::size_t index = 0; index < NUM_LAYOUTS; ++index) {
        const auto& info = software_keyboard_layouts[index];
        QVariantList members;
        for (std::size_t key_index = 0; key_index < software_keyboard_keys.size(); ++key_index) {
            if (software_keyboard_keys[key_index].layout == static_cast<int>(index)) {
                members.append(static_cast<int>(key_index));
            }
        }
        QVariantMap entry;
        entry.insert(QStringLiteral("name"), QString::fromLatin1(info.name));
        entry.insert(QStringLiteral("rowStretch"), IntList(info.row_stretch));
        entry.insert(QStringLiteral("columnStretch"), IntList(info.column_stretch));
        entry.insert(QStringLiteral("keys"), members);
        list.append(entry);
    }
    return list;
}

QVariantList SoftwareKeyboardModel::keys() const {
    QVariantList list;
    for (const auto& key : software_keyboard_keys) {
        QString label;
        switch (key.role) {
        case SoftwareKeyboardKeyRole::Character:
            label = QString::fromUtf8(key.text);
            break;
        case SoftwareKeyboardKeyRole::Ok:
            label = initialize_parameters.ok_text.empty()
                        ? QCoreApplication::translate("QtSoftwareKeyboardDialog", key.label)
                        : QString::fromStdU16String(initialize_parameters.ok_text);
            break;
        case SoftwareKeyboardKeyRole::LeftOptional:
            label = QChar{initialize_parameters.left_optional_symbol_key};
            break;
        case SoftwareKeyboardKeyRole::RightOptional:
            label = QChar{initialize_parameters.right_optional_symbol_key};
            break;
        default:
            label = std::strlen(key.label) == 0
                        ? QString{}
                        : QCoreApplication::translate("QtSoftwareKeyboardDialog", key.label);
            break;
        }
        QVariantMap entry;
        entry.insert(QStringLiteral("name"), QString::fromLatin1(key.name));
        entry.insert(QStringLiteral("layout"), key.layout);
        entry.insert(QStringLiteral("row"), key.row);
        entry.insert(QStringLiteral("column"), key.column);
        entry.insert(QStringLiteral("rowSpan"), key.row_span);
        entry.insert(QStringLiteral("columnSpan"), key.column_span);
        entry.insert(QStringLiteral("role"), RoleName(key.role));
        entry.insert(QStringLiteral("label"), label);
        list.append(entry);
    }
    return list;
}

bool SoftwareKeyboardModel::IsKeyEnabled(int key) const {
    if (key < 0 || key >= static_cast<int>(software_keyboard_keys.size())) {
        return false;
    }
    const auto& info = software_keyboard_keys[static_cast<std::size_t>(key)];
    const auto& flags = initialize_parameters.key_disable_flags;

    switch (info.role) {
    case SoftwareKeyboardKeyRole::Ok:
        return ok_enabled;
    case SoftwareKeyboardKeyRole::Backspace:
        return backspace_enabled;
    case SoftwareKeyboardKeyRole::Return:
        return initialize_parameters.enable_return_button;
    case SoftwareKeyboardKeyRole::LeftOptional:
        return initialize_parameters.left_optional_symbol_key != '\0';
    case SoftwareKeyboardKeyRole::RightOptional:
        return initialize_parameters.right_optional_symbol_key != '\0';
    default:
        break;
    }

    const std::array<std::pair<unsigned, bool>, 7> disable_flags{{
        {SoftwareKeyboardDisabledBySpace, flags.space != 0},
        {SoftwareKeyboardDisabledByAt, flags.at != 0},
        {SoftwareKeyboardDisabledByPercent, flags.percent != 0},
        {SoftwareKeyboardDisabledBySlash, flags.slash != 0},
        {SoftwareKeyboardDisabledByBackslash, flags.backslash != 0},
        {SoftwareKeyboardDisabledByNumbers, flags.numbers != 0},
        {SoftwareKeyboardDisabledByUsername, flags.username != 0},
    }};
    return std::none_of(disable_flags.begin(), disable_flags.end(), [&info](const auto& flag) {
        return (info.disabled_by & flag.first) != 0 && flag.second;
    });
}

QVariantList SoftwareKeyboardModel::keyEnabled() const {
    QVariantList list;
    for (std::size_t key = 0; key < software_keyboard_keys.size(); ++key) {
        list.append(IsKeyEnabled(static_cast<int>(key)));
    }
    return list;
}

QVariantList SoftwareKeyboardModel::keyVisible() const {
    QVariantList list;
    for (const auto& key : software_keyboard_keys) {
        switch (key.role) {
        case SoftwareKeyboardKeyRole::LeftOptional:
            list.append(initialize_parameters.left_optional_symbol_key != '\0');
            break;
        case SoftwareKeyboardKeyRole::RightOptional:
            list.append(initialize_parameters.right_optional_symbol_key != '\0');
            break;
        default:
            list.append(true);
            break;
        }
    }
    return list;
}

int SoftwareKeyboardModel::GridKey(std::size_t grid_row, std::size_t grid_column) const {
    const auto& grid = grids[static_cast<std::size_t>(layout)];
    if (grid_row >= static_cast<std::size_t>(grid.rows) ||
        grid_column >= static_cast<std::size_t>(grid.columns)) {
        return -1;
    }
    return grid.cells[grid_row * static_cast<std::size_t>(grid.columns) + grid_column];
}

int SoftwareKeyboardModel::focusedKey() const {
    return GridKey(row, column);
}

int SoftwareKeyboardModel::KeyIndex(Layout key_layout, const char* name) const {
    for (std::size_t index = 0; index < software_keyboard_keys.size(); ++index) {
        const auto& key = software_keyboard_keys[index];
        if (key.layout == static_cast<int>(key_layout) && std::strcmp(key.name, name) == 0) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

int SoftwareKeyboardModel::LayoutKey(int role) const {
    for (std::size_t index = 0; index < software_keyboard_keys.size(); ++index) {
        const auto& key = software_keyboard_keys[index];
        if (key.layout == static_cast<int>(layout) && RoleValue(key.role) == role) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

QString SoftwareKeyboardModel::charactersText() const {
    return QStringLiteral("%1/%2").arg(text_.size()).arg(initialize_parameters.max_text_length);
}

bool SoftwareKeyboardModel::boxMode() const {
    return initialize_parameters.text_draw_type != SwkbdTextDrawType::Line &&
           initialize_parameters.text_draw_type != SwkbdTextDrawType::DownloadCode;
}

bool SoftwareKeyboardModel::passwordMode() const {
    return initialize_parameters.password_mode == SwkbdPasswordMode::Enabled;
}

bool SoftwareKeyboardModel::wideLine() const {
    return initialize_parameters.max_text_length > 10;
}

int SoftwareKeyboardModel::maxLength() const {
    return static_cast<int>(initialize_parameters.max_text_length);
}

QString SoftwareKeyboardModel::headerText() const {
    return QString::fromStdU16String(initialize_parameters.header_text);
}

QString SoftwareKeyboardModel::subText() const {
    return QString::fromStdU16String(initialize_parameters.sub_text);
}

QString SoftwareKeyboardModel::guideText() const {
    return QString::fromStdU16String(initialize_parameters.guide_text);
}

void SoftwareKeyboardModel::SetControllerImage(QString image, QString suffix) {
    controller_image = std::move(image);
    icon_suffix = std::move(suffix);
    emit appearanceChanged();
}

void SoftwareKeyboardModel::Show() {
    SetKeyboardType();
    UpdateBackspaceOkEnabled();
    emit appearanceChanged();
}

void SoftwareKeyboardModel::ApplyAppearParameters(
    const Core::Frontend::InlineAppearParameters& appear_parameters) {
    initialize_parameters.max_text_length = appear_parameters.max_text_length;
    initialize_parameters.min_text_length = appear_parameters.min_text_length;
    initialize_parameters.type = appear_parameters.type;
    initialize_parameters.key_disable_flags = appear_parameters.key_disable_flags;
    initialize_parameters.enable_backspace_button = appear_parameters.enable_backspace_button;
    initialize_parameters.enable_return_button = appear_parameters.enable_return_button;
    initialize_parameters.disable_cancel_button = appear_parameters.disable_cancel_button;
    Show();
}

void SoftwareKeyboardModel::SetInlineText(const std::u16string& new_text, s32 new_cursor) {
    text_ = QString::fromStdU16String(new_text);
    cursor_ = new_cursor;
    UpdateBackspaceOkEnabled();
    emit textStateChanged();
}

void SoftwareKeyboardModel::ResetNavigation() {
    row = 0;
    column = 0;
    emit focusedKeyChanged();
}

void SoftwareKeyboardModel::SetKeyboardType() {
    layout =
        initialize_parameters.type == SwkbdType::NumberPad ? Layout::NumberPad : Layout::LowerCase;
    emit layoutChanged();
    emit focusedKeyChanged();
    emit keysChanged();
}

void SoftwareKeyboardModel::UpdateBackspaceOkEnabled() {
    ok_enabled = static_cast<u32>(text_.size()) >= initialize_parameters.min_text_length;
    backspace_enabled = initialize_parameters.enable_backspace_button && cursor_ > 0;
    emit keysChanged();
}

void SoftwareKeyboardModel::UpdateNormalState() {
    ok_enabled = ValidateInputText(text_);
    backspace_enabled = initialize_parameters.enable_backspace_button && cursor_ > 0;
    emit keysChanged();
    emit textStateChanged();
}

bool SoftwareKeyboardModel::ValidateInputText(const QString& input_text) const {
    const auto& key_disable_flags = initialize_parameters.key_disable_flags;

    const auto input_text_length = static_cast<u32>(input_text.length());

    if (input_text_length < initialize_parameters.min_text_length ||
        input_text_length > initialize_parameters.max_text_length) {
        return false;
    }

    if (key_disable_flags.space && input_text.contains(QLatin1Char{' '})) {
        return false;
    }

    if ((key_disable_flags.at || key_disable_flags.username) &&
        input_text.contains(QLatin1Char{'@'})) {
        return false;
    }

    if ((key_disable_flags.percent || key_disable_flags.username) &&
        input_text.contains(QLatin1Char{'%'})) {
        return false;
    }

    if (key_disable_flags.slash && input_text.contains(QLatin1Char{'/'})) {
        return false;
    }

    if ((key_disable_flags.backslash || key_disable_flags.username) &&
        input_text.contains(QLatin1Char('\\'))) {
        return false;
    }

    if (key_disable_flags.numbers &&
        std::any_of(input_text.begin(), input_text.end(), [](QChar c) { return c.isDigit(); })) {
        return false;
    }

    if (layout == Layout::NumberPad &&
        std::any_of(input_text.begin(), input_text.end(), [this](QChar c) {
            return !c.isDigit() && c != QChar{initialize_parameters.left_optional_symbol_key} &&
                   c != QChar{initialize_parameters.right_optional_symbol_key};
        })) {
        return false;
    }

    return true;
}

void SoftwareKeyboardModel::ChangeLayout() {
    switch (layout) {
    case Layout::LowerCase:
        layout = Layout::UpperCase;
        break;
    case Layout::UpperCase:
        if (caps_lock_enabled) {
            caps_lock_enabled = false;
            layout = Layout::LowerCase;
        } else {
            caps_lock_enabled = true;
        }
        break;
    case Layout::NumberPad:
    default:
        return;
    }
    emit layoutChanged();
    emit focusedKeyChanged();
}

void SoftwareKeyboardModel::SetText(QString new_text, int new_cursor) {
    if (!boxMode()) {
        new_text = new_text.left(maxLength());
    } else if (static_cast<u32>(new_text.size()) > initialize_parameters.max_text_length &&
               new_cursor > 0) {
        new_text.remove(new_cursor - 1, 1);
        --new_cursor;
    }
    text_ = std::move(new_text);
    cursor_ = std::clamp(new_cursor, 0, static_cast<int>(text_.size()));
    UpdateNormalState();
}

void SoftwareKeyboardModel::editText(const QString& new_text, int new_cursor) {
    if (is_inline) {
        return;
    }
    SetText(new_text, new_cursor);
}

void SoftwareKeyboardModel::moveCursor(int new_cursor) {
    if (is_inline) {
        return;
    }
    const int clamped = std::clamp(new_cursor, 0, static_cast<int>(text_.size()));
    if (clamped == cursor_) {
        return;
    }
    cursor_ = clamped;
    backspace_enabled = initialize_parameters.enable_backspace_button && cursor_ > 0;
    emit keysChanged();
    emit textStateChanged();
}

void SoftwareKeyboardModel::NormalTextInsertString(const QString& string) {
    QString new_text = text_;
    QString insertion = string;
    if (!boxMode()) {
        const int room = std::max(0, maxLength() - static_cast<int>(new_text.size()));
        insertion = insertion.left(room);
    }
    new_text.insert(cursor_, insertion);
    SetText(std::move(new_text), cursor_ + static_cast<int>(insertion.size()));
}

void SoftwareKeyboardModel::NormalBackspace() {
    if (cursor_ <= 0) {
        return;
    }
    QString new_text = text_;
    new_text.remove(cursor_ - 1, 1);
    SetText(std::move(new_text), cursor_ - 1);
}

void SoftwareKeyboardModel::EmitSubmitNormal(SwkbdResult result, bool confirmed) {
    emit SubmitNormalText(result, CurrentText(), confirmed);
}

std::u16string SoftwareKeyboardModel::CurrentText() const {
    return Common::U16StringFromBuffer(text_.utf16(), text_.size());
}

void SoftwareKeyboardModel::submitFromReturn() {
    TranslateButtonPress(Core::HID::NpadButton::Plus);
}

void SoftwareKeyboardModel::pressKey(int key) {
    if (!IsKeyEnabled(key)) {
        return;
    }
    if (is_inline) {
        InlineKeyPressed(key);
    } else {
        NormalKeyPressed(key);
    }
}

void SoftwareKeyboardModel::hoverKey(int key) {
    if (key < 0 || key >= static_cast<int>(software_keyboard_keys.size())) {
        return;
    }
    const auto& info = software_keyboard_keys[static_cast<std::size_t>(key)];
    if (info.layout != static_cast<int>(layout)) {
        return;
    }
    const auto& grid = grids[static_cast<std::size_t>(layout)];
    const auto new_row = static_cast<std::size_t>(info.row - grid.first_row);
    const auto new_column = static_cast<std::size_t>(info.column - grid.first_column);
    if (GridKey(row, column) == key) {
        return;
    }
    row = new_row;
    column = new_column;
    emit focusedKeyChanged();
}

void SoftwareKeyboardModel::NormalKeyPressed(int key) {
    const auto& info = software_keyboard_keys[static_cast<std::size_t>(key)];
    switch (info.role) {
    case SoftwareKeyboardKeyRole::Return:
        NormalTextInsertString(QStringLiteral("\n"));
        return;
    case SoftwareKeyboardKeyRole::Space:
        NormalTextInsertString(QStringLiteral(" "));
        return;
    case SoftwareKeyboardKeyRole::Shift:
        ChangeLayout();
        return;
    case SoftwareKeyboardKeyRole::Backspace:
        NormalBackspace();
        return;
    case SoftwareKeyboardKeyRole::Ok:
        EmitSubmitNormal(SwkbdResult::Ok);
        return;
    case SoftwareKeyboardKeyRole::LeftOptional:
        NormalTextInsertString(QChar{initialize_parameters.left_optional_symbol_key});
        break;
    case SoftwareKeyboardKeyRole::RightOptional:
        NormalTextInsertString(QChar{initialize_parameters.right_optional_symbol_key});
        break;
    case SoftwareKeyboardKeyRole::Character:
        NormalTextInsertString(QString::fromUtf8(info.text));
        break;
    }

    if (layout == Layout::UpperCase && !caps_lock_enabled) {
        caps_lock_enabled = true;
        ChangeLayout();
    }
}

void SoftwareKeyboardModel::InlineKeyPressed(int key) {
    const auto& info = software_keyboard_keys[static_cast<std::size_t>(key)];
    switch (info.role) {
    case SoftwareKeyboardKeyRole::Return:
        InlineTextInsertString(QStringLiteral("\n"));
        return;
    case SoftwareKeyboardKeyRole::Space:
        InlineTextInsertString(QStringLiteral(" "));
        return;
    case SoftwareKeyboardKeyRole::Shift:
        ChangeLayout();
        return;
    case SoftwareKeyboardKeyRole::Backspace:
        if (cursor_ <= 0 || text_.isEmpty()) {
            cursor_ = 0;
            return;
        }
        --cursor_;
        text_.remove(cursor_, 1);
        UpdateBackspaceOkEnabled();
        emit textStateChanged();
        emit SubmitInlineText(SwkbdReplyType::ChangedString, CurrentText(), cursor_);
        return;
    case SoftwareKeyboardKeyRole::Ok:
        emit SubmitInlineText(SwkbdReplyType::DecidedEnter, CurrentText(), cursor_);
        return;
    case SoftwareKeyboardKeyRole::LeftOptional:
        InlineTextInsertString(QChar{initialize_parameters.left_optional_symbol_key});
        break;
    case SoftwareKeyboardKeyRole::RightOptional:
        InlineTextInsertString(QChar{initialize_parameters.right_optional_symbol_key});
        break;
    case SoftwareKeyboardKeyRole::Character:
        InlineTextInsertString(QString::fromUtf8(info.text));
        break;
    }

    if (layout == Layout::UpperCase && !caps_lock_enabled) {
        caps_lock_enabled = true;
        ChangeLayout();
    }
}

void SoftwareKeyboardModel::InlineTextInsertString(const QString& string) {
    if (static_cast<u32>(text_.size() + string.size()) > initialize_parameters.max_text_length) {
        return;
    }

    text_.insert(cursor_, string);
    cursor_ += static_cast<int>(string.size());

    UpdateBackspaceOkEnabled();
    emit textStateChanged();
    emit SubmitInlineText(SwkbdReplyType::ChangedString, CurrentText(), cursor_);
}

bool SoftwareKeyboardModel::inlineKeyPressed(int key, const QString& entered_text) {
    if (!is_inline) {
        return false;
    }

    switch (key) {
    case Qt::Key_Escape:
        return false;
    case Qt::Key_Backspace:
        ClickLayoutKey(RoleValue(SoftwareKeyboardKeyRole::Backspace));
        return true;
    case Qt::Key_Return:
        ClickLayoutKey(RoleValue(SoftwareKeyboardKeyRole::Ok));
        return true;
    case Qt::Key_Left:
        MoveTextCursorDirection(Direction::Left);
        return true;
    case Qt::Key_Right:
        MoveTextCursorDirection(Direction::Right);
        return true;
    default:
        break;
    }

    if (entered_text.isEmpty()) {
        return true;
    }

    InlineTextInsertString(entered_text);
    return true;
}

void SoftwareKeyboardModel::ClickLayoutKey(int role) {
    pressKey(LayoutKey(role));
}

void SoftwareKeyboardModel::TranslateButtonPress(Core::HID::NpadButton button) {
    switch (button) {
    case Core::HID::NpadButton::A:
        pressKey(focusedKey());
        break;
    case Core::HID::NpadButton::B:
        ClickLayoutKey(RoleValue(SoftwareKeyboardKeyRole::Backspace));
        break;
    case Core::HID::NpadButton::X:
        if (is_inline) {
            emit SubmitInlineText(SwkbdReplyType::DecidedCancel, CurrentText(), cursor_);
        } else {
            EmitSubmitNormal(SwkbdResult::Cancel);
        }
        break;
    case Core::HID::NpadButton::Y:
        if (layout != Layout::NumberPad) {
            ClickLayoutKey(RoleValue(SoftwareKeyboardKeyRole::Space));
        }
        break;
    case Core::HID::NpadButton::StickL:
    case Core::HID::NpadButton::StickR:
        if (layout != Layout::NumberPad) {
            ClickLayoutKey(RoleValue(SoftwareKeyboardKeyRole::Shift));
        }
        break;
    case Core::HID::NpadButton::L:
        MoveTextCursorDirection(Direction::Left);
        break;
    case Core::HID::NpadButton::R:
        MoveTextCursorDirection(Direction::Right);
        break;
    case Core::HID::NpadButton::Plus:
        ClickLayoutKey(RoleValue(SoftwareKeyboardKeyRole::Ok));
        break;
    case Core::HID::NpadButton::Left:
    case Core::HID::NpadButton::StickLLeft:
    case Core::HID::NpadButton::StickRLeft:
        MoveButtonDirection(Direction::Left);
        break;
    case Core::HID::NpadButton::Up:
    case Core::HID::NpadButton::StickLUp:
    case Core::HID::NpadButton::StickRUp:
        MoveButtonDirection(Direction::Up);
        break;
    case Core::HID::NpadButton::Right:
    case Core::HID::NpadButton::StickLRight:
    case Core::HID::NpadButton::StickRRight:
        MoveButtonDirection(Direction::Right);
        break;
    case Core::HID::NpadButton::Down:
    case Core::HID::NpadButton::StickLDown:
    case Core::HID::NpadButton::StickRDown:
        MoveButtonDirection(Direction::Down);
        break;
    default:
        break;
    }
}

void SoftwareKeyboardModel::MoveButtonDirection(Direction direction) {
    const auto& grid = grids[static_cast<std::size_t>(layout)];
    const auto max_rows = static_cast<std::size_t>(grid.rows);
    const auto max_columns = static_cast<std::size_t>(grid.columns);
    if (max_rows == 0 || max_columns == 0) {
        return;
    }

    const auto move_direction = [this, direction, max_rows, max_columns] {
        switch (direction) {
        case Direction::Left:
            column = (column + max_columns - 1) % max_columns;
            break;
        case Direction::Up:
            row = (row + max_rows - 1) % max_rows;
            break;
        case Direction::Right:
            column = (column + 1) % max_columns;
            break;
        case Direction::Down:
            row = (row + 1) % max_rows;
            break;
        }
    };

    const auto initial_row = row;
    const auto initial_column = column;

    const int prev_key = GridKey(row, column);
    move_direction();
    int curr_key = GridKey(row, column);

    while (curr_key < 0 || !IsKeyEnabled(curr_key) || curr_key == prev_key) {
        if (row == initial_row && column == initial_column) {
            break;
        }

        move_direction();
        curr_key = GridKey(row, column);
    }

    emit focusedKeyChanged();
}

void SoftwareKeyboardModel::MoveTextCursorDirection(Direction direction) {
    switch (direction) {
    case Direction::Left:
        if (is_inline) {
            if (cursor_ <= 0) {
                cursor_ = 0;
            } else {
                --cursor_;
                emit textStateChanged();
                emit SubmitInlineText(SwkbdReplyType::MovedCursor, CurrentText(), cursor_);
            }
        } else {
            moveCursor(cursor_ - 1);
        }
        break;
    case Direction::Right:
        if (is_inline) {
            if (cursor_ >= static_cast<int>(text_.size())) {
                cursor_ = static_cast<int>(text_.size());
            } else {
                ++cursor_;
                emit textStateChanged();
                emit SubmitInlineText(SwkbdReplyType::MovedCursor, CurrentText(), cursor_);
            }
        } else {
            moveCursor(cursor_ + 1);
        }
        break;
    default:
        break;
    }
}
