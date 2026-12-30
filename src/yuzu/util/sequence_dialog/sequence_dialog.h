// SPDX-FileCopyrightText: 2018 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QKeySequence>
#include <QString>
#include "yuzu/util/qml_dialog.h"

class QCloseEvent;

class SequenceDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString sequenceText READ sequenceText NOTIFY sequenceChanged)

public:
    explicit SequenceDialog(QWidget* parent = nullptr);
    ~SequenceDialog() override;

    QKeySequence GetSequence() const;
    void closeEvent(QCloseEvent*) override;

    [[nodiscard]] QString sequenceText() const;

    Q_INVOKABLE bool capture(int key, int modifiers, const QString& text);

signals:
    void sequenceChanged();

private:
    bool focusNextPrevChild(bool next) override;

    QKeySequence sequence;
};
