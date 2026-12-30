// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/game/home_backdrop_item.h"

#include <algorithm>

#include <QFileInfo>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QPainter>
#include <QPalette>
#include <QPixmapCache>
#include <QQuickWindow>
#include <QtConcurrentRun>

#include "qt_common/util/game_art.h"

#include "yuzu/game/home_background.h"

namespace {

constexpr int BannerFadeMs = 260;
constexpr int ResizeDelayMs = 120;
constexpr int ScrimAlpha = 90;

QColor WindowColor() {
    return QGuiApplication::palette().color(QPalette::Window);
}

}

HomeBackdropItem::HomeBackdropItem(QQuickItem* parent) : QQuickPaintedItem{parent} {
    resize_timer_.setSingleShot(true);
    resize_timer_.setInterval(ResizeDelayMs);
    connect(&resize_timer_, &QTimer::timeout, this, [this] {
        const QSize area = boundingRect().size().toSize();
        if (area.isEmpty()) {
            return;
        }
        if (cached_size_ != area) {
            cached_ = {};
            update();
        }
        if (banner_id_ != 0 && banner_mode_) {
            LoadBanner();
        }
    });

    banner_anim_.setDuration(BannerFadeMs);
    banner_anim_.setStartValue(0.0);
    banner_anim_.setEndValue(1.0);
    banner_anim_.setEasingCurve(QEasingCurve::InOutSine);
    connect(&banner_anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        banner_alpha_ = value.toReal();
        if (banner_alpha_ >= 1.0) {
            banner_from_ = {};
        }
        update();
    });
}

HomeBackdropItem::~HomeBackdropItem() {
    if (background_ && isVisible()) {
        background_->SetActive(false);
    }
}

QObject* HomeBackdropItem::background() const {
    return background_.data();
}

void HomeBackdropItem::setBackground(QObject* background) {
    auto* home = qobject_cast<HomeBackground*>(background);
    if (home == background_) {
        return;
    }
    if (background_) {
        disconnect(background_, nullptr, this, nullptr);
    }
    background_ = home;
    if (background_) {
        connect(background_, &HomeBackground::FrameChanged, this, [this] {
            cached_ = {};
            emit frameChanged();
            update();
        });
        background_->SetActive(isVisible());
    }
    cached_ = {};
    emit backgroundChanged();
    emit frameChanged();
    update();
}

void HomeBackdropItem::setScrim(bool scrim) {
    if (scrim_ == scrim) {
        return;
    }
    scrim_ = scrim;
    cached_ = {};
    emit appearanceChanged();
    update();
}

bool HomeBackdropItem::hasImage() const {
    return background_ && !background_->IsEmpty();
}

QString HomeBackdropItem::bannerProgramId() const {
    return banner_id_ == 0 ? QString{}
                           : QStringLiteral("%1").arg(banner_id_, 16, 16, QLatin1Char('0'));
}

void HomeBackdropItem::setBannerProgramId(const QString& program_id) {
    const u64 id = program_id.toULongLong(nullptr, 16);
    if (banner_id_ == id) {
        return;
    }
    banner_id_ = id;
    emit bannerChanged();
    LoadBanner();
}

void HomeBackdropItem::refreshBanner() {
    LoadBanner();
}

void HomeBackdropItem::LoadBanner() {
    const u64 request = ++banner_request_;
    if (!banner_mode_) {
        banner_anim_.stop();
        banner_from_ = {};
        banner_to_ = {};
        return;
    }
    const QSize area = boundingRect().size().toSize();
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const QString path = QtCommon::GameArt::HeroPath(banner_id_);
    const QFileInfo info(path);
    if (!banner_id_ || area.isEmpty() || !info.isFile()) {
        ShowBanner({});
        return;
    }
    const QString key = QStringLiteral("eglantine-hero-backdrop-%1-%2x%3-%4-%5")
                            .arg(banner_id_)
                            .arg(area.width())
                            .arg(area.height())
                            .arg(dpr)
                            .arg(info.lastModified().toMSecsSinceEpoch());
    QPixmap cached;
    if (QPixmapCache::find(key, &cached)) {
        ShowBanner(cached);
        return;
    }
    QtConcurrent::run(HomeBackground::ScaledHero, path, area, dpr)
        .then(this, [this, request, key, dpr](QImage image) {
            if (request != banner_request_) {
                return;
            }
            QPixmap banner = QPixmap::fromImage(std::move(image));
            if (!banner.isNull()) {
                banner.setDevicePixelRatio(dpr);
                QPixmapCache::insert(key, banner);
            }
            ShowBanner(banner);
        });
}

void HomeBackdropItem::ShowBanner(const QPixmap& banner) {
    if (banner.cacheKey() == banner_to_.cacheKey()) {
        return;
    }
    const QRectF area = boundingRect();
    if (banner_anim_.state() == QAbstractAnimation::Running && !area.isEmpty()) {
        const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
        QPixmap frame(area.size().toSize() * dpr);
        frame.setDevicePixelRatio(dpr);
        frame.fill(Qt::transparent);
        QPainter painter(&frame);
        PaintBackdrop(painter, area, dpr);
        painter.end();
        banner_from_ = std::move(frame);
        banner_from_snapshot_ = true;
    } else {
        banner_from_ = banner_to_;
        banner_from_snapshot_ = false;
    }
    banner_anim_.stop();
    banner_to_ = banner;
    banner_alpha_ = 0.0;
    banner_anim_.start();
    update();
}

