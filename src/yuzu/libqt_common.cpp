// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QFileDialog>

#include "libqt_common.h"
#include "qt_common/abstract/frontend.h"
#include "qt_common/abstract/progress.h"
#include "qt_common/qt_common.h"
#include "yuzu/util/qml_message_box.h"
#include "yuzu/util/qml_progress_dialog.h"

namespace QtCommon::Frontend {

namespace {

QmlMessageBox::Icon ToQmlIcon(Icon icon) {
    switch (icon) {
    case Icon::Information:
        return QmlMessageBox::Icon::Information;
    case Icon::Warning:
        return QmlMessageBox::Icon::Warning;
    case Icon::Critical:
        return QmlMessageBox::Icon::Critical;
    case Icon::Question:
        return QmlMessageBox::Icon::Question;
    case Icon::NoIcon:
        break;
    }
    return QmlMessageBox::Icon::None;
}

}

StandardButton ShowMessage(Icon icon, const QString& title, const QString& text,
                           StandardButtons buttons, QObject* parent) {
    QmlMessageBox box{qobject_cast<QWidget*>(parent), ToQmlIcon(icon), title, text,
                      QmlMessageBox::StandardButtons::fromInt(buttons.toInt())};
    return StandardButton(box.StandardButtonOf(box.Exec()));
}

QmlFrontendProgressDialog::QmlFrontendProgressDialog(const QString& labelText,
                                                     const QString& cancelButtonText, int minimum,
                                                     int maximum, QWidget* parent,
                                                     Qt::WindowFlags f)
    : QtProgressDialog(labelText, cancelButtonText, minimum, maximum, parent, f),
      m_dialog(
          new QmlProgressDialog(parent, QString{}, labelText, cancelButtonText, minimum, maximum)) {
    if (f != Qt::WindowFlags{}) {
        m_dialog->setWindowFlags(!(f & Qt::WindowType_Mask) ? f | Qt::Dialog : f);
    }
    m_dialog->SetAutoClose(false);
    m_dialog->SetAutoReset(false);
    m_dialog->SetMinimumDuration(100);
    m_dialog->setWindowModality(Qt::WindowModal);
}

bool QmlFrontendProgressDialog::wasCanceled() const {
    return m_dialog->WasCanceled();
}

void QmlFrontendProgressDialog::setWindowModality(Qt::WindowModality modality) {
    m_dialog->setWindowModality(modality);
}

void QmlFrontendProgressDialog::setMinimumDuration(int durationMs) {
    m_dialog->SetMinimumDuration(durationMs);
}

void QmlFrontendProgressDialog::setAutoClose(bool autoClose) {
    m_dialog->SetAutoClose(autoClose);
}

void QmlFrontendProgressDialog::setAutoReset(bool autoReset) {
    m_dialog->SetAutoReset(autoReset);
}

void QmlFrontendProgressDialog::setTitle(QString title) {
    m_dialog->setWindowTitle(title);
}

void QmlFrontendProgressDialog::setLabelText(QString text) {
    m_dialog->SetLabel(text);
}

void QmlFrontendProgressDialog::setMinimum(int min) {
    m_dialog->SetMinimum(min);
}

void QmlFrontendProgressDialog::setMaximum(int max) {
    m_dialog->SetMaximum(max);
}

void QmlFrontendProgressDialog::setValue(int value) {
    m_dialog->SetValue(value);
}

bool QmlFrontendProgressDialog::close() {
    m_dialog->close();
    return true;
}

void QmlFrontendProgressDialog::show() {
    m_dialog->show();
}

std::unique_ptr<QtProgressDialog> newProgressDialog(const QString& labelText,
                                                    const QString& cancelButtonText, int minimum,
                                                    int maximum, Qt::WindowFlags f,
                                                    QWidget* parent) {
    return std::make_unique<QmlFrontendProgressDialog>(
        labelText, cancelButtonText, minimum, maximum, parent ? parent : (QWidget*)rootObject, f);
}

QtProgressDialog* newProgressDialogPtr(const QString& labelText, const QString& cancelButtonText,
                                       int minimum, int maximum, Qt::WindowFlags f,
                                       QWidget* parent) {
    return new QmlFrontendProgressDialog(labelText, cancelButtonText, minimum, maximum,
                                         parent ? parent : (QWidget*)rootObject, f);
}

int Choice(const QString& title, const QString& caption, const QStringList& options) {
    QmlMessageBox box{rootObject, QmlMessageBox::Icon::None, title, caption};
    for (const QString& opt : options) {
        box.AddButton(opt, QmlMessageBox::Role::Accept);
    }
    box.AddButton(QmlMessageBox::Cancel);

    const int clicked = box.Exec();
    const QStringList texts = box.ButtonTexts();
    if (clicked < 0 || clicked >= texts.size()) {
        return -1;
    }
    return options.indexOf(texts[clicked]);
}

const QString GetTextInput(const QString& title, const QString& caption,
                           const QString& defaultText) {
    return QmlMessageBox::GetText(rootObject, title, caption, defaultText).value_or(QString{});
}

}
