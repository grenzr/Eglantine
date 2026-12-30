// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <vector>

#include <QImage>
#include <QString>
#include <QVariant>

#include "common/common_types.h"

class QQmlEngine;
class QStandardItemModel;

namespace MultiplayerImages {

[[nodiscard]] QString Source(const QString& key, const QImage& image);
[[nodiscard]] QImage FromVariant(const QVariant& value);
void Install(QQmlEngine* engine);

}

struct MultiplayerGame {
    QString title;
    QString display_name;
    u64 program_id{};
    QImage icon;
};

[[nodiscard]] std::vector<MultiplayerGame> CollectMultiplayerGames(QStandardItemModel* list);
