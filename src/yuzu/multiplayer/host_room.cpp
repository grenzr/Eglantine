// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <iterator>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QUrl>
#include <QVariantMap>
#include "common/logging.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/internal_network/network_interface.h"
#include "network/announce_multiplayer_session.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/multiplayer/host_room.h"
#include "yuzu/multiplayer/message.h"
#include "yuzu/multiplayer/state.h"
#include "yuzu/multiplayer/validation.h"
#include "yuzu/util/qml_message_box.h"
#ifdef ENABLE_WEB_SERVICE
#include "web_service/verify_user_jwt.h"
#endif

HostRoomWindow::HostRoomWindow(QWidget* parent, MultiplayerState& state_,
                               QStandardItemModel* list,
                               std::shared_ptr<Core::AnnounceMultiplayerSession> session,
                               Core::System& system_)
    : QmlDialog(parent), state{state_}, announce_multiplayer_session(session), system{system_} {
    setObjectName(QStringLiteral("HostRoom"));
    setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint |
                   Qt::WindowSystemMenuHint);
    setWindowTitle(tr("Create Room"));

    UpdateGameList(list);

    username_ = QString::fromStdString(UISettings::values.multiplayer_room_nickname.GetValue());
    if (username_.isEmpty() && !Settings::values.eden_username.GetValue().empty()) {
        username_ = QString::fromStdString(Settings::values.eden_username.GetValue());
    }
    room_name = QString::fromStdString(UISettings::values.multiplayer_room_name.GetValue());
    port_ = QString::number(UISettings::values.multiplayer_room_port.GetValue());
    max_players = std::clamp(static_cast<int>(UISettings::values.multiplayer_max_player.GetValue()),
                             MinPlayers, MaxPlayers);
    const int type = static_cast<int>(UISettings::values.multiplayer_host_type.GetValue());
    if (type >= 0 && type < 2) {
        host_type = type;
    }
    const auto game_id = static_cast<u64>(UISettings::values.multiplayer_game_id.GetValue());
    const auto found = std::find_if(games.begin(), games.end(), [game_id](const auto& game) {
        return game.program_id == game_id;
    });
    if (found != games.end()) {
        game_index = static_cast<int>(std::distance(games.begin(), found));
    }
    description_ =
        QString::fromStdString(UISettings::values.multiplayer_room_description.GetValue());

    MultiplayerImages::Install(View()->engine());
    Expose(QStringLiteral("hostRoom"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/HostRoom.qml")});
}

HostRoomWindow::~HostRoomWindow() = default;

void HostRoomWindow::UpdateGameList(QStandardItemModel* list) {
    const u64 selected = game_index >= 0 && game_index < static_cast<int>(games.size())
                             ? games[static_cast<std::size_t>(game_index)].program_id
                             : 0;
    games = CollectMultiplayerGames(list);
    std::stable_sort(games.begin(), games.end(), [](const auto& left, const auto& right) {
        return left.title.compare(right.title) < 0;
    });
    game_index = games.empty() ? -1 : 0;
    for (std::size_t i = 0; i < games.size(); ++i) {
        if (selected != 0 && games[i].program_id == selected) {
            game_index = static_cast<int>(i);
            break;
        }
    }
    emit gamesChanged();
    emit fieldsChanged();
}

QVariantList HostRoomWindow::gameOptions() const {
    QVariantList options;
    options.reserve(static_cast<qsizetype>(games.size()));
    for (std::size_t i = 0; i < games.size(); ++i) {
        const auto& game = games[i];
        const QImage icon =
            game.icon.isNull() ? QImage{}
                               : game.icon.scaled(16, 16, Qt::KeepAspectRatio,
                                                  Qt::SmoothTransformation);
        options.push_back(QVariantMap{
            {QStringLiteral("text"), game.display_name},
            {QStringLiteral("icon"),
             MultiplayerImages::Source(
                 QStringLiteral("host/%1/%2").arg(i).arg(game.program_id, 16, 16, QLatin1Char('0')),
                 icon)},
        });
    }
    return options;
}

int HostRoomWindow::defaultPort() const {
    return Network::DefaultRoomPort;
}

void HostRoomWindow::RetranslateUi() {
    setWindowTitle(tr("Create Room"));
    View()->engine()->retranslate();
}

void HostRoomWindow::setRoomName(const QString& value) {
    if (room_name != value) {
        room_name = value;
        emit fieldsChanged();
    }
}

void HostRoomWindow::setUsername(const QString& value) {
    if (username_ != value) {
        username_ = value;
        emit fieldsChanged();
    }
}

void HostRoomWindow::setPassword(const QString& value) {
    if (password_ != value) {
        password_ = value;
        emit fieldsChanged();
    }
}

void HostRoomWindow::setPort(const QString& value) {
    if (port_ != value) {
        port_ = value;
        emit fieldsChanged();
    }
}

void HostRoomWindow::portEdited(const QString& value) {
    port_modified = true;
    setPort(value);
}

void HostRoomWindow::setDescription(const QString& value) {
    if (description_ != value) {
        description_ = value;
        emit fieldsChanged();
    }
}

void HostRoomWindow::setMaxPlayers(int value) {
    value = std::clamp(value, MinPlayers, MaxPlayers);
    if (max_players != value) {
        max_players = value;
        emit fieldsChanged();
    }
}

void HostRoomWindow::setHostType(int value) {
    value = std::clamp(value, 0, 1);
    if (host_type != value) {
        host_type = value;
        emit fieldsChanged();
    }
}

void HostRoomWindow::setLoadBanList(bool value) {
    if (load_ban_list != value) {
        load_ban_list = value;
        emit fieldsChanged();
    }
}

void HostRoomWindow::setGameIndex(int value) {
    if (value < -1 || value >= static_cast<int>(games.size())) {
        return;
    }
    if (game_index != value) {
        game_index = value;
        emit fieldsChanged();
    }
}

void HostRoomWindow::SetHosting(bool value) {
    if (hosting_ != value) {
        hosting_ = value;
        emit hostingChanged();
    }
}

std::unique_ptr<Network::VerifyUser::Backend> HostRoomWindow::CreateVerifyBackend(
    bool use_validation) const {
    std::unique_ptr<Network::VerifyUser::Backend> verify_backend;
    if (use_validation) {
#ifdef ENABLE_WEB_SERVICE
        verify_backend =
            std::make_unique<WebService::VerifyUserJWT>(Settings::values.web_api_url.GetValue());
#else
        verify_backend = std::make_unique<Network::VerifyUser::NullBackend>();
#endif
    } else {
        verify_backend = std::make_unique<Network::VerifyUser::NullBackend>();
    }
    return verify_backend;
}

void HostRoomWindow::host() {
    if (!Network::GetSelectedNetworkInterface()) {
        NetworkMessage::ErrorManager::ShowError(
            NetworkMessage::ErrorManager::NO_INTERFACE_SELECTED);
        return;
    }
    if (!Validation::Accepts(validation.GetNickname(), username_)) {
        NetworkMessage::ErrorManager::ShowError(NetworkMessage::ErrorManager::USERNAME_NOT_VALID);
        return;
    }
    QString confirmed_username = username_;
    const bool confirmed = NetworkMessage::ConfirmDisplayName(
        this, system, confirmed_username, [this] { emit RequestProfileConfiguration(); },
        [this] { emit focusUsername(); });
    setUsername(confirmed_username);
    if (!confirmed) {
        return;
    }
    if (!Validation::Accepts(validation.GetRoomName(), room_name)) {
        NetworkMessage::ErrorManager::ShowError(NetworkMessage::ErrorManager::ROOMNAME_NOT_VALID);
        return;
    }
    if (!Validation::Accepts(validation.GetPort(), port_)) {
        NetworkMessage::ErrorManager::ShowError(NetworkMessage::ErrorManager::PORT_NOT_VALID);
        return;
    }
    if (game_index < 0 || game_index >= static_cast<int>(games.size())) {
        NetworkMessage::ErrorManager::ShowError(NetworkMessage::ErrorManager::GAME_NOT_SELECTED);
        return;
    }
    if (system.IsPoweredOn()) {
        if (!NetworkMessage::WarnGameRunning()) {
            return;
        }
    }
    if (auto member = Network::GetRoomMember().lock()) {
        if (member->GetState() == Network::RoomMember::State::Joining) {
            return;
        } else if (member->IsConnected()) {
            if (!state.OnCloseRoom()) {
                close();
                return;
            }
        }
        SetHosting(true);
        const MultiplayerGame selected_game = games[static_cast<std::size_t>(game_index)];

        const AnnounceMultiplayerRoom::GameInfo game{
            .name = selected_game.display_name.toStdString(),
            .id = selected_game.program_id,
        };
        const auto port = port_modified ? port_.toInt() : Network::DefaultRoomPort;
        const auto password = password_.toStdString();
        const bool is_public = host_type == 0;
        Network::Room::BanList ban_list{};
        if (load_ban_list) {
            ban_list = UISettings::values.multiplayer_ban_list;
        }
        if (auto room = Network::GetRoom().lock()) {
            const bool created =
                room->Create(room_name.toStdString(), description_.toStdString(), "", port,
                             password, static_cast<u32>(max_players),
                             Settings::values.eden_username.GetValue(), game,
                             CreateVerifyBackend(is_public), ban_list);
            if (!created) {
                NetworkMessage::ErrorManager::ShowError(
                    NetworkMessage::ErrorManager::COULD_NOT_CREATE_ROOM);
                LOG_ERROR(Network, "Could not create room!");
                SetHosting(false);
                return;
            }
        }
        if (is_public) {
            if (auto session = announce_multiplayer_session.lock()) {
                WebService::WebResult result = session->Register();
                if (result.result_code != WebService::WebResult::Code::Success) {
                    QmlMessageBox::Warning(
                        this, tr("Error"),
                        tr("Failed to announce the room to the public lobby. In order to host a "
                           "room publicly, you must have a valid Eglantine account configured in "
                           "Emulation -> Configure -> Web. If you do not want to publish a room in "
                           "the public lobby, then select Unlisted instead.\nDebug Message: ") +
                            QString::fromStdString(result.result_string));
                    SetHosting(false);
                    if (auto room = Network::GetRoom().lock()) {
                        room->Destroy();
                    }
                    return;
                }
                session->Start();
            } else {
                LOG_ERROR(Network, "Starting announce session failed");
            }
        }
        std::string token;
#ifdef ENABLE_WEB_SERVICE
        if (is_public) {
            WebService::Client client(Settings::values.web_api_url.GetValue(),
                                      Settings::values.eden_username.GetValue(),
                                      Settings::values.eden_token.GetValue());
            if (auto room = Network::GetRoom().lock()) {
                token = client.GetExternalJWT(room->GetVerifyUID()).returned_data;
            }
            if (token.empty()) {
                LOG_ERROR(WebService, "Could not get external JWT, verification may fail");
            } else {
                LOG_INFO(WebService, "Successfully requested external JWT: size={}", token.size());
            }
        }
#endif
        member->Join(username_.toStdString(), "127.0.0.1", port, 0, Network::NoPreferredIP,
                     password, token);

        UISettings::values.multiplayer_room_nickname = username_.toStdString();
        UISettings::values.multiplayer_room_name = room_name.toStdString();
        UISettings::values.multiplayer_game_id = selected_game.program_id;
        UISettings::values.multiplayer_max_player = static_cast<u8>(max_players);

        UISettings::values.multiplayer_host_type = static_cast<u8>(host_type);
        if (port_modified && !port_.isEmpty()) {
            UISettings::values.multiplayer_room_port = static_cast<u16>(port_.toInt());
        } else {
            UISettings::values.multiplayer_room_port = Network::DefaultRoomPort;
        }
        UISettings::values.multiplayer_room_description = description_.toStdString();
        SetHosting(false);
        emit SaveConfig();
        close();
    }
}
