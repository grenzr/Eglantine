// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/util/theme_icon_provider.h"

#include <QGuiApplication>
#include <QPalette>
#include <QPixmap>
#include <QUrl>
#include <QUrlQuery>
#include <QWidget>

#include "qt_common/icons.h"

ThemeIconProvider::ThemeIconProvider(QWidget* window)
    : QQuickImageProvider{QQuickImageProvider::Image}, window_{window} {}

QImage ThemeIconProvider::requestImage(const QString& id, QSize* size, const QSize& requested) {
    const QString name = id.section(QLatin1Char('?'), 0, 0);
    const QUrlQuery query{id.section(QLatin1Char('?'), 1)};
    const int pixels = requested.isValid() && requested.width() > 0 ? requested.width() : 16;
    QPixmap pixmap;
    if (name == QStringLiteral("window-icon")) {
        pixmap = window_->windowIcon().pixmap(QSize{pixels, pixels});
    } else {
        QColor color{query.queryItemValue(QStringLiteral("color"), QUrl::FullyDecoded)};
        if (!color.isValid()) {
            color = QGuiApplication::palette().color(QPalette::Text);
        }
        pixmap = QtCommon::Icons::Pixmap(name, pixels, color);
    }
    if (size != nullptr) {
        *size = pixmap.size();
    }
    return pixmap.toImage();
}
