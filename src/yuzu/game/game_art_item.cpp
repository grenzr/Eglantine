// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/game/game_art_item.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include <QGuiApplication>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmapCache>
#include <QPolygonF>

#include "yuzu/game/home_background.h"

namespace GameArt {

QPixmap PlatformBorderPixmap(bool is_switch2, int size, qreal dpr) {
    const QString key = QStringLiteral("eglantine-border-%1-%2-%3")
                            .arg(is_switch2 ? QStringLiteral("switch2") : QStringLiteral("switch1"))
                            .arg(size)
                            .arg(dpr);
    QPixmap border;
    if (QPixmapCache::find(key, &border)) {
        return border;
    }
    border.load(is_switch2 ? QStringLiteral(":/game_borders/switch2.png")
                           : QStringLiteral(":/game_borders/switch1.png"));
    if (border.isNull()) {
        return border;
    }
    const int pixels = std::max(1, qRound(size * dpr));
    border = border.scaled(pixels, pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    border.setDevicePixelRatio(dpr);
    QPixmapCache::insert(key, border);
    return border;
}

QPixmap CartridgePixmap(int height_px, qreal dpr) {
    const int bucket = std::max(32, (std::max(1, height_px) + 31) / 32 * 32);
    const QString key = QStringLiteral("eglantine-cartridge-%1-%2").arg(bucket).arg(dpr);
    QPixmap cartridge;
    if (QPixmapCache::find(key, &cartridge)) {
        return cartridge;
    }
    QImageReader reader(QStringLiteral(":/game_borders/game_cartridge.svg"));
    reader.setScaledSize(QSize(qRound(bucket * CartridgeAspect * dpr), qRound(bucket * dpr)));
    const QImage image = reader.read();
    if (image.isNull()) {
        return {};
    }
    cartridge = QPixmap::fromImage(image);
    QPixmapCache::insert(key, cartridge);
    return cartridge;
}

QRectF CartridgeLabelRect(const QRectF& cartridge_rect) {
    const qreal sx = cartridge_rect.width() / CartridgeBase.width();
    const qreal sy = cartridge_rect.height() / CartridgeBase.height();
    return {cartridge_rect.left() + CartridgeLabel.x() * sx,
            cartridge_rect.top() + CartridgeLabel.y() * sy, CartridgeLabel.width() * sx,
            CartridgeLabel.height() * sy};
}

QRectF CartridgeBodyRect(const QRectF& cartridge_rect) {
    const qreal sx = cartridge_rect.width() / CartridgeBase.width();
    const qreal sy = cartridge_rect.height() / CartridgeBase.height();
    return {cartridge_rect.left() + CartridgeBody.x() * sx,
            cartridge_rect.top() + CartridgeBody.y() * sy, CartridgeBody.width() * sx,
            CartridgeBody.height() * sy};
}

void DrawCoverCropped(QPainter& painter, const QPixmap& pixmap, const QRectF& target) {
    if (pixmap.isNull() || target.isEmpty()) {
        return;
    }
    const qreal scale =
        std::max(target.width() / pixmap.width(), target.height() / pixmap.height());
    const qreal src_w = target.width() / scale;
    const qreal src_h = target.height() / scale;
    const QRectF source((pixmap.width() - src_w) / 2, (pixmap.height() - src_h) / 2, src_w,
                        src_h);
    painter.drawPixmap(target, pixmap, source);
}

QPixmap IconShadow(const QSize& icon_size, qreal dpr) {
    const QString key = QStringLiteral("eglantine-icon-shadow-%1x%2-%3")
                            .arg(icon_size.width())
                            .arg(icon_size.height())
                            .arg(dpr);
    QPixmap shadow;
    if (QPixmapCache::find(key, &shadow)) {
        return shadow;
    }
    const QSize extent(icon_size.width() + 2 * ShadowSpread,
                       icon_size.height() + 2 * ShadowSpread + ShadowShift);
    shadow = QPixmap(extent * dpr);
    shadow.setDevicePixelRatio(dpr);
    shadow.fill(Qt::transparent);
    QPainter painter(&shadow);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 14));
    const qreal icon_radius = icon_size.width() * 0.08;
    for (int spread = 1; spread <= ShadowSpread; ++spread) {
        const QRectF rect(ShadowSpread - spread, ShadowSpread - spread + ShadowShift,
                          icon_size.width() + spread * 2, icon_size.height() + spread * 2);
        painter.drawRoundedRect(rect, icon_radius + spread, icon_radius + spread);
    }
    painter.end();
    QPixmapCache::insert(key, shadow);
    return shadow;
}

}

