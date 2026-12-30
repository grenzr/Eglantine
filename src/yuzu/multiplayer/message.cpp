// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>
#include <functional>
#include <string>

#include <QCoreApplication>
#include <QString>

#include "common/settings.h"
#include "common/string_util.h"
#include "core/core.h"
#include "core/hle/service/acc.h"
#include "yuzu/multiplayer/message.h"
#include "yuzu/multiplayer/validation.h"
#include "yuzu/util/qml_message_box.h"

namespace NetworkMessage {
namespace {

struct NetworkWarning {
    const char* title;
    const char* text;
};

struct DefaultDisplayName {
    const char* name;
    bool shipped_as_nickname;
};

}

#include "yuzu/multiplayer/network_messages.inc"

namespace {

bool WarnMessage(const NetworkWarning& warning) {
    return QmlMessageBox::WarningOkCancel(
        nullptr, QCoreApplication::translate("NetworkMessage", warning.title),
        QCoreApplication::translate("NetworkMessage", warning.text));
}

enum class DefaultNameAction {
    Continue,
    ChangeName,
    UseNickname,
    Cancel,
};

enum class DefaultNameKind {
    ProfileName,
    Nickname,
};

const DefaultDisplayName* FindDefaultDisplayName(const QString& name) {
    const QString trimmed_name = name.trimmed();
    for (const auto& default_name : DEFAULT_DISPLAY_NAMES) {
        if (trimmed_name.compare(QLatin1String(default_name.name), Qt::CaseInsensitive) == 0) {
            return &default_name;
        }
    }
    return nullptr;
}

DefaultNameAction WarnDefaultName(QWidget* parent, const QString& name, DefaultNameKind kind,
                                  bool offer_nickname) {
    const bool profile_name = kind == DefaultNameKind::ProfileName;
    const QString text =
        profile_name
            ? QObject::tr("A default user profile name \"%1\" has been detected, to not cause "
                          "confusion and allow other players to recognize you, please change your "
                          "user profile name")
                  .arg(name)
            : QObject::tr("A default nickname \"%1\" has been detected, to not cause confusion and "
                          "allow other players to recognize you, please change your nickname")
                  .arg(name);

    QmlMessageBox message_box{parent, QmlMessageBox::Icon::Warning,
                              QObject::tr("Default Name Detected"), text};
    const int change_name = message_box.AddButton(profile_name ? QObject::tr("Change Profile Name")
                                                               : QObject::tr("Change Nickname"),
                                                  QmlMessageBox::Role::Accept);
    const int use_nickname = offer_nickname ? message_box.AddButton(QObject::tr("Use My Nickname"),
                                                                    QmlMessageBox::Role::Accept)
                                            : -1;
    const int proceed =
        message_box.AddButton(QObject::tr("Continue Anyway"), QmlMessageBox::Role::Accept);
    const int cancel = message_box.AddButton(QObject::tr("Cancel"), QmlMessageBox::Role::Reject);
    message_box.SetDefaultButton(change_name);
    message_box.SetEscapeButton(cancel);
    const int clicked = message_box.Exec();

    if (clicked == change_name) {
        return DefaultNameAction::ChangeName;
    }
    if (use_nickname != -1 && clicked == use_nickname) {
        return DefaultNameAction::UseNickname;
    }
    if (clicked == proceed) {
        return DefaultNameAction::Continue;
    }
    return DefaultNameAction::Cancel;
}

}

void ErrorManager::ShowError(const ConnectionError& e) {
    QmlMessageBox::Critical(nullptr, tr("Error"), tr(e.GetString().c_str()));
}

bool WarnGameRunning() {
    return WarnMessage(WARNING_GAME_RUNNING);
}

bool WarnCloseRoom() {
    return WarnMessage(WARNING_CLOSE_ROOM);
}

bool WarnDisconnect() {
    return WarnMessage(WARNING_DISCONNECT);
}

std::string GetProfileUsername(Core::System& system) {
    const auto& current_user =
        system.GetProfileManager().GetUser(Settings::values.current_user.GetValue());
    Service::Account::ProfileBase profile{};

    if (!current_user.has_value()) {
        return "";
    }

    if (!system.GetProfileManager().GetProfileBase(*current_user, profile)) {
        return "";
    }

    return Common::StringFromFixedZeroTerminatedBuffer(
        reinterpret_cast<const char*>(profile.username.data()), profile.username.size());
}

QString GetDefaultDisplayName(const QString& name) {
    const auto* default_name = FindDefaultDisplayName(name);
    return default_name != nullptr ? QString::fromLatin1(default_name->name) : QString();
}

bool IsShippedDefaultNickname(const QString& name) {
    const auto* default_name = FindDefaultDisplayName(name);
    return default_name != nullptr && default_name->shipped_as_nickname;
}

bool RenameCurrentProfile(Core::System& system, const QString& new_name) {
    const auto current_user =
        system.GetProfileManager().GetUser(Settings::values.current_user.GetValue());
    if (!current_user.has_value()) {
        return false;
    }

    return system.GetProfileManager().SetProfileUsername(*current_user, new_name.toStdString());
}

bool ConfirmDisplayName(QWidget* parent, Core::System& system, QString& nickname,
                        const std::function<void()>& open_profile_settings,
                        const std::function<void()>& focus_nickname) {
    while (true) {
        const QString profile_name = QString::fromStdString(GetProfileUsername(system));
        const QString nickname_text = nickname;

        const QString default_profile_name = GetDefaultDisplayName(profile_name);
        const QString default_nickname = GetDefaultDisplayName(nickname_text);
        if (default_profile_name.isEmpty() && default_nickname.isEmpty()) {
            return true;
        }

        const bool profile_is_default = !default_profile_name.isEmpty();
        const bool offer_nickname = profile_is_default && default_nickname.isEmpty() &&
                                    nickname_text.compare(profile_name, Qt::CaseInsensitive) != 0;
        const QString detected = profile_is_default ? default_profile_name : default_nickname;

        switch (WarnDefaultName(parent, detected,
                                profile_is_default ? DefaultNameKind::ProfileName
                                                   : DefaultNameKind::Nickname,
                                offer_nickname)) {
        case DefaultNameAction::Cancel:
            return false;
        case DefaultNameAction::Continue:
            return true;
        case DefaultNameAction::UseNickname: {
            if (!RenameCurrentProfile(system, nickname_text)) {
                QmlMessageBox::Warning(
                    parent, QObject::tr("Could Not Rename User Profile"),
                    QObject::tr("The user profile could not be renamed to \"%1\". Pick a different "
                                "name, or change it in the user profile settings.")
                        .arg(nickname_text));
            }
            break;
        }
        case DefaultNameAction::ChangeName: {
            if (!profile_is_default) {
                focus_nickname();
                return false;
            }

            open_profile_settings();

            const QString updated_profile_name = QString::fromStdString(GetProfileUsername(system));
            const bool nickname_is_default =
                !default_nickname.isEmpty() ||
                nickname_text.compare(profile_name, Qt::CaseInsensitive) == 0;
            if (updated_profile_name.compare(profile_name) != 0 && nickname_is_default &&
                Validation::IsNickname(updated_profile_name)) {
                nickname = updated_profile_name;
            }
            break;
        }
        }
    }
}

}
