// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QCoreApplication>
#include <QKeyEvent>
#include <QPixmap>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickWidget>
#include <QUrl>
#include <QVariantMap>
#include "common/fs/path_util.h"
#include "common/string_util.h"
#include "core/constants.h"
#include "core/core.h"
#include "core/hle/service/acc.h"
#include "yuzu/applets/qt_profile_select.h"
#include "yuzu/main_window.h"
#include "yuzu/util/controller_navigation.h"

namespace {
QString GetImagePath(const QString& formatted_uuid) {
    const auto path =
        Common::FS::GetEdenPath(Common::FS::EdenPath::NANDDir) /
        fmt::format("system/save/8000000000000010/su/avators/{}.jpg", formatted_uuid.toStdString());
    return QString::fromStdString(Common::FS::PathToUTF8String(path));
}

class ProfileAvatarProvider final : public QQuickImageProvider {
public:
    ProfileAvatarProvider() : QQuickImageProvider{QQuickImageProvider::Pixmap} {}

    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requested) override {
        QPixmap icon{GetImagePath(id)};
        if (!icon) {
            icon = QPixmap{64, 64};
            icon.fill(Qt::black);
            icon.loadFromData(Core::Constants::ACCOUNT_BACKUP_JPEG.data(),
                              static_cast<u32>(Core::Constants::ACCOUNT_BACKUP_JPEG.size()));
        }
        const QSize target =
            requested.isValid() && !requested.isEmpty() ? requested : QSize{64, 64};
        icon = icon.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (size) {
            *size = icon.size();
        }
        return icon;
    }
};
}

