// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/util/image_store_provider.h"

ImageStoreProvider::ImageStoreProvider() : QQuickImageProvider{QQuickImageProvider::Image} {}

void ImageStoreProvider::Set(const QString& name, const QImage& image) {
    std::scoped_lock lock{mutex};
    images.insert(name, image);
}

void ImageStoreProvider::Clear() {
    std::scoped_lock lock{mutex};
    images.clear();
}

QImage ImageStoreProvider::requestImage(const QString& id, QSize* size, const QSize& requested) {
    QImage image;
    {
        std::scoped_lock lock{mutex};
        image = images.value(id.section(QLatin1Char('?'), 0, 0));
    }
    if (!image.isNull() && requested.isValid() && requested.width() > 0 &&
        requested.height() > 0) {
        image = image.scaled(requested, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (size != nullptr) {
        *size = image.size();
    }
    return image;
}
