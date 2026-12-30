// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2015 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/util/util.h"

#include <QCoreApplication>
#include <QDirIterator>
#include <QLocale>
#include <QSet>

#include "common/fs/path_util.h"

QStringList GetLanguageSearchDirectories() {
    const QString user_lang_dir =
        QString::fromStdString(Common::FS::GetEdenPathString(Common::FS::EdenPath::ConfigDir)) +
        QStringLiteral("/languages");
    const QString exe_lang_dir =
        QCoreApplication::applicationDirPath() + QStringLiteral("/languages");

    return {
        user_lang_dir,
        exe_lang_dir,
        QStringLiteral(":/languages"),
    };
}

QList<UiLanguage> AvailableLanguages(const QString& system, const QString& english) {
    QList<UiLanguage> languages{{system, {}}, {english, QStringLiteral("en")}};
    QSet<QString> seen_locales;
    seen_locales.insert(QStringLiteral("en"));

    for (const auto& dir_path : GetLanguageSearchDirectories()) {
        if (!dir_path.startsWith(QLatin1Char{':'}) && !QDir(dir_path).exists()) {
            continue;
        }
        QDirIterator it(dir_path, {QStringLiteral("*.qm")}, QDir::Files);
        while (it.hasNext()) {
            it.next();
            const QString locale = it.fileInfo().completeBaseName();
            if (seen_locales.contains(locale)) {
                continue;
            }
            const QLocale loc(locale);
            if (loc.language() == QLocale::C) {
                continue;
            }
            seen_locales.insert(locale);
            const QString lang = QLocale::languageToString(loc.language());
            const QString country = QLocale::territoryToString(loc.territory());
            languages.push_back({QStringLiteral("%1 (%2)").arg(lang, country), locale});
        }
    }

    return languages;
}
