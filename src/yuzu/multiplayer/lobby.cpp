// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <optional>
#include <string>
#include <utility>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QSet>
#include <QUrl>
#include <QtConcurrentRun>
#include "common/logging.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/internal_network/network_interface.h"
#include "network/network.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/multiplayer/lobby.h"
#include "yuzu/multiplayer/message.h"
#include "yuzu/multiplayer/multiplayer_common.h"
#include "yuzu/multiplayer/validation.h"
#include "yuzu/util/qml_message_box.h"
#ifdef ENABLE_WEB_SERVICE
#include "web_service/web_backend.h"
#endif

Lobby::Lobby(QWidget* parent, QStandardItemModel* list,
             std::shared_ptr<Core::AnnounceMultiplayerSession> session, Core::System& system_)
    : QmlDialog(parent), announce_multiplayer_session(session),
      watcher{new QFutureWatcher<void>(this)}, system{system_} {
    setObjectName(QStringLiteral("Lobby"));
    setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint |
                   Qt::WindowSystemMenuHint);
    setWindowTitle(tr("Public Room Browser"));

    UpdateGameList(list);

    nickname_ = QString::fromStdString(UISettings::values.multiplayer_nickname.GetValue());
    const QString stored_nickname = nickname_.trimmed();
    if (stored_nickname.isEmpty() || NetworkMessage::IsShippedDefaultNickname(stored_nickname)) {
        const std::string profile_name = NetworkMessage::GetProfileUsername(system);
        if (!Settings::values.eden_username.GetValue().empty()) {
            nickname_ = QString::fromStdString(Settings::values.eden_username.GetValue());
        } else if (!profile_name.empty()) {
            nickname_ = QString::fromStdString(profile_name);
        }
    }

    connect(&room_list_watcher, &QFutureWatcher<AnnounceMultiplayerRoom::RoomList>::finished, this,
            &Lobby::OnRefreshLobby);

    setSearch(QString::fromStdString(UISettings::values.multiplayer_filter_text.GetValue()));
    setGamesOwned(UISettings::values.multiplayer_filter_games_owned.GetValue());
    setHideEmpty(UISettings::values.multiplayer_filter_hide_empty.GetValue());
    setHideFull(UISettings::values.multiplayer_filter_hide_full.GetValue());

    MultiplayerImages::Install(View()->engine());
    Expose(QStringLiteral("lobby"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/Lobby.qml")});
}

Lobby::~Lobby() = default;

void Lobby::UpdateGameList(QStandardItemModel* list) {
    game_icons.clear();
    QSet<u64> owned;
    for (const auto& game : CollectMultiplayerGames(list)) {
        if (game.program_id == 0) {
            continue;
        }
        owned.insert(game.program_id);
        if (!game.icon.isNull()) {
            game_icons.insert(game.program_id, game.icon);
        }
    }
    model.SetOwnedGames(std::move(owned));
    model.Sort(LobbyRoomModel::GameName, true);
}

void Lobby::RetranslateUi() {
    setWindowTitle(tr("Public Room Browser"));
    View()->engine()->retranslate();
}

void Lobby::setNickname(const QString& value) {
    if (nickname_ != value) {
        nickname_ = value;
        emit nicknameChanged();
    }
}

void Lobby::setSearch(const QString& value) {
    if (search_ != value) {
        search_ = value;
        model.SetFilterSearch(value);
        emit filtersChanged();
    }
}

void Lobby::setGamesOwned(bool value) {
    if (games_owned != value) {
        games_owned = value;
        model.SetFilterOwned(value);
        emit filtersChanged();
    }
}

void Lobby::setHideEmpty(bool value) {
    if (hide_empty != value) {
        hide_empty = value;
        model.SetFilterEmpty(value);
        emit filtersChanged();
    }
}

void Lobby::setHideFull(bool value) {
    if (hide_full != value) {
        hide_full = value;
        model.SetFilterFull(value);
        emit filtersChanged();
    }
}

void Lobby::SetRefreshing(bool value) {
    if (refreshing_ != value) {
        refreshing_ = value;
        emit refreshingChanged();
    }
}

void Lobby::joinRoom(int row) {
    const LobbyRoomEntry* selected = model.RoomAt(row);
    if (selected == nullptr) {
        return;
    }
    const LobbyRoomEntry room = *selected;

    if (!Network::GetSelectedNetworkInterface()) {
        LOG_INFO(WebService, "Automatically selected network interface for room network.");
        Network::SelectFirstNetworkInterface();
    }

    if (!Network::GetSelectedNetworkInterface()) {
        NetworkMessage::ErrorManager::ShowError(
            NetworkMessage::ErrorManager::NO_INTERFACE_SELECTED);
        return;
    }

    if (system.IsPoweredOn()) {
        if (!NetworkMessage::WarnGameRunning()) {
            return;
        }
    }

    if (const auto member = Network::GetRoomMember().lock()) {
        if (member->GetState() == Network::RoomMember::State::Joining) {
            return;
        } else if (member->IsConnected()) {
            if (!NetworkMessage::WarnDisconnect()) {
                return;
            }
        }
    }
    if (!Validation::Accepts(validation.GetNickname(), nickname_)) {
        NetworkMessage::ErrorManager::ShowError(NetworkMessage::ErrorManager::USERNAME_NOT_VALID);
        return;
    }

    QString confirmed_nickname = nickname_;
    const bool confirmed = NetworkMessage::ConfirmDisplayName(
        this, system, confirmed_nickname, [this] { emit RequestProfileConfiguration(); },
        [this] { emit focusNickname(); });
    setNickname(confirmed_nickname);
    if (!confirmed) {
        return;
    }

    std::string password;
    if (room.has_password) {
        const std::optional<QString> entered =
            QmlMessageBox::GetPassword(this, tr("Password Required to Join"), tr("Password:"));
        if (!entered.has_value() || entered->isEmpty()) {
            return;
        }
        password = entered->toStdString();
    }

    const std::string nickname = nickname_.toStdString();
    const std::string ip = room.ip.toStdString();
    const int port = room.port;
    const std::string verify_uid = room.verify_uid.toStdString();

    QFuture<void> f = QtConcurrent::run([nickname, ip, port, password, verify_uid] {
        std::string token;
#ifdef ENABLE_WEB_SERVICE
        if (!Settings::values.eden_username.GetValue().empty() &&
            !Settings::values.eden_token.GetValue().empty()) {
            WebService::Client client(Settings::values.web_api_url.GetValue(),
                                      Settings::values.eden_username.GetValue(),
                                      Settings::values.eden_token.GetValue());
            token = client.GetExternalJWT(verify_uid).returned_data;
            if (token.empty()) {
                LOG_ERROR(WebService, "Could not get external JWT, verification may fail");
            } else {
                LOG_INFO(WebService, "Successfully requested external JWT: size={}", token.size());
            }
        }
#endif
        if (auto room_member = Network::GetRoomMember().lock()) {
            room_member->Join(nickname, ip.c_str(), static_cast<u16>(port), 0,
                              Network::NoPreferredIP, password, token);
        }
    });
    watcher->setFuture(f);

    UISettings::values.multiplayer_nickname = nickname;
    UISettings::values.multiplayer_filter_text = search_.toStdString();
    UISettings::values.multiplayer_filter_games_owned = games_owned;
    UISettings::values.multiplayer_filter_hide_empty = hide_empty;
    UISettings::values.multiplayer_filter_hide_full = hide_full;
    UISettings::values.multiplayer_ip = ip;
    UISettings::values.multiplayer_port = room.port;
    emit SaveConfig();
}

void Lobby::RefreshLobby() {
    if (auto session = announce_multiplayer_session.lock()) {
        model.Clear();
        SetRefreshing(true);
        room_list_watcher.setFuture(
            QtConcurrent::run([session]() { return session->GetRoomList(); }));
    }
}

void Lobby::OnRefreshLobby() {
    model.SetRooms(LobbyRoomModel::FromRoomList(room_list_watcher.result(), game_icons));
    model.Sort(LobbyRoomModel::GameName, true);
    refreshed_once = true;
    SetRefreshing(false);
    emit refreshingChanged();
}
