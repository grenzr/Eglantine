// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <mutex>

#include <QHash>
#include <QImage>
#include <QQuickImageProvider>
#include <QString>

class ImageStoreProvider final : public QQuickImageProvider {
public:
    ImageStoreProvider();

    void Set(const QString& name, const QImage& image);
    void Clear();

    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override;

private:
    std::mutex mutex;
    QHash<QString, QImage> images;
};
