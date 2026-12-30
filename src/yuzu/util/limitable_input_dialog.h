// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>
#include <QVariantMap>
#include "yuzu/util/qml_dialog.h"

class LimitableInputDialog final : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString labelText READ labelText CONSTANT)
    Q_PROPERTY(QString invalidCharacters READ invalidCharacters CONSTANT)
    Q_PROPERTY(QString invalidText READ invalidText CONSTANT)
    Q_PROPERTY(int minLength READ minLength CONSTANT)
    Q_PROPERTY(int maxLength READ maxLength CONSTANT)
    Q_PROPERTY(QString text READ text NOTIFY textChanged)
    Q_PROPERTY(bool acceptable READ acceptable NOTIFY textChanged)

public:
    enum class InputLimiter {
        None,
        Filesystem,
    };

    explicit LimitableInputDialog(QWidget* parent, const QString& title, const QString& label,
                                  int min_character_limit, int max_character_limit,
                                  InputLimiter limit_type);
    ~LimitableInputDialog() override;

    static QString GetText(QWidget* parent, const QString& title, const QString& text,
                           int min_character_limit, int max_character_limit,
                           InputLimiter limit_type = InputLimiter::None);

    [[nodiscard]] QString labelText() const {
        return label_text;
    }
    [[nodiscard]] QString invalidCharacters() const {
        return invalid_characters;
    }
    [[nodiscard]] QString invalidText() const;
    [[nodiscard]] int minLength() const {
        return min_length;
    }
    [[nodiscard]] int maxLength() const {
        return max_length;
    }
    [[nodiscard]] QString text() const {
        return entered_text;
    }
    [[nodiscard]] bool acceptable() const {
        return entered_text.length() >= min_length;
    }

    Q_INVOKABLE QVariantMap edit(const QString& value, int cursor);

signals:
    void textChanged();

private:
    QString label_text;
    QString invalid_characters;
    QString entered_text;
    int min_length;
    int max_length;
};
