// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_web.h"

#include <QQuickWidget>
#include <QRegularExpression>
#include <QUrl>

#include "common/settings.h"
#include "qt_common/config/uisettings.h"

ConfigureWeb::ConfigureWeb(QWidget* parent)
    : QmlTab(nullptr, parent), m_rng{QRandomGenerator::system()} {
    setAccessibleName(tr("Web"));
    AddSearchItem(tr("Web Service Username"), tr("Eglantine Web Service"),
                  tr("Multiplayer lobby account username"));
    AddSearchItem(tr("Web Service Token"), tr("Eglantine Web Service"),
                  tr("Multiplayer lobby account token"));
    if (discordAvailable()) {
        AddSearchItem(tr("Show Current Game in your Discord Status"), tr("Discord Presence"),
                      tr("Discord Rich Presence"));
    }
    AddSearchItem(tr("SteamGridDB API Key"), tr("SteamGridDB"),
                  tr("API key used to fetch game banners and icons"));
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureWeb.qml")));
    SetConfiguration();
}

ConfigureWeb::~ConfigureWeb() = default;

void ConfigureWeb::SetConfiguration() {
    username_ = QString::fromStdString(Settings::values.eden_username.GetValue());
    token_ = QString::fromStdString(Settings::values.eden_token.GetValue());
    discord_presence_ = UISettings::values.enable_discord_presence.GetValue();
    steamgriddb_key_ =
        QString::fromStdString(UISettings::values.steamgriddb_api_key.GetValue());
    VerifyLogin();
    emit usernameChanged();
    emit tokenChanged();
    emit discordPresenceChanged();
    emit steamgriddbKeyChanged();
}

void ConfigureWeb::generateToken() {
    constexpr size_t length = 48;
    const QString set = QStringLiteral("abcdefghijklmnopqrstuvwxyz");
    QString result;
    result.reserve(length);
    for (size_t i = 0; i < length; ++i) {
        result.append(set.at(static_cast<qsizetype>(m_rng->bounded(set.length()))));
    }
    setToken(result);
}

void ConfigureWeb::ApplyConfiguration() {
    UISettings::values.enable_discord_presence = discord_presence_;
    Settings::values.eden_username = username_.toStdString();
    Settings::values.eden_token = token_.toStdString();
    UISettings::values.steamgriddb_api_key = steamgriddb_key_.trimmed().toStdString();
}

void ConfigureWeb::VerifyLogin() {
    const QRegularExpression user_regex(QStringLiteral("^.{4,20}$"));
    const QRegularExpression token_regex(QStringLiteral("^[a-z]{48}$"));
    const bool username_good = user_regex.match(username_).hasMatch();
    const bool token_good = token_regex.match(token_).hasMatch();
    if (username_valid_ != username_good || token_valid_ != token_good) {
        username_valid_ = username_good;
        token_valid_ = token_good;
        emit validationChanged();
    } else {
        username_valid_ = username_good;
        token_valid_ = token_good;
    }
}

void ConfigureWeb::setUsername(const QString& username) {
    if (username_ == username) {
        return;
    }
    username_ = username;
    emit usernameChanged();
    VerifyLogin();
}

void ConfigureWeb::setToken(const QString& token) {
    if (token_ == token) {
        return;
    }
    token_ = token;
    emit tokenChanged();
    VerifyLogin();
}

void ConfigureWeb::setSteamgriddbKey(const QString& key) {
    if (steamgriddb_key_ == key) {
        return;
    }
    steamgriddb_key_ = key;
    emit steamgriddbKeyChanged();
}

void ConfigureWeb::setDiscordPresence(bool enabled) {
    if (discord_presence_ == enabled) {
        return;
    }
    discord_presence_ = enabled;
    emit discordPresenceChanged();
}

void ConfigureWeb::SetWebServiceConfigEnabled(bool enabled) {
    if (web_config_enabled_ == enabled) {
        return;
    }
    web_config_enabled_ = enabled;
    emit webConfigEnabledChanged();
}

bool ConfigureWeb::discordAvailable() const {
#ifdef USE_DISCORD_PRESENCE
    return true;
#else
    return false;
#endif
}