namespace {

QPolygonF StarPolygon(const QPointF& center, qreal radius) {
    QPolygonF polygon;
    for (int i = 0; i < 10; ++i) {
        const qreal r = i % 2 == 0 ? radius : radius * 0.45;
        const qreal angle = -std::numbers::pi / 2 + i * std::numbers::pi / 5;
        polygon << QPointF(center.x() + r * std::cos(angle), center.y() + r * std::sin(angle));
    }
    return polygon;
}

}

GameArtItem::GameArtItem(QQuickItem* parent) : QQuickPaintedItem{parent} {
    setAntialiasing(true);
}

bool GameArtItem::hasImage() const {
    return !Source().isNull();
}

QPixmap GameArtItem::Source() const {
    return file_path_.isEmpty() ? pixmap_ : thumbnail_;
}

void GameArtItem::setIcon(const QVariant& icon) {
    QPixmap pixmap = icon.value<QPixmap>();
    if (pixmap.isNull() && icon.canConvert<QImage>()) {
        pixmap = QPixmap::fromImage(icon.value<QImage>());
    }
    if (pixmap.cacheKey() == pixmap_.cacheKey() && pixmap.isNull() == pixmap_.isNull()) {
        return;
    }
    icon_ = icon;
    pixmap_ = pixmap;
    downscaled_ = {};
    emit iconChanged();
    update();
}

void GameArtItem::setFilePath(const QString& path) {
    if (file_path_ == path) {
        return;
    }
    file_path_ = path;
    LoadThumbnail();
    emit filePathChanged();
    emit iconChanged();
    update();
}

void GameArtItem::LoadThumbnail() {
    thumbnail_ = {};
    if (file_path_.isEmpty()) {
        return;
    }
    const QSize target = boundingRect().size().toSize().expandedTo(QSize(1, 1));
    const QString key = QStringLiteral("eglantine-thumbnail-%1-%2x%3")
                            .arg(file_path_)
                            .arg(target.width())
                            .arg(target.height());
    if (QPixmapCache::find(key, &thumbnail_)) {
        return;
    }
    const QImage image = HomeBackground::LoadThumbnail(file_path_, target);
    if (!image.isNull()) {
        thumbnail_ = QPixmap::fromImage(image);
        QPixmapCache::insert(key, thumbnail_);
    }
}

void GameArtItem::geometryChange(const QRectF& new_geometry, const QRectF& old_geometry) {
    QQuickPaintedItem::geometryChange(new_geometry, old_geometry);
    if (!file_path_.isEmpty() && new_geometry.size() != old_geometry.size()) {
        LoadThumbnail();
        emit iconChanged();
    }
    update();
}

void GameArtItem::setStyle(int style) {
    if (style_ != style) {
        style_ = style;
        emit appearanceChanged();
        update();
    }
}

void GameArtItem::setRadius(qreal radius) {
    if (!qFuzzyCompare(radius_, radius)) {
        radius_ = radius;
        emit appearanceChanged();
        update();
    }
}

void GameArtItem::setPlatformBorder(bool border) {
    if (platform_border_ != border) {
        platform_border_ = border;
        emit appearanceChanged();
        update();
    }
}

void GameArtItem::setSwitch2(bool switch2) {
    if (switch2_ != switch2) {
        switch2_ = switch2;
        emit appearanceChanged();
        update();
    }
}

void GameArtItem::setShadow(bool shadow) {
    if (shadow_ != shadow) {
        shadow_ = shadow;
        emit appearanceChanged();
        update();
    }
}

void GameArtItem::setSelected(bool selected) {
    if (selected_ != selected) {
        selected_ = selected;
        emit appearanceChanged();
        update();
    }
}

void GameArtItem::setStar(bool star) {
    if (star_ != star) {
        star_ = star;
        emit appearanceChanged();
        update();
    }
}

void GameArtItem::setCoverDownscale(int size) {
    if (cover_downscale_ != size) {
        cover_downscale_ = size;
        downscaled_ = {};
        emit appearanceChanged();
        update();
    }
}

void GameArtItem::setRevision(int revision) {
    if (revision_ != revision) {
        revision_ = revision;
        emit appearanceChanged();
        update();
    }
}

