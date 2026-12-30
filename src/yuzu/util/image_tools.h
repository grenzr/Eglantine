// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QImage>
#include <QList>
#include <QString>
#include <QUrl>
#include <QVariant>

namespace ImageTools {

[[nodiscard]] QString DroppedImagePath(const QVariant& urls);

[[nodiscard]] QImage RoundedImage(const QImage& source, int size, qreal corner_fraction);

}
