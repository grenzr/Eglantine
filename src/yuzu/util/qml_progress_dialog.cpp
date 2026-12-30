// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/util/qml_progress_dialog.h"

#include <algorithm>

#include <QCloseEvent>
#include <QCoreApplication>
#include <QShowEvent>
#include <QTimer>
#include <QUrl>

namespace {

constexpr int MinimumWaitMs = 50;

}

QmlProgressDialog::QmlProgressDialog(QWidget* parent, const QString& title, const QString& label,
                                     const QString& cancel_text, int minimum, int maximum)
    : QmlDialog(parent), label_{label}, cancel_text_{cancel_text}, minimum_{minimum},
      maximum_{std::max(minimum, maximum)}, value_{minimum - 1}, force_timer_{new QTimer{this}} {
    setObjectName(QStringLiteral("qmlProgressDialog"));
    setWindowTitle(title);
    setWindowModality(Qt::WindowModal);
    setWindowFlag(Qt::WindowCloseButtonHint, !cancel_text_.isEmpty());
    force_timer_->setSingleShot(true);
    connect(force_timer_, &QTimer::timeout, this, &QmlProgressDialog::ForceShow);
    Expose(QStringLiteral("progress"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ProgressDialog.qml")});
}

QmlProgressDialog::~QmlProgressDialog() = default;

bool QmlProgressDialog::NeedsShow(int value) const {
    const qint64 elapsed = start_time_.elapsed();
    if (elapsed >= minimum_duration_) {
        return true;
    }
    if (elapsed <= MinimumWaitMs) {
        return false;
    }
    const qint64 total_steps = static_cast<qint64>(maximum_) - minimum_;
    qint64 done = static_cast<qint64>(value) - minimum_;
    if (done == 0) {
        done = 1;
    }
    const qint64 estimate = elapsed * (total_steps - done) / done;
    return estimate >= minimum_duration_;
}

void QmlProgressDialog::SetValue(int value) {
    value = std::clamp(value, minimum_, maximum_);
    if (value_set_ && value_ == value) {
        return;
    }
    value_ = value;
    emit progressChanged();
    if (timed_) {
        if (shown_once_) {
            if (isModal()) {
                QCoreApplication::processEvents();
            }
        } else if (!value_set_ || value == minimum_) {
            start_time_.start();
            force_timer_->start(minimum_duration_);
            value_set_ = true;
            return;
        } else {
            value_set_ = true;
            if (NeedsShow(value)) {
                show();
                shown_once_ = true;
            }
        }
    }
    value_set_ = true;
    if (auto_reset_ && value == maximum_ && maximum_ > minimum_) {
        Reset();
    }
}

void QmlProgressDialog::SetLabel(const QString& label) {
    label_ = label;
    emit progressChanged();
}

void QmlProgressDialog::SetMinimum(int minimum) {
    SetRange(minimum, std::max(minimum, maximum_));
}

void QmlProgressDialog::SetMaximum(int maximum) {
    SetRange(std::min(minimum_, maximum), maximum);
}

void QmlProgressDialog::SetRange(int minimum, int maximum) {
    minimum_ = minimum;
    maximum_ = std::max(minimum, maximum);
    if (value_ < minimum_ - 1 || value_ > maximum_) {
        value_ = minimum_ - 1;
    }
    emit progressChanged();
}

void QmlProgressDialog::SetMinimumDuration(int milliseconds) {
    if (!timed_) {
        timed_ = true;
        start_time_.start();
        force_timer_->start(minimum_duration_);
    }
    minimum_duration_ = milliseconds;
    if (value_ == minimum_) {
        force_timer_->start(milliseconds);
    }
}

void QmlProgressDialog::SetAutoClose(bool auto_close) {
    auto_close_ = auto_close;
}

void QmlProgressDialog::SetAutoReset(bool auto_reset) {
    auto_reset_ = auto_reset;
}

void QmlProgressDialog::Reset() {
    if (auto_close_) {
        hide();
    }
    value_ = minimum_ - 1;
    canceled_ = false;
    shown_once_ = false;
    value_set_ = false;
    force_timer_->stop();
    emit progressChanged();
}

void QmlProgressDialog::Finish() {
    force_timer_->stop();
    if (isVisible()) {
        done(QDialog::Accepted);
    }
}

void QmlProgressDialog::ForceShow() {
    force_timer_->stop();
    if (shown_once_ || canceled_) {
        return;
    }
    show();
    shown_once_ = true;
}

void QmlProgressDialog::showEvent(QShowEvent* event) {
    shown_once_ = true;
    QmlDialog::showEvent(event);
}

void QmlProgressDialog::closeEvent(QCloseEvent* event) {
    if (cancel_text_.isEmpty() && event->spontaneous()) {
        event->ignore();
        return;
    }
    force_timer_->stop();
    cancel();
    event->accept();
}

void QmlProgressDialog::cancel() {
    if (cancel_text_.isEmpty() || canceled_) {
        return;
    }
    setResult(QDialog::Rejected);
    const bool auto_close = auto_close_;
    auto_close_ = true;
    Reset();
    auto_close_ = auto_close;
    canceled_ = true;
    emit canceled();
}

void QmlProgressDialog::reject() {
    cancel();
}
