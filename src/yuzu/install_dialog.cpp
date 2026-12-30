// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QFileInfo>
#include <QUrl>
#include <QVariantMap>
#include "yuzu/install_dialog.h"

InstallDialog::InstallDialog(QWidget* parent, const QStringList& files)
    : QmlDialog(parent), paths{files}, checked_state(files.size(), true) {
    setObjectName(QStringLiteral("installDialog"));
    setWindowTitle(tr("Install Files to NAND"));
    LoadQml(QUrl{QStringLiteral("qrc:/qml/InstallFiles.qml")});
}

InstallDialog::~InstallDialog() = default;

QVariantList InstallDialog::files() const {
    QVariantList list;
    list.reserve(paths.size());
    for (qsizetype i = 0; i < paths.size(); ++i) {
        list.append(QVariantMap{{QStringLiteral("name"), QFileInfo(paths[i]).fileName()},
                                {QStringLiteral("path"), paths[i]},
                                {QStringLiteral("checked"), checked_state[i]}});
    }
    return list;
}

void InstallDialog::setChecked(int index, bool checked) {
    if (index < 0 || index >= checked_state.size() || checked_state[index] == checked) {
        return;
    }
    checked_state[index] = checked;
}

QStringList InstallDialog::GetFiles() const {
    QStringList result;
    for (qsizetype i = 0; i < paths.size(); ++i) {
        if (checked_state[i]) {
            result.append(paths[i]);
        }
    }
    return result;
}

int InstallDialog::GetMinimumWidth() const {
    return width() - 24;
}
