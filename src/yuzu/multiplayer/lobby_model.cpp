// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/multiplayer/lobby_model.h"

#include <algorithm>
#include <utility>

#include <QObject>
#include <QStringList>

#include "qt_common/icons.h"
#include "yuzu/multiplayer/multiplayer_common.h"

namespace {

QString MemberDetails(const std::vector<LobbyMemberEntry>& members) {
    QStringList lines;
    lines.reserve(static_cast<qsizetype>(members.size()));
    for (const auto& member : members) {
        if (member.game_name.isEmpty()) {
            lines.push_back(QObject::tr("%1 is not playing a game").arg(member.Name()));
        } else {
            lines.push_back(QObject::tr("%1 is playing %2").arg(member.Name(), member.game_name));
        }
    }
    return lines.join(QLatin1Char('\n'));
}

}

QString LobbyMemberEntry::Name() const {
    if (username.isEmpty() || username == nickname) {
        return nickname;
    }
    return QStringLiteral("%1 (%2)").arg(nickname, username);
}

LobbyRoomModel::LobbyRoomModel(QObject* parent) : QAbstractListModel(parent) {}

LobbyRoomModel::~LobbyRoomModel() = default;

int LobbyRoomModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(visible.size());
}

QColor LobbyRoomModel::PlayersColor(std::size_t members, u32 max_players) {
    const auto count = static_cast<long long>(members);
    const auto maximum = static_cast<long long>(max_players);
    if (count >= maximum) {
        return QColor{255, 48, 32};
    }
    if (count == maximum - 1) {
        return QColor{255, 140, 32};
    }
    if (count == 0) {
        return QColor{128, 128, 128};
    }
    return QColor{32, 160, 32};
}

QVariant LobbyRoomModel::data(const QModelIndex& index, int role) const {
    const LobbyRoomEntry* room = RoomAt(index.row());
    if (room == nullptr || index.column() != 0) {
        return {};
    }
    switch (role) {
    case Qt::DisplayRole:
    case RoomNameRole:
        return room->room_name;
    case GameNameRole:
        return room->game_name;
    case GameIconRole: {
        if (room->game_icon.isNull()) {
            return MultiplayerImages::Source(
                QStringLiteral("lobby/chip"),
                QtCommon::Icons::Pixmap(QStringLiteral("chip"), 32).toImage());
        }
        return MultiplayerImages::Source(QStringLiteral("lobby/%1").arg(room->title_id),
                                         room->game_icon);
    }
    case TitleIdRole:
        return static_cast<qulonglong>(room->title_id);
    case HasPasswordRole:
        return room->has_password;
    case PlayersTextRole:
        return QStringLiteral("%1 / %2")
            .arg(QString::number(room->members.size()), QString::number(room->max_players));
    case PlayersColorRole:
        return PlayersColor(room->members.size(), room->max_players);
    case MemberCountRole:
        return static_cast<int>(room->members.size());
    case MaxPlayersRole:
        return static_cast<int>(room->max_players);
    case HostRole:
        return room->host_username;
    case DescriptionRole:
        return room->description.isEmpty()
                   ? QString{}
                   : QObject::tr("Description: %1").arg(room->description);
    case MemberDetailsRole:
        return MemberDetails(room->members);
    case HasDetailsRole:
        return !room->description.isEmpty() || !room->members.empty();
    default:
        return {};
    }
}

QHash<int, QByteArray> LobbyRoomModel::roleNames() const {
    return {
        {GameNameRole, "gameName"},
        {GameIconRole, "gameIcon"},
        {TitleIdRole, "titleId"},
        {RoomNameRole, "roomName"},
        {HasPasswordRole, "hasPassword"},
        {PlayersTextRole, "playersText"},
        {PlayersColorRole, "playersColor"},
        {MemberCountRole, "memberCount"},
        {MaxPlayersRole, "maxPlayers"},
        {HostRole, "host"},
        {DescriptionRole, "description"},
        {MemberDetailsRole, "memberDetails"},
        {HasDetailsRole, "hasDetails"},
    };
}

const LobbyRoomEntry* LobbyRoomModel::RoomAt(int row) const {
    if (row < 0 || row >= static_cast<int>(visible.size())) {
        return nullptr;
    }
    return &rooms[visible[static_cast<std::size_t>(row)]];
}

void LobbyRoomModel::SetRooms(std::vector<LobbyRoomEntry> new_rooms) {
    rooms = std::move(new_rooms);
    Rebuild();
    emit roomsChanged();
}

