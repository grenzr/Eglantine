// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QUrl>
#include "yuzu/util/limitable_input_dialog.h"

LimitableInputDialog::LimitableInputDialog(QWidget* parent, const QString& title,
                                           const QString& label, int min_character_limit,
                                           int max_character_limit, InputLimiter limit_type)
    : QmlDialog{parent}, label_text{label}, min_length{min_character_limit},
      max_length{max_character_limit} {
    setObjectName(QStringLiteral("limitableInputDialog"));
    setWindowTitle(title);
    if (limit_type == InputLimiter::Filesystem) {
        invalid_characters = QStringLiteral("<>:;\"/\\|,.!?*");
    }
    LoadQml(QUrl{QStringLiteral("qrc:/qml/LimitableInput.qml")});
}

LimitableInputDialog::~LimitableInputDialog() = default;

QString LimitableInputDialog::invalidText() const {
    return tr("The text can't contain any of the following characters:\n%1")
        .arg(invalid_characters);
}

QVariantMap LimitableInputDialog::edit(const QString& value, int cursor) {
    QString cleaned;
    cleaned.reserve(value.size());
    int new_cursor = cursor;
    for (int i = 0; i < value.size(); ++i) {
        if (invalid_characters.contains(value.at(i))) {
            if (i < cursor) {
                --new_cursor;
            }
            continue;
        }
        cleaned.append(value.at(i));
    }
    cleaned.truncate(max_length);
    if (cleaned != entered_text) {
        entered_text = cleaned;
        emit textChanged();
    }
    return {{QStringLiteral("text"), cleaned},
            {QStringLiteral("cursor"), qBound(0, new_cursor, static_cast<int>(cleaned.size()))}};
}

QString LimitableInputDialog::GetText(QWidget* parent, const QString& title, const QString& text,
                                      int min_character_limit, int max_character_limit,
                                      InputLimiter limit_type) {
    Q_ASSERT(min_character_limit <= max_character_limit);

    LimitableInputDialog dialog{parent,           title, text, min_character_limit,
                                max_character_limit, limit_type};
    if (dialog.exec() != QDialog::Accepted) {
        return {};
    }
    return dialog.text();
}
