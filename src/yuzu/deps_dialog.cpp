// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <QUrl>
#include <QVariantMap>
#include "dep_hashes.h"
#include "yuzu/deps_dialog.h"

DepsDialog::DepsDialog(QWidget* parent) : QmlDialog(parent) {
    setObjectName(QStringLiteral("depsDialog"));
    setWindowTitle(tr("Eglantine Dependencies"));

    for (std::size_t i = 0; i < Common::dep_names.size(); ++i) {
        dependencies_.push_back(QVariantMap{
            {QStringLiteral("name"), QString::fromUtf8(Common::dep_names[i])},
            {QStringLiteral("version"), QString::fromUtf8(Common::dep_hashes[i])},
            {QStringLiteral("url"), QString::fromUtf8(Common::dep_urls[i])},
        });
    }

    Expose(QStringLiteral("deps"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/Dependencies.qml")});
}

DepsDialog::~DepsDialog() = default;
