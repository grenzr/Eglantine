// SPDX-FileCopyrightText: 2018 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QCloseEvent>
#include <QUrl>
#include "yuzu/util/sequence_dialog/sequence_dialog.h"

namespace {

Qt::KeyboardModifiers TranslateModifiers(Qt::KeyboardModifiers state, const QString& text) {
    Qt::KeyboardModifiers result = state & (Qt::ShiftModifier | Qt::ControlModifier |
                                            Qt::AltModifier | Qt::MetaModifier);
    if ((state & Qt::ShiftModifier) && !text.isEmpty()) {
        const QChar character = text.at(0);
        if (!character.isLetterOrNumber() && !character.isSpace() && character.isPrint()) {
            result &= ~Qt::ShiftModifier;
        }
    }
    return result;
}

bool IsModifierKey(int key) {
    return key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Meta ||
           key == Qt::Key_Alt || key == Qt::Key_AltGr || key == Qt::Key_Super_L ||
           key == Qt::Key_Super_R || key == Qt::Key_Hyper_L || key == Qt::Key_Hyper_R ||
           key == Qt::Key_unknown || key == 0;
}

}

SequenceDialog::SequenceDialog(QWidget* parent) : QmlDialog(parent) {
    setObjectName(QStringLiteral("sequenceDialog"));
    setWindowTitle(tr("Enter a hotkey"));
    LoadQml(QUrl{QStringLiteral("qrc:/qml/SequenceDialog.qml")});
}

SequenceDialog::~SequenceDialog() = default;

QKeySequence SequenceDialog::GetSequence() const {
    if (sequence.isEmpty()) {
        return {};
    }
    return QKeySequence(sequence[0]);
}

QString SequenceDialog::sequenceText() const {
    return sequence.toString(QKeySequence::NativeText);
}

bool SequenceDialog::capture(int key, int modifiers, const QString& text) {
    if (IsModifierKey(key)) {
        return false;
    }
    const auto mods = TranslateModifiers(Qt::KeyboardModifiers(modifiers), text);
    sequence = QKeySequence(QKeyCombination(mods, static_cast<Qt::Key>(key)));
    emit sequenceChanged();
    return true;
}

bool SequenceDialog::focusNextPrevChild(bool) {
    return false;
}

void SequenceDialog::closeEvent(QCloseEvent*) {
    reject();
}
