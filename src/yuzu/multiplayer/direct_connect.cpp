// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <string>
#include <QFuture>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QString>
#include <QUrl>
#include <QtConcurrentRun>
#include "common/settings.h"
#include "core/core.h"
#include "core/internal_network/network_interface.h"
#include "network/network.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/multiplayer/direct_connect.h"
#include "yuzu/multiplayer/message.h"
#include "yuzu/multiplayer/validation.h"

DirectConnectWindow::DirectConnectWindow(Core::System& system_, QWidget* parent)
    : QmlDialog(parent), watcher{new QFutureWatcher<void>(this)}, system{system_} {
    setObjectName(QStringLiteral("DirectConnect"));
    setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint |
                   Qt::WindowSystemMenuHint);
    setWindowTitle(tr("Direct Connect"));

    connect(watcher, &QFutureWatcher<void>::finished, this, &DirectConnectWindow::OnConnection);

    nickname_ = QString::fromStdString(UISettings::values.multiplayer_nickname.GetValue());
    if (nickname_.isEmpty() && !Settings::values.eden_username.GetValue().empty()) {
        nickname_ = QString::fromStdString(Settings::values.eden_username.GetValue());
    }
    ip_ = QString::fromStdString(UISettings::values.multiplayer_ip.GetValue());
    port_ = QString::number(UISettings::values.multiplayer_port.GetValue());

    Expose(QStringLiteral("directConnect"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/DirectConnect.qml")});
}

DirectConnectWindow::~DirectConnectWindow() = default;

void DirectConnectWindow::RetranslateUi() {
    setWindowTitle(tr("Direct Connect"));
    View()->engine()->retranslate();
}

int DirectConnectWindow::defaultPort() const {
    return Network::DefaultRoomPort;
}

void DirectConnectWindow::setIp(const QString& value) {
    if (ip_ != value) {
        ip_ = value;
        emit fieldsChanged();
    }
}

void DirectConnectWindow::setPort(const QString& value) {
    if (port_ != value) {
        port_ = value;
        emit fieldsChanged();
    }
}

void DirectConnectWindow::setNickname(const QString& value) {
    if (nickname_ != value) {
        nickname_ = value;
        emit fieldsChanged();
    }
}

void DirectConnectWindow::setPassword(const QString& value) {
    if (password_ != value) {
        password_ = value;
        emit fieldsChanged();
    }
}

void DirectConnectWindow::connectToRoom() {
    if (connecting_) {
        return;
    }
    if (!Network::GetSelectedNetworkInterface()) {
        NetworkMessage::ErrorManager::ShowError(
            NetworkMessage::ErrorManager::NO_INTERFACE_SELECTED);
        return;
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
    if (!Validation::Accepts(validation.GetIP(), ip_)) {
        NetworkMessage::ErrorManager::ShowError(NetworkMessage::ErrorManager::IP_ADDRESS_NOT_VALID);
        return;
    }
    if (!Validation::Accepts(validation.GetPort(), port_)) {
        NetworkMessage::ErrorManager::ShowError(NetworkMessage::ErrorManager::PORT_NOT_VALID);
        return;
    }

    UISettings::values.multiplayer_nickname = nickname_.toStdString();
    UISettings::values.multiplayer_ip = ip_.toStdString();
    if (!port_.isEmpty()) {
        UISettings::values.multiplayer_port = static_cast<u16>(port_.toInt());
    } else {
        UISettings::values.multiplayer_port = UISettings::values.multiplayer_port.GetDefault();
    }

    emit SaveConfig();

    const std::string nickname = nickname_.toStdString();
    const std::string ip = ip_.toStdString();
    const std::string password = password_.toStdString();
    const auto port = UISettings::values.multiplayer_port.GetValue();
    QFuture<void> f = QtConcurrent::run([nickname, ip, password, port] {
        if (auto room_member = Network::GetRoomMember().lock()) {
            room_member->Join(nickname, ip.c_str(), port, 0, Network::NoPreferredIP, password);
        }
    });
    watcher->setFuture(f);
    SetConnecting(true);
}

void DirectConnectWindow::SetConnecting(bool value) {
    if (connecting_ != value) {
        connecting_ = value;
        emit connectingChanged();
    }
}

void DirectConnectWindow::OnConnection() {
    SetConnecting(false);

    if (auto room_member = Network::GetRoomMember().lock()) {
        if (room_member->IsConnected()) {
            close();
        }
    }
}
