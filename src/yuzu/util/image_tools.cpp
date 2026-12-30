// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/util/image_tools.h"

#include <QImageReader>
#include <QPainter>
#include <QPainterPath>

namespace ImageTools {

QString DroppedImagePath(const QVariant& urls) {
    for (const QVariant& entry : urls.toList()) {
        const QUrl url = entry.toUrl();
        if (url.isLocalFile() && !QImageReader(url.toLocalFile()).format().isEmpty()) {
            return url.toLocalFile();
        }
    }
    return {};
}

QImage RoundedImage(const QImage& source, int size, qreal corner_fraction) {
    if (source.isNull() || size <= 0) {
        return {};
    }
    QImage out(QSize(size, size), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    const qreal radius = size * corner_fraction;
    clip.addRoundedRect(QRectF(0, 0, size, size), radius, radius);
    painter.setClipPath(clip);
    painter.drawImage(QRectF(0, 0, size, size), source, QRectF(source.rect()));
    return out;
}

}
