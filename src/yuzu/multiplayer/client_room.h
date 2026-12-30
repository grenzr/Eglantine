// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>
#include "yuzu/multiplayer/chat_room.h"
#include "yuzu/util/qml_dialog.h"

class MultiplayerState;

class ClientRoomWindow : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString description READ description NOTIFY viewChanged)
    Q_PROPERTY(bool moderator READ moderator NOTIFY viewChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY viewChanged)
    Q_PROPERTY(ChatRoom* chat READ chat CONSTANT)

public:
    explicit ClientRoomWindow(QWidget* parent, MultiplayerState& state);
    ~ClientRoomWindow() override;

    void RetranslateUi();
    void UpdateIconDisplay();

    [[nodiscard]] QString description() const {
        return description_;
    }
    [[nodiscard]] bool moderator() const {
        return moderator_;
    }
    [[nodiscard]] bool connected() const {
        return connected_;
    }
    [[nodiscard]] ChatRoom* chat() const {
        return chat_room;
    }

    Q_INVOKABLE void disconnectFromRoom();
    Q_INVOKABLE void openModeration();

public slots:
    void OnRoomUpdate(const Network::RoomInformation&);
    void OnStateChange(const Network::RoomMember::State&);

signals:
    void RoomInformationChanged(const Network::RoomInformation&);
    void StateChanged(const Network::RoomMember::State&);
    void ShowNotification();
    void viewChanged();

private:
    void UpdateView();
    void SetModPerms(bool is_mod);

    MultiplayerState& state;
    ChatRoom* chat_room;
    QString description_;
    bool moderator_{};
    bool connected_{};
};