void GameArtItem::paint(QPainter* painter) {
    const QPixmap source = Source();
    if (source.isNull()) {
        return;
    }
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    QRectF content = boundingRect();
    if (shadow_) {
        content.adjust(GameArt::ShadowSpread, GameArt::ShadowSpread, -GameArt::ShadowSpread,
                       -GameArt::ShadowSpread - GameArt::ShadowShift);
    }
    if (content.isEmpty()) {
        return;
    }
    const QColor highlight = QGuiApplication::palette().color(QPalette::Highlight);

    switch (style_) {
    case Cartridge: {
        const QPixmap frame = GameArt::CartridgePixmap(qRound(content.height()), dpr);
        if (frame.isNull()) {
            return;
        }
        if (shadow_) {
            const QRect shadow_rect = content.toAlignedRect();
            painter->drawPixmap(shadow_rect.topLeft() -
                                    QPoint(GameArt::ShadowSpread, GameArt::ShadowSpread),
                                GameArt::IconShadow(shadow_rect.size(), dpr));
        }
        painter->drawPixmap(content, frame, QRectF(0, 0, frame.width(), frame.height()));
        const QRectF label = GameArt::CartridgeLabelRect(content);
        painter->save();
        QPainterPath label_clip;
        label_clip.addRoundedRect(label, label.width() * 0.04, label.width() * 0.04);
        painter->setClipPath(label_clip);
        GameArt::DrawCoverCropped(*painter, source, label);
        painter->restore();
        if (selected_) {
            const qreal ring_radius = content.width() * 0.06;
            painter->setPen(QPen(highlight, 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(content.adjusted(-1, -1, 1, 1), ring_radius, ring_radius);
        }
        break;
    }
    case Cover: {
        QPixmap shown = source;
        if (cover_downscale_ > 0) {
            if (downscaled_.isNull()) {
                downscaled_ = QPixmap::fromImage(source.toImage().scaled(
                    cover_downscale_, cover_downscale_, Qt::IgnoreAspectRatio,
                    Qt::SmoothTransformation));
            }
            shown = downscaled_;
        }
        painter->save();
        if (radius_ > 0) {
            QPainterPath clip;
            clip.addRoundedRect(content, radius_, radius_);
            painter->setClipPath(clip);
        }
        GameArt::DrawCoverCropped(*painter, shown, content);
        painter->restore();
        break;
    }
    case TreeIcon: {
        const qreal corner = radius_ >= 0 ? radius_ : 6.0;
        QPainterPath clip;
        clip.addRoundedRect(content, corner, corner);
        QPainterPath right_corners;
        right_corners.addRect(
            QRectF(content.right() - corner, content.top(), corner, content.height()));
        clip = clip.united(right_corners);
        painter->save();
        painter->setClipPath(clip, Qt::IntersectClip);
        painter->drawPixmap(content.toRect(), source);
        painter->restore();
        if (star_) {
            const qreal size = std::min(content.width(), content.height());
            const qreal star_radius = std::clamp(size * 0.16, 6.0, 10.0);
            const QPointF center(content.left() + star_radius + 3,
                                 content.top() + star_radius + 3);
            painter->setPen(
                QPen(QColor(0, 0, 0, 110), 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(QColor(0xf5, 0xc5, 0x18));
            painter->drawPolygon(StarPolygon(center, star_radius));
        }
        break;
    }
    case Plain: {
        QSizeF scaled = source.size() / source.devicePixelRatio();
        scaled.scale(content.size(), Qt::KeepAspectRatio);
        const QRectF target(content.center().x() - scaled.width() / 2,
                            content.center().y() - scaled.height() / 2, scaled.width(),
                            scaled.height());
        painter->drawPixmap(target, source, QRectF(source.rect()));
        break;
    }
    default: {
        QSizeF scaled = source.size();
        scaled.scale(content.size(), Qt::KeepAspectRatio);
        const QRectF icon_rect(content.center().x() - scaled.width() / 2,
                               content.top() + (content.height() - scaled.height()) / 2,
                               scaled.width(), scaled.height());
        const qreal icon_radius = radius_ >= 0 ? radius_ : icon_rect.width() * 0.08;
        if (shadow_) {
            const QRect shadow_rect = icon_rect.toAlignedRect();
            painter->drawPixmap(shadow_rect.topLeft() -
                                    QPoint(GameArt::ShadowSpread, GameArt::ShadowSpread),
                                GameArt::IconShadow(shadow_rect.size(), dpr));
        }
        painter->save();
        QPainterPath clip;
        clip.addRoundedRect(icon_rect, icon_radius, icon_radius);
        painter->setClipPath(clip);
        painter->drawPixmap(icon_rect, source, QRectF(source.rect()));
        painter->restore();
        if (platform_border_) {
            const QPixmap border =
                GameArt::PlatformBorderPixmap(switch2_, qRound(icon_rect.width()), dpr);
            if (!border.isNull()) {
                painter->drawPixmap(icon_rect, border, QRectF(border.rect()));
            }
        }
        if (selected_) {
            painter->setPen(QPen(highlight, 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(icon_rect.adjusted(-1, -1, 1, 1), icon_radius, icon_radius);
        }
        break;
    }
    }
}
