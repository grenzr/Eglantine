// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/checklist_dialog.h"

#include <QUrl>
#include <QVariantMap>

ChecklistDialog::ChecklistDialog(QWidget* parent, const QString& title, const QString& prompt,
                                 const QStringList& labels, bool checked,
                                 const QString& accept_text_, QSize size)
    : QmlDialog(parent), prompt_text{prompt}, accept_text{accept_text_}, item_labels{labels},
      checked_state(labels.size(), checked) {
    setObjectName(QStringLiteral("checklistDialog"));
    setWindowTitle(title);
    if (accept_text.isEmpty()) {
        accept_text = tr("OK");
    }
    LoadQml(QUrl{QStringLiteral("qrc:/qml/Checklist.qml")});
    if (size.isValid()) {
        resize(size.expandedTo(this->size()));
    }
}

ChecklistDialog::~ChecklistDialog() = default;

QVariantList ChecklistDialog::items() const {
    QVariantList list;
    for (qsizetype i = 0; i < item_labels.size(); ++i) {
        list.append(QVariantMap{{QStringLiteral("text"), item_labels[i]},
                                {QStringLiteral("checked"), checked_state[i]}});
    }
    return list;
}

void ChecklistDialog::setChecked(int index, bool checked) {
    if (index < 0 || index >= checked_state.size()) {
        return;
    }
    checked_state[index] = checked;
}