void HomeBackdropItem::setBannerMode(bool banner_mode) {
    if (banner_mode_ == banner_mode) {
        return;
    }
    banner_mode_ = banner_mode;
    LoadBanner();
    emit bannerChanged();
    update();
}

void HomeBackdropItem::setTopFade(int top_fade) {
    if (top_fade_ == top_fade) {
        return;
    }
    top_fade_ = top_fade;
    emit appearanceChanged();
    update();
}

void HomeBackdropItem::setRevision(int revision) {
    if (revision_ == revision) {
        return;
    }
    revision_ = revision;
    cached_ = {};
    emit appearanceChanged();
    update();
}

void HomeBackdropItem::geometryChange(const QRectF& new_geometry, const QRectF& old_geometry) {
    QQuickPaintedItem::geometryChange(new_geometry, old_geometry);
    if (new_geometry.size() != old_geometry.size() && !new_geometry.isEmpty()) {
        resize_timer_.start();
    }
}

void HomeBackdropItem::itemChange(ItemChange change, const ItemChangeData& value) {
    QQuickPaintedItem::itemChange(change, value);
    if (change == ItemVisibleHasChanged && background_) {
        background_->SetActive(value.boolValue);
    }
}

void HomeBackdropItem::paint(QPainter* painter) {
    const QRectF area = boundingRect();
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    PaintBackdrop(*painter, area, dpr);
    if (top_fade_ > 0) {
        const QColor window_color = WindowColor();
        QColor clear = window_color;
        clear.setAlpha(0);
        QLinearGradient fade(0, 0, 0, top_fade_);
        fade.setColorAt(0.0, window_color);
        fade.setColorAt(1.0, clear);
        painter->fillRect(QRectF(0, 0, area.width(), top_fade_), fade);
    }
}

void HomeBackdropItem::PaintBackdrop(QPainter& p, const QRectF& area, qreal dpr) {
    QColor scrim = WindowColor();
    scrim.setAlpha(scrim_ ? ScrimAlpha : 0);
    const bool from = !banner_from_.isNull();
    const bool to = !banner_to_.isNull();
    if (!to || (!from && banner_alpha_ < 1.0)) {
        PaintBackground(p, area, dpr, scrim);
    }
    if (!from && !to) {
        return;
    }
    p.save();
    if (from) {
        p.setOpacity(to ? 1.0 : 1.0 - banner_alpha_);
        p.drawPixmap(area, banner_from_, QRectF(banner_from_.rect()));
    }
    if (to) {
        p.setOpacity(banner_alpha_);
        p.drawPixmap(area, banner_to_, QRectF(banner_to_.rect()));
    }
    const qreal outgoing = from && !banner_from_snapshot_ ? 1.0 - banner_alpha_ : 0.0;
    p.setOpacity(outgoing + (to ? banner_alpha_ : 0.0));
    p.fillRect(area, scrim);
    p.restore();
}

void HomeBackdropItem::PaintBackground(QPainter& p, const QRectF& area, qreal dpr,
                                      const QColor& scrim) {
    if (!background_) {
        return;
    }
    const auto kind = background_->GetKind();
    if (kind != HomeBackground::Kind::Picture) {
        if (kind == HomeBackground::Kind::Gradient) {
            QLinearGradient gradient(area.topLeft(), area.bottomRight());
            gradient.setColorAt(0.0, background_->Color());
            gradient.setColorAt(1.0, background_->Color2());
            p.fillRect(area, gradient);
        } else {
            p.fillRect(area, background_->Color());
        }
        return;
    }
    if (background_->IsEmpty()) {
        return;
    }
    const QImage& frame = background_->Frame();
    const QSize size = area.size().toSize();
    const bool reuse_during_resize = resize_timer_.isActive() && !cached_.isNull() &&
                                     cached_key_ == frame.cacheKey() &&
                                     cached_.devicePixelRatio() == dpr;
    if (!reuse_during_resize &&
        (cached_.isNull() || cached_key_ != frame.cacheKey() || cached_size_ != size ||
         cached_.devicePixelRatio() != dpr)) {
        cached_ = QPixmap(size * dpr);
        cached_.setDevicePixelRatio(dpr);
        cached_.fill(Qt::transparent);
        QPainter cp(&cached_);
        cp.setRenderHint(QPainter::SmoothPixmapTransform);
        HomeBackground::PaintCover(cp, QRect(QPoint{}, size), frame);
        cp.fillRect(QRect(QPoint{}, size), scrim);
        cached_key_ = frame.cacheKey();
        cached_size_ = size;
    }
    if (cached_size_ == size) {
        p.drawPixmap(area, cached_, QRectF(cached_.rect()));
        return;
    }
    const QSizeF source_size = cached_.size();
    const qreal scale =
        std::max(area.width() / source_size.width(), area.height() / source_size.height());
    const QSizeF shown(area.width() / scale, area.height() / scale);
    const QRectF source((source_size.width() - shown.width()) / 2,
                        (source_size.height() - shown.height()) / 2, shown.width(),
                        shown.height());
    p.drawPixmap(area, cached_, source);
}
