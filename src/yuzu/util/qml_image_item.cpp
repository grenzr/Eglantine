// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <mutex>

#include <QPainter>
#include <QQmlEngine>

#include "yuzu/configuration/configure_input_player_widget.h"
#include "yuzu/util/qml_image_item.h"

QmlImageItem::QmlImageItem(QQuickItem* parent) : QQuickPaintedItem(parent) {}

QmlImageItem::~QmlImageItem() = default;

void QmlImageItem::setImage(const QImage& value) {
    image_ = value;
    emit imageChanged();
    update();
}

void QmlImageItem::paint(QPainter* painter) {
    if (image_.isNull()) {
        return;
    }
    painter->setRenderHint(QPainter::SmoothPixmapTransform, smooth());
    painter->drawImage(boundingRect(), image_);
}

namespace QmlItems {
void Register() {
    static std::once_flag once;
    std::call_once(once, [] {
        qmlRegisterType<QmlImageItem>("Eglantine.Items", 1, 0, "ImageItem");
        qmlRegisterType<PlayerControlPreview>("Eglantine.Items", 1, 0, "ControllerPreview");
    });
}
}
