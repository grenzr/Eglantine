// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <vector>

#include <QByteArray>
#include <QImage>
#include <QPointF>
#include <QRect>
#include <QString>
#include <QVariant>
#include <QVariantList>

#include "common/common_types.h"
#include "yuzu/util/qml_dialog.h"

class ImageStoreProvider;

class IconCropDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(int imageWidth READ imageWidth CONSTANT)
    Q_PROPERTY(int imageHeight READ imageHeight CONSTANT)
    Q_PROPERTY(QRect selection READ Selection NOTIFY selectionChanged)

public:
    IconCropDialog(const QImage& image, QWidget* parent);
    ~IconCropDialog() override;

    static std::optional<QRect> Choose(const QImage& image, QWidget* parent);

    [[nodiscard]] QRect Selection() const;
    [[nodiscard]] int imageWidth() const {
        return image.width();
    }
    [[nodiscard]] int imageHeight() const {
        return image.height();
    }

    Q_INVOKABLE void moveBy(double dx, double dy);
    Q_INVOKABLE void centerAt(double x, double y);
    Q_INVOKABLE void setZoom(int percent);

signals:
    void selectionChanged();

private:
    void Clamp();

    QImage image;
    double side = 0.0;
    QPointF center;
};

class NxMetadataDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
    Q_PROPERTY(QString publisher READ publisher WRITE setPublisher NOTIFY publisherChanged)
    Q_PROPERTY(bool hasIcon READ hasIcon NOTIFY iconChanged)
    Q_PROPERTY(int iconRevision READ iconRevision NOTIFY iconChanged)
    Q_PROPERTY(bool sizeEnabled READ sizeEnabled NOTIFY iconChanged)
    Q_PROPERTY(QVariantList sizes READ sizes CONSTANT)
    Q_PROPERTY(int sizeIndex READ sizeIndex WRITE setSizeIndex NOTIFY iconChanged)
    Q_PROPERTY(bool hasOriginal READ hasOriginal CONSTANT)

public:
    NxMetadataDialog(QWidget* parent, const QString& title, const QString& shown_title,
                     const QString& shown_publisher, const std::vector<u8>& current_icon,
                     const std::vector<u8>& original_icon);
    ~NxMetadataDialog() override;

    [[nodiscard]] QString Name() const {
        return name_text.trimmed();
    }
    [[nodiscard]] QString Publisher() const {
        return publisher_text.trimmed();
    }
    [[nodiscard]] QByteArray NewIcon() const {
        return new_icon;
    }

    [[nodiscard]] QString name() const {
        return name_text;
    }
    void setName(const QString& value);
    [[nodiscard]] QString publisher() const {
        return publisher_text;
    }
    void setPublisher(const QString& value);
    [[nodiscard]] bool hasIcon() const {
        return has_icon;
    }
    [[nodiscard]] int iconRevision() const {
        return icon_revision;
    }
    [[nodiscard]] bool sizeEnabled() const {
        return !source.isNull();
    }
    [[nodiscard]] QVariantList sizes() const;
    [[nodiscard]] int sizeIndex() const {
        return size_index;
    }
    void setSizeIndex(int value);
    [[nodiscard]] bool hasOriginal() const {
        return !original.isNull();
    }

    Q_INVOKABLE void browse();
    Q_INVOKABLE void useImage(const QString& path);
    Q_INVOKABLE void restoreOriginal();
    Q_INVOKABLE QString droppedImage(const QVariant& urls) const;

signals:
    void nameChanged();
    void publisherChanged();
    void iconChanged();

private:
    void Encode();
    void ShowIcon(const QImage& image);

    QString title;
    QString name_text;
    QString publisher_text;
    std::vector<u8> current_icon_bytes;
    std::vector<u8> original_icon_bytes;
    QImage original;
    QImage source;
    QRect crop;
    QByteArray new_icon;
    ImageStoreProvider* images;
    int size_index{};
    int icon_revision{};
    bool has_icon{};
};
