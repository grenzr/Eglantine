// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <vector>

#include <QAbstractListModel>
#include <QColor>
#include <QHash>
#include <QImage>
#include <QSet>
#include <QString>

#include "common/announce_multiplayer_room.h"
#include "common/common_types.h"

struct LobbyMemberEntry {
    QString username;
    QString nickname;
    u64 title_id{};
    QString game_name;

    [[nodiscard]] QString Name() const;
};

struct LobbyRoomEntry {
    QString game_name;
    u64 title_id{};
    QImage game_icon;
    QString room_name;
    bool has_password{};
    std::vector<LobbyMemberEntry> members;
    u32 max_players{};
    QString host_username;
    QString ip;
    u16 port{};
    QString verify_uid;
    QString description;
};

class LobbyRoomModel : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int sortColumn READ sortColumn NOTIFY sortChanged)
    Q_PROPERTY(bool sortAscending READ sortAscending NOTIFY sortChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY roomsChanged)

public:
    enum Column { GameName = 0, RoomName = 1, Members = 2, Host = 3, ColumnCount = 4 };
    Q_ENUM(Column)

    enum Role {
        GameNameRole = Qt::UserRole + 1,
        GameIconRole,
        TitleIdRole,
        RoomNameRole,
        HasPasswordRole,
        PlayersTextRole,
        PlayersColorRole,
        MemberCountRole,
        MaxPlayersRole,
        HostRole,
        DescriptionRole,
        MemberDetailsRole,
        HasDetailsRole,
    };

    explicit LobbyRoomModel(QObject* parent = nullptr);
    ~LobbyRoomModel() override;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    void SetRooms(std::vector<LobbyRoomEntry> rooms);
    void Clear();
    void SetOwnedGames(QSet<u64> owned);
    void SetFilterSearch(const QString& search);
    void SetFilterOwned(bool filter);
    void SetFilterEmpty(bool filter);
    void SetFilterFull(bool filter);
    void Sort(int column, bool ascending);

    [[nodiscard]] const LobbyRoomEntry* RoomAt(int row) const;
    [[nodiscard]] int sortColumn() const {
        return sort_column;
    }
    [[nodiscard]] bool sortAscending() const {
        return sort_ascending;
    }
    [[nodiscard]] int totalCount() const {
        return static_cast<int>(rooms.size());
    }

    Q_INVOKABLE void sortBy(int column);

    [[nodiscard]] static std::vector<LobbyRoomEntry> FromRoomList(
        const AnnounceMultiplayerRoom::RoomList& list, const QHash<u64, QImage>& game_icons);
    [[nodiscard]] static QColor PlayersColor(std::size_t members, u32 max_players);

signals:
    void sortChanged();
    void roomsChanged();

private:
    [[nodiscard]] bool Accepts(const LobbyRoomEntry& room) const;
    [[nodiscard]] bool LessThan(const LobbyRoomEntry& left, const LobbyRoomEntry& right) const;
    void Rebuild();

    std::vector<LobbyRoomEntry> rooms;
    std::vector<std::size_t> visible;
    QSet<u64> owned_games;
    QString filter_search;
    int sort_column{GameName};
    bool sort_ascending{true};
    bool filter_owned{};
    bool filter_empty{};
    bool filter_full{};
};
