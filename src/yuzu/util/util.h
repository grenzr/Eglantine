// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2015 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QFont>
#include <QString>
#include <QStringList>
#include "common/uuid.h"

[[nodiscard]] QFont GetMonospaceFont();

struct UiLanguage {
    QString name;
    QString locale;
};

[[nodiscard]] QStringList GetLanguageSearchDirectories();
[[nodiscard]] QList<UiLanguage> AvailableLanguages(const QString& system, const QString& english);

const std::optional<Common::UUID> GetProfileID();

std::string GetProfileIDString();
