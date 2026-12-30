// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVector>

#include "yuzu/util/qml_dialog.h"

class ChecklistDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString prompt READ prompt CONSTANT)
    Q_PROPERTY(QString acceptText READ acceptText CONSTANT)
    Q_PROPERTY(QVariantList items READ items CONSTANT)

public:
    ChecklistDialog(QWidget* parent, const QString& title, const QString& prompt,
                    const QStringList& labels, bool checked, const QString& accept_text,
                    QSize size);
    ~ChecklistDialog() override;

    [[nodiscard]] QVector<bool> Checked() const {
        return checked_state;
    }

    [[nodiscard]] QString prompt() const {
        return prompt_text;
    }
    [[nodiscard]] QString acceptText() const {
        return accept_text;
    }
    [[nodiscard]] QVariantList items() const;

    Q_INVOKABLE void setChecked(int index, bool checked);

private:
    QString prompt_text;
    QString accept_text;
    QStringList item_labels;
    QVector<bool> checked_state;
};
