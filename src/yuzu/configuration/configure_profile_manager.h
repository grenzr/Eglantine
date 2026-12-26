// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QVariantList>

#include <QDialog>
#include <QString>

#include "common/uuid.h"
#include "yuzu/configuration/qml_tab.h"

class ProfileAvatarProvider;
class ConfigureProfileManagerDeleteDialog;
class QDialogButtonBox;
class QGraphicsScene;
class QLabel;
namespace Core {
class System;
}

namespace Service::Account {
class ProfileManager;
}

class ConfigureProfileManagerDeleteDialog : public QDialog {
    Q_OBJECT
public:
    explicit ConfigureProfileManagerDeleteDialog(QWidget* parent);
    ~ConfigureProfileManagerDeleteDialog();

    void SetInfo(const QString& username, const Common::UUID& uuid, int index);

signals:
    void deleteUser(int index);

private:
    QDialogButtonBox* dialog_button_box;
    QGraphicsScene* icon_scene;
    QLabel* label_info;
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

    ProfileAvatarProvider* avatar_provider_{};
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
