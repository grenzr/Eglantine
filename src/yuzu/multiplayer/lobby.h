// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <QFutureWatcher>
#include <QHash>
#include <QImage>
#include <QString>
#include "common/announce_multiplayer_room.h"
#include "network/announce_multiplayer_session.h"
#include "network/network.h"
#include "yuzu/multiplayer/lobby_model.h"
#include "yuzu/multiplayer/validation.h"
#include "yuzu/util/qml_dialog.h"

class QStandardItemModel;
class QValidator;

namespace Core {
class System;
}

class Lobby : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString nickname READ nickname WRITE setNickname NOTIFY nicknameChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY filtersChanged)
    Q_PROPERTY(bool gamesOwned READ gamesOwned WRITE setGamesOwned NOTIFY filtersChanged)
    Q_PROPERTY(bool hideEmpty READ hideEmpty WRITE setHideEmpty NOTIFY filtersChanged)
    Q_PROPERTY(bool hideFull READ hideFull WRITE setHideFull NOTIFY filtersChanged)
    Q_PROPERTY(bool refreshing READ refreshing NOTIFY refreshingChanged)
    Q_PROPERTY(bool refreshedOnce READ refreshedOnce NOTIFY refreshingChanged)
    Q_PROPERTY(LobbyRoomModel* rooms READ rooms CONSTANT)
    Q_PROPERTY(QValidator* nicknameValidator READ nicknameValidator CONSTANT)

public:
    explicit Lobby(QWidget* parent, QStandardItemModel* list,
                   std::shared_ptr<Core::AnnounceMultiplayerSession> session,
                   Core::System& system_);
    ~Lobby() override;

    void UpdateGameList(QStandardItemModel* list);
    void RetranslateUi();

    [[nodiscard]] QString nickname() const {
        return nickname_;
    }
    [[nodiscard]] QString search() const {
        return search_;
    }
    [[nodiscard]] bool gamesOwned() const {
        return games_owned;
    }
    [[nodiscard]] bool hideEmpty() const {
        return hide_empty;
    }
    [[nodiscard]] bool hideFull() const {
        return hide_full;
    }
    [[nodiscard]] bool refreshing() const {
        return refreshing_;
    }
    [[nodiscard]] bool refreshedOnce() const {
        return refreshed_once;
    }
    [[nodiscard]] LobbyRoomModel* rooms() {
        return &model;
    }
    [[nodiscard]] QValidator* nicknameValidator() {
        return validation.GetNickname();
    }

    void setNickname(const QString& value);
    void setSearch(const QString& value);
    void setGamesOwned(bool value);
    void setHideEmpty(bool value);
    void setHideFull(bool value);

    Q_INVOKABLE void joinRoom(int row);

public slots:
    void RefreshLobby();

private slots:
    void OnRefreshLobby();

signals:
    void StateChanged(const Network::RoomMember::State&);
    void SaveConfig();
    void RequestProfileConfiguration();
    void nicknameChanged();
    void filtersChanged();
    void refreshingChanged();
    void focusNickname();

private:
    void SetRefreshing(bool value);

    LobbyRoomModel model;
    QHash<u64, QImage> game_icons;
    QFutureWatcher<AnnounceMultiplayerRoom::RoomList> room_list_watcher;
    std::weak_ptr<Core::AnnounceMultiplayerSession> announce_multiplayer_session;
    QFutureWatcher<void>* watcher;
    Validation validation;
    Core::System& system;
    QString nickname_;
    QString search_;
    bool games_owned{};
    bool hide_empty{};
    bool hide_full{};
    bool refreshing_{};
    bool refreshed_once{};
};
