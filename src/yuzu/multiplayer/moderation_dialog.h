// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>
#include <QVariantList>
#include "network/room.h"
#include "network/room_member.h"
#include "yuzu/util/qml_dialog.h"

class ModerationDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QVariantList bans READ bans NOTIFY bansChanged)
    Q_PROPERTY(bool refreshing READ refreshing NOTIFY bansChanged)
    Q_PROPERTY(int selectedRow READ selectedRow WRITE setSelectedRow NOTIFY selectionChanged)

public:
    explicit ModerationDialog(QWidget* parent = nullptr);
    ~ModerationDialog() override;

    [[nodiscard]] QVariantList bans() const {
        return bans_;
    }
    [[nodiscard]] bool refreshing() const {
        return refreshing_;
    }
    [[nodiscard]] int selectedRow() const {
        return selected_row;
    }
    void setSelectedRow(int row);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void unban();

signals:
    void StatusMessageReceived(const Network::StatusMessageEntry&);
    void BanListReceived(const Network::Room::BanList&);
    void bansChanged();
    void selectionChanged();

private:
    void PopulateBanList(const Network::Room::BanList& ban_list);
    void SendUnbanRequest(const QString& subject);
    void OnStatusMessageReceived(const Network::StatusMessageEntry& status_message);

    QVariantList bans_;
    Network::RoomMember::CallbackHandle<Network::StatusMessageEntry> callback_handle_status_message;
    Network::RoomMember::CallbackHandle<Network::Room::BanList> callback_handle_ban_list;
    int selected_row{-1};
    bool refreshing_{};
};

Q_DECLARE_METATYPE(Network::Room::BanList);
