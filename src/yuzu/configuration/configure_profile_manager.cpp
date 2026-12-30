// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_profile_manager.h"
#include "yuzu/util/image_tools.h"
#include "yuzu/util/qml_menu.h"
#include "yuzu/util/qml_message_box.h"

#include <algorithm>
#include <iterator>
#include <utility>
#include <vector>

#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QMenu>
#include <QMutex>
#include <QMutexLocker>
#include <QPixmap>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickWidget>
#include <QUrl>
#include <QVariantMap>

#include "common/fs/path_util.h"
#include "common/settings.h"
#include "common/string_util.h"
#include "configuration/system/new_user_dialog.h"
#include "core/constants.h"
#include "core/core.h"
#include "core/hle/service/acc.h"
#include "core/hle/service/filesystem_types.h"
#include "yuzu/configuration/profile_sidebar.h"

class ProfileAvatarStore {
public:
    void SetImage(const QString& id, const QPixmap& pixmap) {
        const QImage avatar = ImageTools::RoundedImage(pixmap.toImage(), pixmap.width(), 0.5);
        QMutexLocker locker(&mutex_);
        images_.insert(id, avatar);
    }

    QImage Image(const QString& id) const {
        QMutexLocker locker(&mutex_);
        return images_.value(id);
    }

private:
    mutable QMutex mutex_;
    QHash<QString, QImage> images_;
};

class ProfileAvatarProvider final : public QQuickImageProvider {
public:
    explicit ProfileAvatarProvider(std::shared_ptr<ProfileAvatarStore> store)
        : QQuickImageProvider(QQuickImageProvider::Image), store_{std::move(store)} {}

    void SetImage(const QString& id, const QPixmap& pixmap) {
        store_->SetImage(id, pixmap);
    }

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override {
        QImage image = store_->Image(id.section(QLatin1Char('?'), 0, 0));
        if (image.isNull()) {
            return image;
        }
        if (size != nullptr) {
            *size = image.size();
        }
        if (requestedSize.isValid() && !requestedSize.isEmpty()) {
            image = image.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        return image;
    }

private:
    std::shared_ptr<ProfileAvatarStore> store_;
};

class ProfileSidebarAdapter final : public ProfileSidebarSource {
public:
    explicit ProfileSidebarAdapter(ConfigureProfileManager* manager)
        : ProfileSidebarSource{manager}, manager_{manager} {
        connect(manager_, &ConfigureProfileManager::profilesChanged, this,
                &ProfileSidebarSource::profilesChanged);
        connect(manager_, &ConfigureProfileManager::currentUserChanged, this,
                &ProfileSidebarSource::currentUserChanged);
        connect(manager_, &ConfigureProfileManager::addEnabledChanged, this,
                &ProfileSidebarSource::addEnabledChanged);
    }

