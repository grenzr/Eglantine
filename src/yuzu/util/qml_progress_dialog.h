// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QElapsedTimer>
#include <QString>

#include "yuzu/util/qml_dialog.h"

class QCloseEvent;
class QShowEvent;
class QTimer;

class QmlProgressDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString label READ label NOTIFY progressChanged)
    Q_PROPERTY(int value READ value NOTIFY progressChanged)
    Q_PROPERTY(int minimum READ minimum NOTIFY progressChanged)
    Q_PROPERTY(int maximum READ maximum NOTIFY progressChanged)
    Q_PROPERTY(QString cancelText READ cancelText CONSTANT)

public:
    explicit QmlProgressDialog(QWidget* parent, const QString& title, const QString& label,
                               const QString& cancel_text, int minimum, int maximum);
    ~QmlProgressDialog() override;

    void SetValue(int value);
    void SetLabel(const QString& label);
    void SetMinimum(int minimum);
    void SetMaximum(int maximum);
    void SetRange(int minimum, int maximum);
    void SetMinimumDuration(int milliseconds);
    void SetAutoClose(bool auto_close);
    void SetAutoReset(bool auto_reset);
    void Reset();
    void Finish();
    [[nodiscard]] bool WasCanceled() const {
        return canceled_;
    }

    [[nodiscard]] QString label() const {
        return label_;
    }
    [[nodiscard]] int value() const {
        return value_;
    }
    [[nodiscard]] int minimum() const {
        return minimum_;
    }
    [[nodiscard]] int maximum() const {
        return maximum_;
    }
    [[nodiscard]] QString cancelText() const {
        return cancel_text_;
    }

    Q_INVOKABLE void cancel();

    void reject() override;

signals:
    void progressChanged();
    void canceled();

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void ForceShow();
    [[nodiscard]] bool NeedsShow(int value) const;

    QString label_;
    QString cancel_text_;
    int minimum_;
    int maximum_;
    int value_;
    bool canceled_{};
    bool auto_close_{};
    bool auto_reset_{};
    bool timed_{};
    bool shown_once_{};
    bool value_set_{};
    int minimum_duration_{4000};
    QTimer* force_timer_;
    QElapsedTimer start_time_;
};
