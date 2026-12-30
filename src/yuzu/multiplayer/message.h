// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <string>
#include <utility>
#include <QObject>
#include <QString>
#include "network/room_member.h"

class QWidget;

namespace Core {
class System;
}

namespace NetworkMessage {

class ConnectionError {

public:
    explicit ConnectionError(std::string str) : err(std::move(str)) {}
    const std::string& GetString() const {
        return err;
    }

private:
    std::string err;
};

class ErrorManager : QObject {
    Q_OBJECT
public:
#include "yuzu/multiplayer/network_messages.h.inc"

    static const ConnectionError& ForRoomError(Network::RoomMember::Error error);
    static void ShowError(const ConnectionError& e);
};

bool WarnGameRunning();

bool WarnCloseRoom();

bool WarnDisconnect();

std::string GetProfileUsername(Core::System& system);

QString GetDefaultDisplayName(const QString& name);

bool IsShippedDefaultNickname(const QString& name);

bool RenameCurrentProfile(Core::System& system, const QString& new_name);

bool ConfirmDisplayName(QWidget* parent, Core::System& system, QString& nickname,
                        const std::function<void()>& open_profile_settings,
                        const std::function<void()>& focus_nickname);

}
