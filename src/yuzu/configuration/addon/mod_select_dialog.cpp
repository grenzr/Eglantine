// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>

#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <QVariantMap>

#include "yuzu/configuration/addon/mod_select_dialog.h"

ModSelectDialog::ModSelectDialog(const QStringList& mods, QWidget* parent) : QmlDialog(parent) {
    setObjectName(QStringLiteral("modSelectDialog"));
    setWindowTitle(tr("Import Mods"));

    mods_.reserve(static_cast<size_t>(mods.size()));
    for (const QString& mod : mods) {
        mods_.push_back({QFileInfo(mod).fileName(), mod, true});
    }
    std::ranges::sort(mods_, [](const Mod& lhs, const Mod& rhs) {
        return QString::compare(lhs.name, rhs.name, Qt::CaseInsensitive) < 0;
    });

    connect(this, &QDialog::accepted, this, [this] { emit modsSelected(SelectedMods()); });

    Expose(QStringLiteral("modSelect"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ModSelect.qml")});
}

ModSelectDialog::~ModSelectDialog() = default;

QVariantList ModSelectDialog::mods() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(mods_.size()));
    for (const Mod& mod : mods_) {
        QVariantMap entry;
        entry.insert(QStringLiteral("name"), mod.name);
        entry.insert(QStringLiteral("path"), QDir::toNativeSeparators(mod.path));
        entry.insert(QStringLiteral("checked"), mod.checked);
        list.push_back(entry);
    }
    return list;
}

QStringList ModSelectDialog::SelectedMods() const {
    QStringList selected;
    for (const Mod& mod : mods_) {
        if (mod.checked) {
            selected.push_back(mod.path);
        }
    }
    return selected;
}

void ModSelectDialog::setChecked(int index, bool checked) {
    if (index < 0 || index >= static_cast<int>(mods_.size()) ||
        mods_[static_cast<size_t>(index)].checked == checked) {
        return;
    }
    mods_[static_cast<size_t>(index)].checked = checked;
    emit modsChanged();
}
