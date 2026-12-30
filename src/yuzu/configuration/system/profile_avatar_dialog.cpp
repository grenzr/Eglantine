// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "profile_avatar_dialog.h"

#include <QColorDialog>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QUrl>

#include "yuzu/util/image_store_provider.h"

ProfileAvatarDialog::ProfileAvatarDialog(QWidget* parent)
    : QmlDialog{parent}, images_{new ImageStoreProvider} {
    setObjectName(QStringLiteral("profileAvatarDialog"));
    setWindowTitle(tr("Select Firmware Avatar"));
    View()->engine()->addImageProvider(QStringLiteral("avatars"), images_);
    SetBackgroundColor(Qt::white);
    Expose(QStringLiteral("avatars"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ProfileAvatar.qml")});
}

ProfileAvatarDialog::~ProfileAvatarDialog() = default;

void ProfileAvatarDialog::SetBackgroundColor(const QColor& color) {
    avatar_bg_color = color;
}

void ProfileAvatarDialog::chooseBackgroundColor() {
    const auto new_color = QColorDialog::getColor(avatar_bg_color, this);
    if (new_color.isValid()) {
        SetBackgroundColor(new_color);
        RefreshAvatars();
    }
}

QPixmap ProfileAvatarDialog::CreateAvatar(const QPixmap& avatar) {
    QPixmap output(avatar.size());
    output.fill(avatar_bg_color);

    QPixmap shadow_pixmap = avatar.transformed(QTransform::fromScale(1.04, 1.04));
    QPainter shadow_painter(&shadow_pixmap);
    shadow_painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    shadow_painter.fillRect(shadow_pixmap.rect(), Qt::black);
    shadow_painter.end();

    QPainter painter(&output);
    painter.setOpacity(0.10);
    painter.drawPixmap(0, 0, shadow_pixmap);
    painter.setOpacity(1.0);
    painter.drawPixmap(0, 0, avatar);
    painter.end();

    return output;
}

void ProfileAvatarDialog::RefreshAvatars() {
    images_->Clear();
    for (int i = 0; i < avatar_image_store.size(); ++i) {
        images_->Set(QString::number(i),
                     CreateAvatar(avatar_image_store[i])
                         .scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                         .toImage());
    }
    ++revision_;
    emit avatarsChanged();
}

void ProfileAvatarDialog::LoadImages(const QVector<QPixmap>& avatar_images) {
    avatar_image_store = avatar_images;
    setCurrentIndex(-1);
    RefreshAvatars();
}

bool ProfileAvatarDialog::AreImagesLoaded() const {
    return !avatar_image_store.isEmpty();
}

QPixmap ProfileAvatarDialog::GetSelectedAvatar() {
    if (current_index_ < 0 || current_index_ >= avatar_image_store.size()) {
        return {};
    }
    return CreateAvatar(avatar_image_store[current_index_]);
}

void ProfileAvatarDialog::setCurrentIndex(int index) {
    if (index < -1 || index >= avatar_image_store.size()) {
        index = -1;
    }
    if (current_index_ == index) {
        return;
    }
    current_index_ = index;
    emit currentIndexChanged();
}
