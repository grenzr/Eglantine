// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <vector>

#include <QPixmap>
#include <QString>

#include "common/uuid.h"
#include "core/file_sys/vfs/vfs_types.h"
#include "yuzu/util/qml_dialog.h"

class ProfileAvatarDialog;
class ImageStoreProvider;

struct User {
    QString username;
    Common::UUID uuid;
    QPixmap pixmap;
};

class NewUserDialog : public QmlDialog {
    Q_OBJECT
    Q_PROPERTY(bool isDefaultAvatar READ isDefaultAvatar WRITE setIsDefaultAvatar NOTIFY
                   isDefaultAvatarChanged FINAL)
    Q_PROPERTY(QString uuid READ uuid WRITE setUuid NOTIFY userChanged)
    Q_PROPERTY(QString username READ username WRITE setUsername NOTIFY userChanged)
    Q_PROPERTY(bool editing READ editing CONSTANT)
    Q_PROPERTY(bool uuidValid READ uuidValid NOTIFY userChanged)
    Q_PROPERTY(bool usernameValid READ usernameValid NOTIFY userChanged)
    Q_PROPERTY(QString uuidToolTip READ uuidToolTip NOTIFY userChanged)
    Q_PROPERTY(QString usernameToolTip READ usernameToolTip NOTIFY userChanged)
    Q_PROPERTY(QString imageSource READ imageSource NOTIFY imageChanged)

public:
    explicit NewUserDialog(QWidget* parent = nullptr);
    explicit NewUserDialog(Common::UUID uuid, const std::string& username, const QString& title,
                           QWidget* parent = nullptr);
    ~NewUserDialog() override;

    bool isDefaultAvatar() const;
    void setIsDefaultAvatar(bool newIsDefaultAvatar);

    [[nodiscard]] QString uuid() const {
        return uuid_text;
    }
    void setUuid(const QString& text);
    [[nodiscard]] QString username() const {
        return username_text;
    }
    void setUsername(const QString& text);
    [[nodiscard]] bool editing() const {
        return m_editing;
    }
    [[nodiscard]] bool uuidValid() const;
    [[nodiscard]] bool usernameValid() const;
    [[nodiscard]] QString uuidToolTip() const;
    [[nodiscard]] QString usernameToolTip() const;
    [[nodiscard]] QString imageSource() const;

    static QString GetImagePath(const Common::UUID& uuid);
    static QPixmap GetIcon(const Common::UUID& uuid);
    static QPixmap DefaultAvatar();

private:
    QPixmap m_pixmap;
    QString uuid_text;
    QString username_text;
    ImageStoreProvider* images;
    int image_revision{};

    ProfileAvatarDialog* avatar_dialog;

    bool m_isDefaultAvatar = true;
    bool m_editing = false;

    void setup(Common::UUID uuid, const std::string& username, const QString& title);
    bool LoadAvatarData();
    std::vector<uint8_t> DecompressYaz0(const FileSys::VirtualFile& file);
    [[nodiscard]] bool UsernameShapeValid() const;

public slots:
    void setImage(const QPixmap& pixmap);
    void selectImage();
    void setAvatar();

    void revertImage();

    void generateUUID();

    void dispatchUser();

signals:
    void isDefaultAvatarChanged(bool isDefaultAvatar);
    void userAdded(User user);
    void userChanged();
    void imageChanged();
};