void LobbyRoomModel::Clear() {
    SetRooms({});
}

void LobbyRoomModel::SetOwnedGames(QSet<u64> owned) {
    owned_games = std::move(owned);
    if (filter_owned) {
        Rebuild();
    }
}

void LobbyRoomModel::SetFilterSearch(const QString& search) {
    if (filter_search != search) {
        filter_search = search;
        Rebuild();
    }
}

void LobbyRoomModel::SetFilterOwned(bool filter) {
    if (filter_owned != filter) {
        filter_owned = filter;
        Rebuild();
    }
}

void LobbyRoomModel::SetFilterEmpty(bool filter) {
    if (filter_empty != filter) {
        filter_empty = filter;
        Rebuild();
    }
}

void LobbyRoomModel::SetFilterFull(bool filter) {
    if (filter_full != filter) {
        filter_full = filter;
        Rebuild();
    }
}

void LobbyRoomModel::Sort(int column, bool ascending) {
    if (column < 0 || column >= ColumnCount) {
        return;
    }
    sort_column = column;
    sort_ascending = ascending;
    Rebuild();
    emit sortChanged();
}

void LobbyRoomModel::sortBy(int column) {
    Sort(column, column == sort_column ? !sort_ascending : true);
}

bool LobbyRoomModel::Accepts(const LobbyRoomEntry& room) const {
    if (filter_empty && room.members.empty()) {
        return false;
    }
    if (filter_full && room.members.size() >= room.max_players) {
        return false;
    }
    if (!filter_search.isEmpty()) {
        const bool matches = room.game_name.contains(filter_search, Qt::CaseInsensitive) ||
                             room.room_name.contains(filter_search, Qt::CaseInsensitive) ||
                             room.host_username.contains(filter_search, Qt::CaseInsensitive);
        if (!matches) {
            return false;
        }
    }
    if (filter_owned) {
        if (room.title_id == 0 || !owned_games.contains(room.title_id)) {
            return false;
        }
    }
    return true;
}

bool LobbyRoomModel::LessThan(const LobbyRoomEntry& left, const LobbyRoomEntry& right) const {
    switch (sort_column) {
    case RoomName:
        return left.room_name.localeAwareCompare(right.room_name) < 0;
    case Members:
        return left.members.size() < right.members.size();
    case Host:
        return left.host_username.localeAwareCompare(right.host_username) < 0;
    case GameName:
    default:
        return left.game_name.localeAwareCompare(right.game_name) < 0;
    }
}

void LobbyRoomModel::Rebuild() {
    beginResetModel();
    std::stable_sort(rooms.begin(), rooms.end(),
                     [this](const LobbyRoomEntry& left, const LobbyRoomEntry& right) {
                         return sort_ascending ? LessThan(left, right) : LessThan(right, left);
                     });
    visible.clear();
    for (std::size_t i = 0; i < rooms.size(); ++i) {
        if (Accepts(rooms[i])) {
            visible.push_back(i);
        }
    }
    endResetModel();
}

std::vector<LobbyRoomEntry> LobbyRoomModel::FromRoomList(
    const AnnounceMultiplayerRoom::RoomList& list, const QHash<u64, QImage>& game_icons) {
    std::vector<LobbyRoomEntry> entries;
    entries.reserve(list.size());
    for (const auto& room : list) {
        LobbyRoomEntry entry;
        entry.game_name = QString::fromStdString(room.information.preferred_game.name);
        entry.title_id = room.information.preferred_game.id;
        if (entry.title_id != 0) {
            entry.game_icon = game_icons.value(entry.title_id);
        }
        if (!entry.game_icon.isNull()) {
            entry.game_icon = entry.game_icon.scaled(32, 32, Qt::KeepAspectRatio,
                                                     Qt::SmoothTransformation);
        }
        entry.room_name = QString::fromStdString(room.information.name);
        entry.has_password = room.has_password;
        for (const auto& member : room.members) {
            entry.members.push_back(LobbyMemberEntry{
                .username = QString::fromStdString(member.username),
                .nickname = QString::fromStdString(member.nickname),
                .title_id = member.game.id,
                .game_name = QString::fromStdString(member.game.name),
            });
        }
        entry.max_players = room.information.member_slots;
        entry.host_username = QString::fromStdString(room.information.host_username);
        entry.ip = QString::fromStdString(room.ip);
        entry.port = room.information.port;
        entry.verify_uid = QString::fromStdString(room.verify_uid);
        entry.description = QString::fromStdString(room.information.description);
        entries.push_back(std::move(entry));
    }
    return entries;
}
