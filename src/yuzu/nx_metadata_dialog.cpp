// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/nx_metadata_dialog.h"

#include <algorithm>
#include <array>

#include <QBuffer>
#include <QFileDialog>
#include <QImageReader>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QUrl>
#include <QVariantMap>

#include "yuzu/util/image_store_provider.h"
#include "yuzu/util/image_tools.h"
#include "yuzu/util/qml_message_box.h"

namespace {

constexpr std::array<int, 3> IconSizes{256, 512, 1024};

QByteArray EncodeIcon(const QImage& source, const QRect& crop, int size) {
    const QImage scaled =
        source.copy(crop).scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QImage flat(size, size, QImage::Format_RGB32);
    flat.fill(Qt::black);
    QPainter painter(&flat);
    painter.drawImage(0, 0, scaled);
    painter.end();
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!flat.save(&buffer, "JPEG", 92)) {
        return {};
    }
    return bytes;
}

QImage LoadIcon(const std::vector<u8>& bytes, const char* format) {
    QImage image;
    image.loadFromData(bytes.data(), static_cast<int>(bytes.size()), format);
    return image;
}

}

IconCropDialog::IconCropDialog(const QImage& image_, QWidget* parent)
    : QmlDialog(parent), image{image_} {
    setObjectName(QStringLiteral("iconCropDialog"));
    setWindowTitle(tr("Crop Icon"));
    side = std::min(image.width(), image.height());
    center = QPointF(image.width() / 2.0, image.height() / 2.0);
    auto* images = new ImageStoreProvider;
    images->Set(QStringLiteral("source"), image);
    View()->engine()->addImageProvider(QStringLiteral("crop"), images);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/IconCrop.qml")});
}

IconCropDialog::~IconCropDialog() = default;

std::optional<QRect> IconCropDialog::Choose(const QImage& image, QWidget* parent) {
    IconCropDialog dialog{image, parent};
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return dialog.Selection();
}

QRect IconCropDialog::Selection() const {
    const int s = static_cast<int>(side);
    const int x = std::clamp(static_cast<int>(center.x() - side / 2.0), 0, image.width() - s);
    const int y = std::clamp(static_cast<int>(center.y() - side / 2.0), 0, image.height() - s);
    return QRect(x, y, s, s);
}

void IconCropDialog::moveBy(double dx, double dy) {
    center += QPointF(dx, dy);
    Clamp();
}

void IconCropDialog::centerAt(double x, double y) {
    center = QPointF(x, y);
    Clamp();
}

void IconCropDialog::setZoom(int percent) {
    side = std::min(image.width(), image.height()) * 100.0 / std::clamp(percent, 100, 400);
    Clamp();
}

void IconCropDialog::Clamp() {
    center.setX(std::clamp(center.x(), side / 2.0, image.width() - side / 2.0));
    center.setY(std::clamp(center.y(), side / 2.0, image.height() - side / 2.0));
    emit selectionChanged();
}

NxMetadataDialog::NxMetadataDialog(QWidget* parent, const QString& title_,
                                   const QString& shown_title, const QString& shown_publisher,
                                   const std::vector<u8>& current_icon,
                                   const std::vector<u8>& original_icon)
    : QmlDialog(parent), title{title_}, name_text{shown_title}, publisher_text{shown_publisher},
      current_icon_bytes{current_icon}, original_icon_bytes{original_icon},
      images{new ImageStoreProvider} {
    setObjectName(QStringLiteral("nxMetadataDialog"));
    setWindowTitle(title);
    View()->engine()->addImageProvider(QStringLiteral("nxicon"), images);

    if (!original_icon.empty()) {
        original = LoadIcon(original_icon, "JPEG");
        if (original.isNull()) {
            original = LoadIcon(original_icon, "PNG");
        }
    }
    ShowIcon(LoadIcon(current_icon, nullptr));
    LoadQml(QUrl{QStringLiteral("qrc:/qml/NxMetadata.qml")});
    resize(520, height());
}

NxMetadataDialog::~NxMetadataDialog() = default;

void NxMetadataDialog::setName(const QString& value) {
    if (name_text == value) {
        return;
    }
    name_text = value;
    emit nameChanged();
}

void NxMetadataDialog::setPublisher(const QString& value) {
    if (publisher_text == value) {
        return;
    }
    publisher_text = value;
    emit publisherChanged();
}

QVariantList NxMetadataDialog::sizes() const {
    return {
        QVariantMap{{QStringLiteral("text"), tr("256 x 256 (default)")}},
        QVariantMap{{QStringLiteral("text"), tr("512 x 512")}},
        QVariantMap{{QStringLiteral("text"), tr("1024 x 1024")}},
    };
}

void NxMetadataDialog::setSizeIndex(int value) {
    value = std::clamp(value, 0, static_cast<int>(IconSizes.size()) - 1);
    if (size_index == value) {
        return;
    }
    size_index = value;
    Encode();
    emit iconChanged();
}

QString NxMetadataDialog::droppedImage(const QVariant& urls) const {
    return ImageTools::DroppedImagePath(urls);
}

void NxMetadataDialog::ShowIcon(const QImage& image) {
    has_icon = !image.isNull();
    images->Set(QStringLiteral("icon"), ImageTools::RoundedImage(image, 256, 1.0 / 8.0));
    ++icon_revision;
    emit iconChanged();
}

void NxMetadataDialog::Encode() {
    if (source.isNull()) {
        return;
    }
    new_icon = EncodeIcon(source, crop, IconSizes[static_cast<std::size_t>(size_index)]);
    if (new_icon.isEmpty()) {
        QmlMessageBox::warning(this, title, tr("This image cannot be converted."));
        return;
    }
    ShowIcon(source.copy(crop));
}

void NxMetadataDialog::useImage(const QString& path) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QImage image = reader.read();
    if (image.isNull()) {
        QmlMessageBox::warning(this, title, tr("This image cannot be read."));
        return;
    }
    const auto selection = IconCropDialog::Choose(image, this);
    if (!selection) {
        return;
    }
    source = image;
    crop = *selection;
    Encode();
    emit iconChanged();
}

void NxMetadataDialog::browse() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Choose Image"), {}, tr("Images (*.png *.jpg *.jpeg *.bmp *.webp *.gif)"));
    if (!path.isEmpty()) {
        useImage(path);
    }
}

void NxMetadataDialog::restoreOriginal() {
    if (original.isNull()) {
        return;
    }
    source = {};
    new_icon = original_icon_bytes == current_icon_bytes
                   ? QByteArray{}
                   : QByteArray(reinterpret_cast<const char*>(original_icon_bytes.data()),
                                static_cast<qsizetype>(original_icon_bytes.size()));
    ShowIcon(original);
}