QtProfileSelectionDialog::QtProfileSelectionDialog(
    Core::System& system, QWidget* parent,
    const Core::Frontend::ProfileSelectParameters& parameters)
    : QmlDialog(parent), profile_manager{system.GetProfileManager()} {
    setObjectName(QStringLiteral("profileSelectionDialog"));
    controller_navigation = new ControllerNavigation(system.HIDCore(), this);

    connect(controller_navigation, &ControllerNavigation::TriggerKeyboardEvent, this,
            [this](Qt::Key key) {
                if (!this->isActiveWindow()) {
                    return;
                }
                QCoreApplication::postEvent(View(),
                                            new QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier));
            });

    const auto& profiles = profile_manager.GetAllUsers();
    int index = 0;
    for (const auto& user : profiles) {
        Service::Account::ProfileBase profile{};
        if (!profile_manager.GetProfileBase(user, profile)) {
            continue;
        }

        const auto username = Common::StringFromFixedZeroTerminatedBuffer(
            reinterpret_cast<const char*>(profile.username.data()), profile.username.size());

        QVariantMap entry;
        entry.insert(QStringLiteral("index"), index++);
        entry.insert(QStringLiteral("name"), QString::fromStdString(username));
        entry.insert(QStringLiteral("uuid"), QString::fromStdString(user.FormattedString()));
        entry.insert(QStringLiteral("text"),
                     tr("%1\n%2", "%1 is the profile username, %2 is the formatted UUID (e.g. "
                                  "00112233-4455-6677-8899-AABBCCDDEEFF))")
                         .arg(QString::fromStdString(username),
                              QString::fromStdString(user.FormattedString())));
        users_.append(entry);
    }

    SetWindowTitle(parameters);
    SetDialogPurpose(parameters);

    View()->engine()->addImageProvider(QStringLiteral("profileavatar"), new ProfileAvatarProvider);
    Expose(QStringLiteral("profiles"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ProfileSelect.qml")});
    resize(550, 400);
}

QtProfileSelectionDialog::~QtProfileSelectionDialog() {
    controller_navigation->UnloadController();
}

int QtProfileSelectionDialog::exec() {
    if (profile_manager.GetUserCount() == 1) {
        user_index = 0;
        return QDialog::Accepted;
    }
    return QDialog::exec();
}

void QtProfileSelectionDialog::accept() {
    QDialog::accept();
}

void QtProfileSelectionDialog::reject() {
    user_index = 0;
    QDialog::reject();
}

int QtProfileSelectionDialog::GetIndex() const {
    return user_index;
}

void QtProfileSelectionDialog::setCurrentIndex(int index) {
    if (index < 0 || index >= users_.size() || index == user_index) {
        return;
    }
    user_index = index;
    emit currentIndexChanged();
}

void QtProfileSelectionDialog::SetWindowTitle(
    const Core::Frontend::ProfileSelectParameters& parameters) {
    using Service::AM::Frontend::UiMode;
    switch (parameters.mode) {
    case UiMode::UserCreator:
    case UiMode::UserCreatorForStarter:
        setWindowTitle(tr("Profile Creator"));
        return;
    case UiMode::EnsureNetworkServiceAccountAvailable:
        setWindowTitle(tr("Profile Selector"));
        return;
    case UiMode::UserIconEditor:
        setWindowTitle(tr("Profile Icon Editor"));
        return;
    case UiMode::UserNicknameEditor:
        setWindowTitle(tr("Profile Nickname Editor"));
        return;
    case UiMode::NintendoAccountAuthorizationRequestContext:
    case UiMode::IntroduceExternalNetworkServiceAccount:
    case UiMode::IntroduceExternalNetworkServiceAccountForRegistration:
    case UiMode::NintendoAccountNnidLinker:
    case UiMode::LicenseRequirementsForNetworkService:
    case UiMode::LicenseRequirementsForNetworkServiceWithUserContextImpl:
    case UiMode::UserCreatorForImmediateNaLoginTest:
    case UiMode::UserQualificationPromoter:
    case UiMode::UserSelector:
    default:
        setWindowTitle(tr("Profile Selector"));
    }
}

void QtProfileSelectionDialog::SetDialogPurpose(
    const Core::Frontend::ProfileSelectParameters& parameters) {
    using Service::AM::Frontend::UserSelectionPurpose;

    switch (parameters.purpose) {
    case UserSelectionPurpose::GameCardRegistration:
        instruction_ = tr("Who will receive the points?");
        return;
    case UserSelectionPurpose::EShopLaunch:
        instruction_ = tr("Who is using Nintendo eShop?");
        return;
    case UserSelectionPurpose::EShopItemShow:
        instruction_ = tr("Who is making this purchase?");
        return;
    case UserSelectionPurpose::PicturePost:
        instruction_ = tr("Who is posting?");
        return;
    case UserSelectionPurpose::NintendoAccountLinkage:
        instruction_ = tr("Select a user to link to a Nintendo Account.");
        return;
    case UserSelectionPurpose::SettingsUpdate:
        instruction_ = tr("Change settings for which user?");
        return;
    case UserSelectionPurpose::SaveDataDeletion:
        instruction_ = tr("Format data for which user?");
        return;
    case UserSelectionPurpose::UserMigration:
        instruction_ = tr("Which user will be transferred to another console?");
        return;
    case UserSelectionPurpose::SaveDataTransfer:
        instruction_ = tr("Send save data for which user?");
        return;
    case UserSelectionPurpose::General:
    default:
        instruction_ = tr("Select a user:");
        return;
    }
}

QtProfileSelector::QtProfileSelector(MainWindow& parent) {
    connect(this, &QtProfileSelector::MainWindowSelectProfile, &parent,
            &MainWindow::ProfileSelectorSelectProfile, Qt::QueuedConnection);
    connect(this, &QtProfileSelector::MainWindowRequestExit, &parent,
            &MainWindow::ProfileSelectorRequestExit, Qt::QueuedConnection);
    connect(&parent, &MainWindow::ProfileSelectorFinishedSelection, this,
            &QtProfileSelector::MainWindowFinishedSelection, Qt::DirectConnection);
}

QtProfileSelector::~QtProfileSelector() = default;

void QtProfileSelector::Close() const {
    callback = {};
    emit MainWindowRequestExit();
}

void QtProfileSelector::SelectProfile(
    SelectProfileCallback callback_,
    const Core::Frontend::ProfileSelectParameters& parameters) const {
    callback = std::move(callback_);
    emit MainWindowSelectProfile(parameters);
}

void QtProfileSelector::MainWindowFinishedSelection(std::optional<Common::UUID> uuid) {
    if (callback) {
        callback(uuid);
    }
}
