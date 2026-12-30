// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2018 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QUrl>
#include <QVariantMap>
#include "network/network.h"
#include "network/room_member.h"
#include "yuzu/multiplayer/moderation_dialog.h"

ModerationDialog::ModerationDialog(QWidget* parent) : QmlDialog(parent) {
    setObjectName(QStringLiteral("ModerationDialog"));
    setWindowTitle(tr("Moderation"));

    qRegisterMetaType<Network::Room::BanList>();

    if (auto member = Network::GetRoomMember().lock()) {
        callback_handle_status_message = member->BindOnStatusMessageReceived(
            [this](const Network::StatusMessageEntry& status_message) {
                emit StatusMessageReceived(status_message);
            });
        connect(this, &ModerationDialog::StatusMessageReceived, this,
                &ModerationDialog::OnStatusMessageReceived);
        callback_handle_ban_list = member->BindOnBanListReceived(
            [this](const Network::Room::BanList& ban_list) { emit BanListReceived(ban_list); });
        connect(this, &ModerationDialog::BanListReceived, this, &ModerationDialog::PopulateBanList);
    }

    refresh();

    Expose(QStringLiteral("moderation"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ModerationDialog.qml")});
}

ModerationDialog::~ModerationDialog() {
    if (callback_handle_status_message) {
        if (auto room = Network::GetRoomMember().lock()) {
            room->Unbind(callback_handle_status_message);
        }
    }

    if (callback_handle_ban_list) {
        if (auto room = Network::GetRoomMember().lock()) {
            room->Unbind(callback_handle_ban_list);
        }
    }
}

void ModerationDialog::setSelectedRow(int row) {
    if (row < -1 || row >= bans_.size()) {
        return;
    }
    if (selected_row != row) {
        selected_row = row;
        emit selectionChanged();
    }
}

void ModerationDialog::refresh() {
    if (auto room = Network::GetRoomMember().lock()) {
        refreshing_ = true;
        setSelectedRow(-1);
        emit bansChanged();
        room->RequestBanList();
    }
}

void ModerationDialog::unban() {
    if (selected_row < 0 || selected_row >= bans_.size()) {
        return;
    }
    SendUnbanRequest(bans_[selected_row].toMap().value(QStringLiteral("subject")).toString());
}

void ModerationDialog::PopulateBanList(const Network::Room::BanList& ban_list) {
    bans_.clear();
    for (const auto& username : ban_list.first) {
        bans_.push_back(QVariantMap{
            {QStringLiteral("subject"), QString::fromStdString(username)},
            {QStringLiteral("type"), tr("Forum Username")},
        });
    }
    for (const auto& ip : ban_list.second) {
        bans_.push_back(QVariantMap{
            {QStringLiteral("subject"), QString::fromStdString(ip)},
            {QStringLiteral("type"), tr("IP Address")},
        });
    }
    refreshing_ = false;
    selected_row = -1;
    emit selectionChanged();
    emit bansChanged();
}

void ModerationDialog::SendUnbanRequest(const QString& subject) {
    if (auto room = Network::GetRoomMember().lock()) {
        room->SendModerationRequest(Network::IdModUnban, subject.toStdString());
    }
}

void ModerationDialog::OnStatusMessageReceived(const Network::StatusMessageEntry& status_message) {
    if (status_message.type != Network::IdMemberBanned &&
        status_message.type != Network::IdAddressUnbanned)
        return;

    refresh();
}
