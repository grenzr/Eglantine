// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string>
#include <vector>
#include <QImage>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include "common/container/unordered_map.h"
#include "common/container/unordered_set.h"
#include "network/network.h"

class QmlDialog;

class ChatRoom : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString chatHtml READ chatHtml NOTIFY chatChanged)
    Q_PROPERTY(QVariantList members READ members NOTIFY membersChanged)
    Q_PROPERTY(bool enabled READ isEnabled NOTIFY enabledChanged)
    Q_PROPERTY(QString message READ message WRITE setMessage NOTIFY messageChanged)
    Q_PROPERTY(int maxMessageSize READ maxMessageSize CONSTANT)

public:
    explicit ChatRoom(QmlDialog* host);
    ~ChatRoom() override;

    void Initialize();
    void SetPlayerList(const Network::RoomMember::MemberList& member_list);
    void Clear();
    void AppendStatusMessage(const QString& msg);
    void SetModPerms(bool is_mod);
    void UpdateIconDisplay();

    [[nodiscard]] QString chatHtml() const {
        return chat_lines.join(QStringLiteral("<br>"));
    }
    [[nodiscard]] QVariantList members() const {
        return members_;
    }
    [[nodiscard]] bool isEnabled() const {
        return enabled;
    }
    [[nodiscard]] QString message() const {
        return message_;
    }
    [[nodiscard]] int maxMessageSize() const {
        return static_cast<int>(Network::MaxMessageSize);
    }
    void setMessage(const QString& value);

    Q_INVOKABLE void sendChat();
    Q_INVOKABLE void openMemberMenu(int row, qreal x, qreal y);

public slots:
    void OnRoomUpdate(const Network::RoomInformation&);
    void OnChatReceive(const Network::ChatEntry&);
    void OnStatusMessageReceive(const Network::StatusMessageEntry&);
    void Disable();
    void Enable();

signals:
    void ChatReceived(const Network::ChatEntry&);
    void StatusMessageReceived(const Network::StatusMessageEntry&);
    void UserPinged();
    void chatChanged();
    void membersChanged();
    void enabledChanged();
    void messageChanged();

private:
    struct Member {
        std::string nickname;
        std::string username;
        std::string avatar_url;
        QString game_name;
        QString game_version;
    };

    static constexpr qsizetype max_chat_lines = 1000;
    void AppendChatMessage(const QString&);
    bool ValidateMessage(const std::string&);
    void SendModerationRequest(Network::RoomMessageTypes type, const std::string& nickname);
    void SetEnabled(bool value);
    void RebuildMembers();

    QmlDialog* host;
    bool has_mod_perms = false;
    bool enabled = true;
    QStringList chat_lines;
    QString message_;
    std::vector<Member> member_entries;
    QVariantList members_;
    ::Common::unordered_set<std::string> block_list;
    ::Common::unordered_map<std::string, QImage> icon_cache;
};

Q_DECLARE_METATYPE(Network::ChatEntry);
Q_DECLARE_METATYPE(Network::StatusMessageEntry);
Q_DECLARE_METATYPE(Network::RoomInformation);
Q_DECLARE_METATYPE(Network::RoomMember::State);
Q_DECLARE_METATYPE(Network::RoomMember::Error);
