// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/util/icon_choice_dialog.h"

#include <QImage>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QUrl>
#include <QVariantMap>

#include "yuzu/util/image_store_provider.h"

IconChoiceDialog::IconChoiceDialog(QWidget* parent, const QString& title, const QString& prompt,
                                   bool hero_, const std::vector<std::vector<u8>>& images)
    : QmlDialog(parent), prompt_text{prompt}, hero{hero_} {
    setObjectName(QStringLiteral("iconChoiceDialog"));
    setWindowTitle(title);
    auto* store = new ImageStoreProvider;
    for (std::size_t i = 0; i < images.size(); ++i) {
        QImage image;
        if (image.loadFromData(images[i].data(), static_cast<int>(images[i].size()))) {
            store->Set(QString::number(sources.size()), image);
            sources.push_back(static_cast<int>(i));
        }
    }
    View()->engine()->addImageProvider(QStringLiteral("iconchoice"), store);
    if (!sources.empty()) {
        current = 0;
    }
    LoadQml(QUrl{QStringLiteral("qrc:/qml/IconChoice.qml")});
    resize(hero ? 720 : 520, 420);
}

IconChoiceDialog::~IconChoiceDialog() = default;

int IconChoiceDialog::Choose(QWidget* parent, const QString& title, const QString& prompt,
                             bool hero, const std::vector<std::vector<u8>>& images) {
    IconChoiceDialog dialog{parent, title, prompt, hero, images};
    if (dialog.Count() == 0) {
        return -1;
    }
    if (dialog.exec() != QDialog::Accepted) {
        return -1;
    }
    return dialog.Selected();
}

int IconChoiceDialog::Selected() const {
    if (current < 0 || current >= Count()) {
        return -1;
    }
    return sources[static_cast<std::size_t>(current)];
}

QVariantList IconChoiceDialog::choices() const {
    QVariantList list;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        QVariantMap entry;
        entry.insert(QStringLiteral("source"),
                     QStringLiteral("image://iconchoice/%1").arg(static_cast<int>(i)));
        entry.insert(QStringLiteral("label"), hero ? QString{} : QString::number(sources[i] + 1));
        list.push_back(entry);
    }
    return list;
}

void IconChoiceDialog::setCurrentIndex(int index) {
    if (index < 0 || index >= Count() || index == current) {
        return;
    }
    current = index;
    emit currentIndexChanged();
}