    [[nodiscard]] QVariantList profiles() const override {
        return manager_->profiles();
    }
    [[nodiscard]] int currentProfileIndex() const override {
        return manager_->currentProfileIndex();
    }
    [[nodiscard]] QString currentUsername() const override {
        return manager_->currentUsername();
    }
    [[nodiscard]] QString currentAvatar() const override {
        return manager_->currentAvatar();
    }
    [[nodiscard]] bool addEnabled() const override {
        return manager_->addEnabled();
    }
    void selectProfile(int index) override {
        manager_->selectProfile(index);
    }
    void addUser() override {
        manager_->addUser();
    }
    void attachQmlEngine(QQmlEngine* engine) override {
        manager_->AttachQmlEngine(engine);
    }

private:
    ConfigureProfileManager* manager_;
};

namespace {

QString GetImagePath(const Common::UUID& uuid) {
    const auto path =
        Common::FS::GetEdenPath(Common::FS::EdenPath::NANDDir) /
        fmt::format("system/save/8000000000000010/su/avators/{}.jpg", uuid.FormattedString());
    return QString::fromStdString(Common::FS::PathToUTF8String(path));
}

QString GetAccountUsername(const Service::Account::ProfileManager& manager, Common::UUID uuid) {
    Service::Account::ProfileBase profile{};
    if (!manager.GetProfileBase(uuid, profile)) {
        return {};
    }

    const auto text = Common::StringFromFixedZeroTerminatedBuffer(
        reinterpret_cast<const char*>(profile.username.data()), profile.username.size());
    return QString::fromStdString(text);
}

QPixmap GetIcon(const Common::UUID& uuid) {
    QPixmap icon{GetImagePath(uuid)};

    if (!icon) {
        icon.fill(Qt::black);
        icon.loadFromData(Core::Constants::ACCOUNT_BACKUP_JPEG.data(),
                          static_cast<u32>(Core::Constants::ACCOUNT_BACKUP_JPEG.size()));
    }

    return icon.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

}

ConfigureProfileManager::ConfigureProfileManager(Core::System& system_, QWidget* parent)
    : QmlTab(nullptr, parent), profile_manager{system_.GetProfileManager()}, system{system_} {
    setAccessibleName(tr("Profiles"));

    avatar_store_ = std::make_shared<ProfileAvatarStore>();
    View()->engine()->addImageProvider(QStringLiteral("profiles"),
                                       new ProfileAvatarProvider{avatar_store_});
    sidebar_source_ = new ProfileSidebarAdapter(this);

    confirm_dialog_ = new ConfigureProfileManagerDeleteDialog(this);
    connect(confirm_dialog_, &ConfigureProfileManagerDeleteDialog::deleteUser, this,
            &ConfigureProfileManager::DeleteUser);

    AddSearchItem(tr("User Profiles"), tr("Profile Manager"),
                  tr("Add, rename, switch, or delete console user profiles and avatars"));

    SetConfiguration();
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureProfileManager.qml")));
}

ConfigureProfileManager::~ConfigureProfileManager() = default;

void ConfigureProfileManager::SetConfiguration() {
    enabled_ = !system.IsPoweredOn();
    profile_manager.ResetUserSaveFile();
    RefreshProfiles();
    UpdateCurrentUser();
}

void ConfigureProfileManager::ApplyConfiguration() {
    if (!enabled_) {
        return;
    }
}

void ConfigureProfileManager::RefreshProfiles() {
    QVariantList entries;
    const auto users = profile_manager.GetAllUsers();
    for (size_t i = 0; i < users.size(); ++i) {
        const auto& user = users[i];
        if (!user.IsValid()) {
            continue;
        }
        Service::Account::ProfileBase profile{};
        if (!profile_manager.GetProfileBase(user, profile)) {
            continue;
        }

        const auto username = Common::StringFromFixedZeroTerminatedBuffer(
            reinterpret_cast<const char*>(profile.username.data()), profile.username.size());

        QVariantMap item;
        item.insert(QStringLiteral("index"), static_cast<int>(i));
        item.insert(QStringLiteral("username"), QString::fromStdString(username));
        item.insert(QStringLiteral("uuid"),
                    QString::fromStdString(user.FormattedString()));
        item.insert(QStringLiteral("avatar"), StoreAvatar(user));
        entries.push_back(item);
    }

    profiles_ = std::move(entries);
    emit profilesChanged();

    const bool add_enabled =
        profile_manager.GetUserCount() < Service::Account::MAX_USERS;
    if (add_enabled_ != add_enabled) {
        add_enabled_ = add_enabled;
        emit addEnabledChanged();
    }
}

void ConfigureProfileManager::UpdateCurrentUser() {
    const auto count = profile_manager.GetUserCount();
    s32 requested = Settings::values.current_user.GetValue();
    if (requested < 0 || (count > 0 && static_cast<size_t>(requested) >= count)) {
        requested = 0;
        Settings::values.current_user = 0;
    }

    const auto current_user = profile_manager.GetUser(static_cast<size_t>(requested));
    if (!current_user) {
        current_index_ = -1;
        current_username_.clear();
        current_avatar_.clear();
        emit currentUserChanged();
        return;
    }

    current_index_ = requested;
    current_username_ = GetAccountUsername(profile_manager, *current_user);
    current_avatar_ = StoreAvatar(*current_user);
    emit currentUserChanged();
}

QString ConfigureProfileManager::StoreAvatar(const Common::UUID& uuid) {
    const QString key = QStringLiteral("%1-%2")
                            .arg(QString::fromStdString(uuid.FormattedString()))
                            .arg(++avatar_revision_);
    if (avatar_store_ != nullptr) {
        avatar_store_->SetImage(key, GetIcon(uuid));
    }
    return QStringLiteral("image://profiles/%1").arg(key);
}

void ConfigureProfileManager::AttachQmlEngine(QQmlEngine* engine) const {
    if (engine != nullptr && avatar_store_ != nullptr) {
        engine->addImageProvider(QStringLiteral("profiles"),
                                 new ProfileAvatarProvider{avatar_store_});
    }
}

void ConfigureProfileManager::selectProfile(int index) {
    const auto count = profile_manager.GetUserCount();
    if (count == 0) {
        return;
    }
    Settings::values.current_user =
        std::clamp<s32>(index, 0, static_cast<s32>(count - 1));
    UpdateCurrentUser();
}

void ConfigureProfileManager::showProfileMenu(int index, int global_x, int global_y) {
    if (index < 0 || static_cast<size_t>(index) >= profile_manager.GetUserCount()) {
        return;
    }

    QMenu menu(this);
    QAction* edit = menu.addAction(tr("&Edit"));
    QAction* remove = menu.addAction(tr("&Delete"));
    QAction* chosen = QmlMenu::Exec(&menu, QPoint(global_x, global_y), this);

    if (chosen == edit) {
        EditUser(index);
    } else if (chosen == remove) {
        ConfirmDeleteUser(index);
    }
}

void ConfigureProfileManager::saveImage(QPixmap pixmap, Common::UUID uuid) {
    const auto image_path = GetImagePath(uuid);
    if (QFile::exists(image_path) && !QFile::remove(image_path)) {
        QmlMessageBox::warning(
            this, tr("Error deleting image"),
            tr("Error occurred attempting to overwrite previous image at: %1.").arg(image_path));
        return;
    }

    const auto raw_path = QString::fromStdString(Common::FS::PathToUTF8String(
        Common::FS::GetEdenPath(Common::FS::EdenPath::NANDDir) / "system/save/8000000000000010"));
    const QFileInfo raw_info{raw_path};
    if (raw_info.exists() && !raw_info.isDir() && !QFile::remove(raw_path)) {
        QmlMessageBox::warning(this, tr("Error deleting file"),
                               tr("Unable to delete existing file: %1.").arg(raw_path));
        return;
    }

    const QString absolute_dst_path = QFileInfo{image_path}.absolutePath();
    if (!QDir{raw_path}.mkpath(absolute_dst_path)) {
        QmlMessageBox::warning(
            this, tr("Error creating user image directory"),
            tr("Unable to create directory %1 for storing user images.").arg(absolute_dst_path));
        return;
    }

    if (!pixmap.save(image_path, "JPEG", 100)) {
        QmlMessageBox::warning(this, tr("Error saving user image"),
                               tr("Unable to save image to file"));
        return;
    }
}

void ConfigureProfileManager::addUser() {
    NewUserDialog* dialog = new NewUserDialog(window());

    connect(dialog, &NewUserDialog::userAdded, this, [dialog, this](User user) {
        const auto uuid = user.uuid;
        const auto username = user.username;
        const auto pixmap = user.pixmap;

        profile_manager.CreateNewUser(uuid, username.toStdString());
        profile_manager.WriteUserSaveFile();
        saveImage(pixmap, uuid);
        RefreshProfiles();
        UpdateCurrentUser();

        dialog->deleteLater();
    });

    connect(dialog, &QDialog::rejected, dialog, &QObject::deleteLater);

    dialog->show();
}

void ConfigureProfileManager::EditUser(int index) {
    const auto uuid = profile_manager.GetUser(static_cast<size_t>(index));
    if (!uuid) {
        return;
    }

    Service::Account::ProfileBase profile{};
    if (!profile_manager.GetProfileBase(*uuid, profile)) {
        return;
    }

    std::string username;
    username.reserve(32);
    std::ranges::copy_if(profile.username, std::back_inserter(username),
                         [](u8 byte) { return byte != 0; });

    NewUserDialog* dialog = new NewUserDialog(uuid.value(), username, tr("Edit User"), window());

    connect(dialog, &NewUserDialog::userAdded, this, [dialog, uuid, this](User user) {
        const auto uuid_val = uuid.value();
        const auto username_std = user.username.toStdString();
        profile_manager.SetProfileUsername(uuid_val, username_std);
        saveImage(user.pixmap, uuid_val);
        RefreshProfiles();
        UpdateCurrentUser();
        dialog->deleteLater();
    });

    connect(dialog, &QDialog::rejected, dialog, &QObject::deleteLater);
    dialog->show();
}

void ConfigureProfileManager::ConfirmDeleteUser(int index) {
    const auto uuid = profile_manager.GetUser(static_cast<size_t>(index));
    if (!uuid) {
        return;
    }
    const auto username = GetAccountUsername(profile_manager, *uuid);

    confirm_dialog_->SetInfo(username, *uuid, index);
    confirm_dialog_->show();
}

void ConfigureProfileManager::DeleteUser(int index) {
    if (Settings::values.current_user.GetValue() == index) {
        Settings::values.current_user = 0;
    }

    if (!profile_manager.RemoveProfileAtIndex(static_cast<size_t>(index))) {
        return;
    }

    profile_manager.WriteUserSaveFile();
    profile_manager.ResetUserSaveFile();
    RefreshProfiles();
    UpdateCurrentUser();
}

ConfigureProfileManagerDeleteDialog::ConfigureProfileManagerDeleteDialog(QWidget* parent)
    : QmlDialog{parent},
      avatars{new ProfileAvatarProvider{std::make_shared<ProfileAvatarStore>()}} {
    setObjectName(QStringLiteral("profileDeleteDialog"));
    setWindowTitle(tr("Confirm Delete"));
    setSizeGripEnabled(false);
    setMinimumSize(380, 160);
    View()->engine()->addImageProvider(QStringLiteral("deleteavatar"), avatars);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ProfileDeleteConfirm.qml")));
}

ConfigureProfileManagerDeleteDialog::~ConfigureProfileManagerDeleteDialog() = default;

QString ConfigureProfileManagerDeleteDialog::message() const {
    return tr("Delete this user? All of the user's save data will be deleted.");
}

void ConfigureProfileManagerDeleteDialog::SetInfo(const QString& username, const Common::UUID& uuid,
                                                  int index) {
    info_text =
        tr("Name: %1\nUUID: %2").arg(username, QString::fromStdString(uuid.FormattedString()));
    const QString key = QString::number(++revision);
    avatars->SetImage(key, GetIcon(uuid));
    avatar_url = QStringLiteral("image://deleteavatar/%1").arg(key);
    m_index = index;
    emit infoChanged();
}

void ConfigureProfileManagerDeleteDialog::confirm() {
    close();
    emit deleteUser(m_index);
}
