// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <vector>
#include <QString>
#include <QVariantList>
#include "yuzu/multiplayer/multiplayer_common.h"
#include "yuzu/multiplayer/validation.h"
#include "yuzu/util/qml_dialog.h"

class MultiplayerState;
class QStandardItemModel;
class QValidator;

namespace Core {
class System;
class AnnounceMultiplayerSession;
}

namespace Network::VerifyUser {
class Backend;
};

class HostRoomWindow : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString roomName READ roomName WRITE setRoomName NOTIFY fieldsChanged)
    Q_PROPERTY(QString username READ username WRITE setUsername NOTIFY fieldsChanged)
    Q_PROPERTY(QString password READ password WRITE setPassword NOTIFY fieldsChanged)
    Q_PROPERTY(QString port READ port WRITE setPort NOTIFY fieldsChanged)
    Q_PROPERTY(QString description READ description WRITE setDescription NOTIFY fieldsChanged)
    Q_PROPERTY(int maxPlayers READ maxPlayers WRITE setMaxPlayers NOTIFY fieldsChanged)
    Q_PROPERTY(int hostType READ hostType WRITE setHostType NOTIFY fieldsChanged)
    Q_PROPERTY(bool loadBanList READ loadBanList WRITE setLoadBanList NOTIFY fieldsChanged)
    Q_PROPERTY(int gameIndex READ gameIndex WRITE setGameIndex NOTIFY fieldsChanged)
    Q_PROPERTY(QVariantList gameOptions READ gameOptions NOTIFY gamesChanged)
    Q_PROPERTY(bool hosting READ hosting NOTIFY hostingChanged)
    Q_PROPERTY(int defaultPort READ defaultPort CONSTANT)
    Q_PROPERTY(QValidator* roomNameValidator READ roomNameValidator CONSTANT)
    Q_PROPERTY(QValidator* nicknameValidator READ nicknameValidator CONSTANT)
    Q_PROPERTY(QValidator* portValidator READ portValidator CONSTANT)

public:
    static constexpr int MinPlayers = 2;
    static constexpr int MaxPlayers = 16;

    explicit HostRoomWindow(QWidget* parent, MultiplayerState& state, QStandardItemModel* list,
                            std::shared_ptr<Core::AnnounceMultiplayerSession> session,
                            Core::System& system_);
    ~HostRoomWindow() override;

    void UpdateGameList(QStandardItemModel* list);
    void RetranslateUi();

    [[nodiscard]] QString roomName() const {
        return room_name;
    }
    [[nodiscard]] QString username() const {
        return username_;
    }
    [[nodiscard]] QString password() const {
        return password_;
    }
    [[nodiscard]] QString port() const {
        return port_;
    }
    [[nodiscard]] QString description() const {
        return description_;
    }
    [[nodiscard]] int maxPlayers() const {
        return max_players;
    }
    [[nodiscard]] int hostType() const {
        return host_type;
    }
    [[nodiscard]] bool loadBanList() const {
        return load_ban_list;
    }
    [[nodiscard]] int gameIndex() const {
        return game_index;
    }
    [[nodiscard]] QVariantList gameOptions() const;
    [[nodiscard]] bool hosting() const {
        return hosting_;
    }
    [[nodiscard]] int defaultPort() const;
    [[nodiscard]] QValidator* roomNameValidator() {
        return validation.GetRoomName();
    }
    [[nodiscard]] QValidator* nicknameValidator() {
        return validation.GetNickname();
    }
    [[nodiscard]] QValidator* portValidator() {
        return validation.GetPort();
    }

    void setRoomName(const QString& value);
    void setUsername(const QString& value);
    void setPassword(const QString& value);
    void setPort(const QString& value);
    void setDescription(const QString& value);
    void setMaxPlayers(int value);
    void setHostType(int value);
    void setLoadBanList(bool value);
    void setGameIndex(int value);

    Q_INVOKABLE void portEdited(const QString& value);
    Q_INVOKABLE void host();

signals:
    void SaveConfig();
    void RequestProfileConfiguration();
    void fieldsChanged();
    void gamesChanged();
    void hostingChanged();
    void focusUsername();

private:
    void SetHosting(bool value);
    std::unique_ptr<Network::VerifyUser::Backend> CreateVerifyBackend(bool use_validation) const;

    MultiplayerState& state;
    std::weak_ptr<Core::AnnounceMultiplayerSession> announce_multiplayer_session;
    std::vector<MultiplayerGame> games;
    Validation validation;
    Core::System& system;
    QString room_name;
    QString username_;
    QString password_;
    QString port_;
    QString description_;
    int max_players{8};
    int host_type{};
    int game_index{-1};
    bool load_ban_list{true};
    bool port_modified{};
    bool hosting_{};
};
