// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>

#include <QVariantList>

#include <QString>

#include "common/uuid.h"
#include "yuzu/configuration/qml_tab.h"
#include "yuzu/util/qml_dialog.h"

class ProfileAvatarProvider;
class ProfileAvatarStore;
class ProfileSidebarSource;
class QQmlEngine;
class ConfigureProfileManagerDeleteDialog;
namespace Core {
class System;
}

namespace Service::Account {
class ProfileManager;
}

class ConfigureProfileManagerDeleteDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString message READ message CONSTANT)
    Q_PROPERTY(QString info READ info NOTIFY infoChanged)
    Q_PROPERTY(QString avatar READ avatar NOTIFY infoChanged)

public:
    explicit ConfigureProfileManagerDeleteDialog(QWidget* parent);
    ~ConfigureProfileManagerDeleteDialog() override;

    void SetInfo(const QString& username, const Common::UUID& uuid, int index);

    [[nodiscard]] QString message() const;
    [[nodiscard]] QString info() const {
        return info_text;
    }
    [[nodiscard]] QString avatar() const {
        return avatar_url;
    }

    Q_INVOKABLE void confirm();

signals:
    void deleteUser(int index);
    void infoChanged();

private:
    ProfileAvatarProvider* avatars;
    QString info_text;
    QString avatar_url;
    int revision = 0;
    int m_index = 0;
};

class ConfigureProfileManager : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(int currentProfileIndex READ currentProfileIndex NOTIFY currentUserChanged)
    Q_PROPERTY(QString currentUsername READ currentUsername NOTIFY currentUserChanged)
    Q_PROPERTY(QString currentAvatar READ currentAvatar NOTIFY currentUserChanged)
    Q_PROPERTY(bool addEnabled READ addEnabled NOTIFY addEnabledChanged)

public:
    explicit ConfigureProfileManager(Core::System& system_, QWidget* parent = nullptr);
    ~ConfigureProfileManager() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList profiles() const {
        return profiles_;
    }
    [[nodiscard]] int currentProfileIndex() const {
        return current_index_;
    }
    [[nodiscard]] QString currentUsername() const {
        return current_username_;
    }
    [[nodiscard]] QString currentAvatar() const {
        return current_avatar_;
    }
    [[nodiscard]] bool addEnabled() const {
        return add_enabled_;
    }

    Q_INVOKABLE void selectProfile(int index);
    Q_INVOKABLE void showProfileMenu(int index, int global_x, int global_y);
    Q_INVOKABLE void addUser();
    void AttachQmlEngine(QQmlEngine* engine) const;
    [[nodiscard]] ProfileSidebarSource* SidebarSource() const {
        return sidebar_source_;
    }

signals:
    void profilesChanged();
    void currentUserChanged();
    void addEnabledChanged();

private:
    void RefreshProfiles();
    void UpdateCurrentUser();
    QString StoreAvatar(const Common::UUID& uuid);
    void EditUser(int index);
    void ConfirmDeleteUser(int index);
    void DeleteUser(int index);
    void saveImage(QPixmap pixmap, Common::UUID uuid);

    std::shared_ptr<ProfileAvatarStore> avatar_store_;
    ProfileSidebarSource* sidebar_source_{};
    ConfigureProfileManagerDeleteDialog* confirm_dialog_{};
    Service::Account::ProfileManager& profile_manager;
    const Core::System& system;
    QVariantList profiles_;
    QString current_username_;
    QString current_avatar_;
    int current_index_{-1};
    bool add_enabled_{};
    bool enabled_{};
    qint64 avatar_revision_{};
};
