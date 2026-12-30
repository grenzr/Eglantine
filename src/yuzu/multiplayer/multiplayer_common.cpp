// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/multiplayer/multiplayer_common.h"

#include <string>
#include <utility>

#include <QHash>
#include <QIcon>
#include <QPixmap>
#include <QStandardItemModel>
#include <QMutex>
#include <QMutexLocker>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QUrl>

#include "common/string_util.h"
#include "qt_common/game_list/game_list_p.h"

namespace {

QMutex image_mutex;

QHash<QString, QImage>& Registry() {
    static QHash<QString, QImage> registry;
    return registry;
}

class MultiplayerImageProvider final : public QQuickImageProvider {
public:
    MultiplayerImageProvider() : QQuickImageProvider{QQuickImageProvider::Image} {}

    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override {
        QImage image;
        {
            QMutexLocker lock{&image_mutex};
            image = Registry().value(QUrl::fromPercentEncoding(
                id.section(QLatin1Char('?'), 0, 0).toUtf8()));
        }
        if (!image.isNull() && requested.isValid() && !requested.isEmpty()) {
            image = image.scaled(requested, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        if (size != nullptr) {
            *size = image.size();
        }
        return image;
    }
};

}

namespace MultiplayerImages {

QString Source(const QString& key, const QImage& image) {
    if (image.isNull()) {
        return {};
    }
    {
        QMutexLocker lock{&image_mutex};
        Registry().insert(key, image);
    }
    return QStringLiteral("image://multiplayer/%1?%2")
        .arg(QString::fromLatin1(QUrl::toPercentEncoding(key)))
        .arg(image.cacheKey());
}

QImage FromVariant(const QVariant& value) {
    switch (value.typeId()) {
    case QMetaType::QImage:
        return value.value<QImage>();
    case QMetaType::QPixmap:
        return value.value<QPixmap>().toImage();
    case QMetaType::QIcon:
        return value.value<QIcon>().pixmap(64, 64).toImage();
    default:
        return {};
    }
}

void Install(QQmlEngine* engine) {
    engine->addImageProvider(QStringLiteral("multiplayer"), new MultiplayerImageProvider);
}

}

std::vector<MultiplayerGame> CollectMultiplayerGames(QStandardItemModel* list) {
    std::vector<MultiplayerGame> games;
    if (list == nullptr) {
        return games;
    }
    for (int i = 0; i < list->rowCount(); ++i) {
        const QStandardItem* parent = list->item(i, 0);
        if (parent == nullptr) {
            continue;
        }
        for (int j = 0; j < parent->rowCount(); ++j) {
            const QStandardItem* child = parent->child(j);
            if (child == nullptr) {
                continue;
            }
            MultiplayerGame game;
            game.title = child->data(GameListItemPath::TitleRole).toString();
            game.display_name = game.title;
            if (game.display_name.isEmpty()) {
                std::string filename;
                Common::SplitPath(
                    child->data(GameListItemPath::FullPathRole).toString().toStdString(), nullptr,
                    &filename, nullptr);
                game.display_name = QString::fromStdString(filename);
            }
            game.program_id = child->data(GameListItemPath::ProgramIdRole).toULongLong();
            game.icon = MultiplayerImages::FromVariant(child->data(Qt::DecorationRole));
            games.push_back(std::move(game));
        }
    }
    return games;
}
