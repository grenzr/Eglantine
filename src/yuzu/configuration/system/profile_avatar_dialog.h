// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QColor>
#include <QPixmap>
#include <QVector>

#include "yuzu/util/qml_dialog.h"

class ImageStoreProvider;

class ProfileAvatarDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(int count READ count NOTIFY avatarsChanged)
    Q_PROPERTY(int revision READ revision NOTIFY avatarsChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(QColor backgroundColor READ backgroundColor NOTIFY avatarsChanged)

public:
    explicit ProfileAvatarDialog(QWidget* parent);
    ~ProfileAvatarDialog() override;

    void LoadImages(const QVector<QPixmap>& avatar_images);
    bool AreImagesLoaded() const;
    QPixmap GetSelectedAvatar();

    [[nodiscard]] int count() const {
        return static_cast<int>(avatar_image_store.size());
    }
    [[nodiscard]] int revision() const {
        return revision_;
    }
    [[nodiscard]] int currentIndex() const {
        return current_index_;
    }
    void setCurrentIndex(int index);
    [[nodiscard]] QColor backgroundColor() const {
        return avatar_bg_color;
    }

    Q_INVOKABLE void chooseBackgroundColor();

signals:
    void avatarsChanged();
    void currentIndexChanged();

private:
    void SetBackgroundColor(const QColor& color);
    QPixmap CreateAvatar(const QPixmap& avatar);
    void RefreshAvatars();

    QVector<QPixmap> avatar_image_store;
    QColor avatar_bg_color;
    ImageStoreProvider* images_;
    int revision_{};
    int current_index_{-1};
};
