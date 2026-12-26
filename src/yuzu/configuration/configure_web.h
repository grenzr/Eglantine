// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QRandomGenerator>

#include <QString>
#include "yuzu/configuration/qml_tab.h"

class ConfigureWeb : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QString username READ username WRITE setUsername NOTIFY usernameChanged)
    Q_PROPERTY(QString token READ token WRITE setToken NOTIFY tokenChanged)
    Q_PROPERTY(QString steamgriddbKey READ steamgriddbKey WRITE setSteamgriddbKey NOTIFY steamgriddbKeyChanged)
    Q_PROPERTY(bool discordPresence READ discordPresence WRITE setDiscordPresence NOTIFY discordPresenceChanged)
    Q_PROPERTY(bool usernameValid READ usernameValid NOTIFY validationChanged)
    Q_PROPERTY(bool tokenValid READ tokenValid NOTIFY validationChanged)
    Q_PROPERTY(bool webConfigEnabled READ webConfigEnabled NOTIFY webConfigEnabledChanged)
    Q_PROPERTY(bool discordAvailable READ discordAvailable CONSTANT)

public:
    explicit ConfigureWeb(QWidget* parent = nullptr);
    ~ConfigureWeb() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    void SetWebServiceConfigEnabled(bool enabled);

    [[nodiscard]] QString username() const {
        return username_;
    }
    void setUsername(const QString& username);
    [[nodiscard]] QString token() const {
        return token_;
    }
    void setToken(const QString& token);
    [[nodiscard]] QString steamgriddbKey() const {
        return steamgriddb_key_;
    }
    void setSteamgriddbKey(const QString& key);
    [[nodiscard]] bool discordPresence() const {
        return discord_presence_;
    }
    void setDiscordPresence(bool enabled);
    [[nodiscard]] bool usernameValid() const {
        return username_valid_;
    }
    [[nodiscard]] bool tokenValid() const {
        return token_valid_;
    }
    [[nodiscard]] bool webConfigEnabled() const {
        return web_config_enabled_;
    }
    [[nodiscard]] bool discordAvailable() const;

    Q_INVOKABLE void generateToken();

signals:
    void usernameChanged();
    void tokenChanged();
    void steamgriddbKeyChanged();
    void discordPresenceChanged();
    void validationChanged();
    void webConfigEnabledChanged();

private:
    void VerifyLogin();

    QString username_;
    QString token_;
    QString steamgriddb_key_;
    bool discord_presence_{};
    bool username_valid_{};
    bool token_valid_{};
    bool web_config_enabled_{true};
    QRandomGenerator* m_rng;
};
