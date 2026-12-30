// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QQmlEngine>
#include <QQuickWidget>
#include <QUrl>
#include "yuzu/multiplayer/client_room.h"
#include "yuzu/multiplayer/moderation_dialog.h"
#include "yuzu/multiplayer/multiplayer_common.h"
#include "yuzu/multiplayer/state.h"

ClientRoomWindow::ClientRoomWindow(QWidget* parent, MultiplayerState& state_)
    : QmlDialog(parent), state{state_}, chat_room{new ChatRoom(this)} {
    setObjectName(QStringLiteral("ClientRoom"));
    setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint |
                   Qt::WindowSystemMenuHint);
    setWindowTitle(tr("Room Window"));
    chat_room->Initialize();

    if (auto member = Network::GetRoomMember().lock()) {
        member->BindOnRoomInformationChanged(
            [this](const Network::RoomInformation& info) { emit RoomInformationChanged(info); });
        member->BindOnStateChanged(
            [this](const Network::RoomMember::State& member_state) {
                emit StateChanged(member_state);
            });

        connect(this, &ClientRoomWindow::RoomInformationChanged, this,
                &ClientRoomWindow::OnRoomUpdate);
        connect(this, &ClientRoomWindow::StateChanged, this, &ClientRoomWindow::OnStateChange);
        OnStateChange(member->GetState());
    }

    connect(chat_room, &ChatRoom::UserPinged, this, &ClientRoomWindow::ShowNotification);

    MultiplayerImages::Install(View()->engine());
    Expose(QStringLiteral("clientRoom"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ClientRoom.qml")});
    UpdateView();
}

ClientRoomWindow::~ClientRoomWindow() = default;

void ClientRoomWindow::SetModPerms(bool is_mod) {
    chat_room->SetModPerms(is_mod);
    if (moderator_ != is_mod) {
        moderator_ = is_mod;
        emit viewChanged();
    }
}

void ClientRoomWindow::RetranslateUi() {
    View()->engine()->retranslate();
    UpdateView();
}

void ClientRoomWindow::OnRoomUpdate(const Network::RoomInformation&) {
    UpdateView();
}

void ClientRoomWindow::OnStateChange(const Network::RoomMember::State& member_state) {
    if (member_state == Network::RoomMember::State::Joined ||
        member_state == Network::RoomMember::State::Moderator) {
        chat_room->Clear();
        chat_room->AppendStatusMessage(tr("Connected"));
        SetModPerms(member_state == Network::RoomMember::State::Moderator);
    }
    UpdateView();
}

void ClientRoomWindow::disconnectFromRoom() {
    if (state.OnCloseRoom()) {
        chat_room->AppendStatusMessage(tr("Disconnected"));
        close();
    }
}

void ClientRoomWindow::openModeration() {
    ModerationDialog dialog(this);
    dialog.exec();
}

void ClientRoomWindow::UpdateView() {
    if (auto member = Network::GetRoomMember().lock()) {
        if (member->IsConnected()) {
            chat_room->Enable();
            auto memberlist = member->GetMemberInformation();
            chat_room->SetPlayerList(memberlist);
            const auto information = member->GetRoomInformation();
            setWindowTitle(QString(tr("%1 - %2 (%3/%4 members) - connected"))
                               .arg(QString::fromStdString(information.name))
                               .arg(QString::fromStdString(information.preferred_game.name))
                               .arg(memberlist.size())
                               .arg(information.member_slots));
            description_ = QString::fromStdString(information.description);
            connected_ = true;
            emit viewChanged();
            return;
        }
    }
    if (connected_) {
        connected_ = false;
        emit viewChanged();
    }
    close();
}

void ClientRoomWindow::UpdateIconDisplay() {
    chat_room->UpdateIconDisplay();
}
