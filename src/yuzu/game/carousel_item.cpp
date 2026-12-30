// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/game/carousel_item.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QAccessible>
#include <QCoreApplication>
#include <QEasingCurve>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmapCache>
#include <QPolygonF>
#include <QQuickWindow>
#include <QStyleHints>
#include <QTransform>
#include <QWheelEvent>

#include "qt_common/config/uisettings.h"
#include "qt_common/game_list/game_list_p.h"
#include "qt_common/util/game_art.h"
#include "yuzu/game/game_art_item.h"
#include "yuzu/game/game_rows_model.h"


namespace {

constexpr int SideGap = 16;
constexpr int TitleReserve = 36;
constexpr int PagerReserve = 44;
constexpr qreal MinPeek = 40.0;
constexpr qreal ScaleStep = 0.90;
constexpr qreal MinScale = 0.40;
constexpr qreal TiltSqueeze = 0.14;
constexpr qreal TiltHeight = 0.95;
constexpr int FogPerStep = 55;
constexpr int FogMax = 170;
constexpr int MaxSideCount = 12;

qreal StackAlpha(qreal depth, int count) {
    const qreal d = std::abs(depth);
    const qreal solid = std::max<qreal>(1.0, count - 2.0);
    if (d <= solid) {
        return 1.0;
    }
    const qreal t = std::min<qreal>(1.0, (d - solid) / std::max<qreal>(1.0, count - solid));
    return 1.0 - t * t * (3.0 - 2.0 * t);
}
constexpr int FocusRingWidth = 2;
constexpr int AnimationMs = 220;
constexpr qreal HoverFogScale = 0.35;
constexpr qreal PressScale = 0.96;
constexpr qreal DragGain = 1.0;
constexpr int SettleMs = 120;
constexpr qreal FlingSeconds = 0.22;
constexpr int MaxFlingCards = 12;
constexpr int SizeBucket = 32;
constexpr int MaxCenterSourcePx = 768;
constexpr int MaxStackSourcePx = 512;

QColor WithAlpha(QColor color, int alpha) {
    color.setAlpha(alpha);
    return color;
}

int SizeBucketOf(qreal side) {
    return std::max(SizeBucket * 2, int(side) / SizeBucket * SizeBucket);
}

QPixmap ScaledCardIcon(const QModelIndex& index, int bucket, qreal dpr, int cap_px, bool border) {
    const int px = std::min(cap_px, std::max(1, qRound(bucket * dpr)));
    const auto decoration = index.data(Qt::DecorationRole).value<QPixmap>();
    const bool switch2 = border && index.data(GameListItemPath::Switch2Role).toBool();
    const QString key = QStringLiteral("eglantine-carousel-%1-%2-%3-%4")
                            .arg(decoration.cacheKey())
                            .arg(px)
                            .arg(dpr)
                            .arg(border ? (switch2 ? 2 : 1) : 0);
    QPixmap cached;
    if (QPixmapCache::find(key, &cached)) {
        return cached;
    }

    const u64 program_id = index.data(GameListItemPath::ProgramIdRole).toULongLong();
    QImage full;
    if (QtCommon::GameArt::HasIcon(program_id)) {
        full.load(QtCommon::GameArt::IconPath(program_id));
    }
    if (full.isNull()) {
        full = index.data(GameListItemPath::OriginalIconRole).value<QPixmap>().toImage();
    }
    if (full.isNull()) {
        full = decoration.toImage();
    }
    if (full.isNull()) {
        return {};
    }
    const QSize physical(px, px);
    const QSize fitted = full.size().scaled(physical, Qt::KeepAspectRatio);
    QImage square(physical, QImage::Format_ARGB32_Premultiplied);
    square.fill(Qt::transparent);
    QPainter painter(&square);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(QRect(QPoint((px - fitted.width()) / 2, (px - fitted.height()) / 2), fitted),
                      full);
    if (border) {
        painter.drawPixmap(square.rect(), GameArt::PlatformBorderPixmap(switch2, px, 1.0));
    }
    painter.end();
    QPixmap out = QPixmap::fromImage(std::move(square));
    out.setDevicePixelRatio(dpr);
    QPixmapCache::insert(key, out);
    return out;
}

struct CarouselMetrics {
    QPointF center;
    qreal card_w = 0.0;
    qreal card_h = 0.0;
    qreal peek = 0.0;
    int side_count = 1;
    bool names = false;
};

CarouselMetrics MetricsFor(const QSize& area) {
    CarouselMetrics m;
    m.names = UISettings::values.show_game_name.GetValue();
    const qreal title = (m.names ? TitleReserve : 0.0) + PagerReserve;
    const qreal available = std::max<qreal>(0.0, area.height() - 2 * SideGap - title);
    const qreal icon = UISettings::values.fixed_game_icon_size.GetValue()
                           ? UISettings::values.carousel_icon_size.GetValue()
                           : area.height() * UISettings::values.carousel_icon_percent.GetValue() / 100.0;
    m.card_h = std::clamp(icon, 1.0, std::max(1.0, std::min(available, area.width() - 2.0 * SideGap)));
    const bool cartridge = UISettings::values.game_icon_borders.GetValue() &&
                           UISettings::values.game_cartridge_kind.GetValue() == 1;
    m.card_w = cartridge ? m.card_h * GameArt::CartridgeAspect : m.card_h;
    m.center = QPointF(area.width() / 2.0, SideGap + available / 2.0);
    const int wanted =
        std::clamp(int(UISettings::values.carousel_side_count.GetValue()), 1, MaxSideCount);
    const qreal room = std::max<qreal>(0.0, area.width() / 2.0 - m.card_w / 2.0 - SideGap);
    m.side_count = std::clamp(int(room / MinPeek), 1, wanted);
    const qreal deepest = m.card_w * std::max(MinScale, std::pow(ScaleStep, m.side_count)) *
                          (1.0 - TiltSqueeze);
    m.peek = std::clamp(room / m.side_count, MinPeek, std::max(MinPeek, deepest));
    return m;
}

QRectF CardRect(qreal depth, const CarouselMetrics& m) {
    const qreal d = std::abs(depth);
    const qreal fade = std::min(d, 1.0);
    const qreal scale = std::max(MinScale, std::pow(ScaleStep, d));
    const qreal w = m.card_w * scale * (1.0 - TiltSqueeze * fade);
    const qreal h = m.card_h * scale;
    const qreal y = m.center.y() - h / 2.0;
    if (depth > 0.0) {
        const qreal centered = m.center.x() - m.card_w / 2.0;
        const qreal stacked = m.center.x() + m.card_w / 2.0 + m.peek - w;
        const qreal left = depth < 1.0 ? centered + (stacked - centered) * depth
                                       : stacked + (depth - 1.0) * m.peek;
        return {left, y, w, h};
    }
    if (depth < 0.0) {
        const qreal centered = m.center.x() - m.card_w / 2.0;
        const qreal stacked = m.center.x() - m.card_w / 2.0 - m.peek;
        const qreal left = depth > -1.0 ? centered + (stacked - centered) * (-depth)
                                       : stacked + (depth + 1.0) * m.peek;
        return {left, y, w, h};
    }
    return {m.center.x() - w / 2.0, y, w, h};
}

qreal SlotCenterX(qreal depth, const CarouselMetrics& m) {
    const qreal lower = std::floor(depth);
    const qreal t = depth - lower;
    const qreal a = CardRect(lower, m).center().x();
    if (t < 1e-6) {
        return a;
    }
    return a + (CardRect(lower + 1.0, m).center().x() - a) * t;
}

qreal DepthForSlotX(qreal x, const CarouselMetrics& m) {
    qreal lo = -64.0;
    qreal hi = 64.0;
    for (int i = 0; i < 48; ++i) {
        const qreal mid = (lo + hi) / 2.0;
        if (SlotCenterX(mid, m) < x) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return (lo + hi) / 2.0;
}

void DrawCardShadow(QPainter& p, const QRectF& rect, int alpha) {
    if (alpha <= 0) {
        return;
    }
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, alpha));
    const qreal radius = rect.width() * 0.08;
    for (int spread = 1; spread <= 5; ++spread) {
        p.drawRoundedRect(rect.adjusted(-spread, -spread + 2, spread, spread + 2),
                          radius + spread, radius + spread);
    }
}

QFont TitleFont(const QFont& base, const CarouselMetrics& m) {
    QFont font = base;
    font.setBold(true);
    font.setPixelSize(qRound(std::clamp(m.card_w * 0.045, qreal(13), qreal(24))));
    return font;
}

void DrawTitle(QPainter& p, const QModelIndex& index, const CarouselMetrics& m,
               const QPalette& pal) {
    const QString title =
        index.data(Qt::DisplayRole).toString().split(QLatin1Char('\n')).first();
    const QFont base_font = p.font();
    const QFont font = TitleFont(base_font, m);
    const int text_width = qRound(m.card_w * 1.4);
    const QString line = QFontMetrics(font).elidedText(title, Qt::ElideRight, text_width);
    p.setFont(font);
    const QRectF slot = CardRect(0.0, m);
    const QRectF text_rect(slot.center().x() - text_width / 2.0, slot.bottom() + 6, text_width,
                           TitleReserve - 6);
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(pal.color(QPalette::Button));
    p.drawRoundedRect(text_rect, 6, 6);
    p.setPen(pal.color(QPalette::ButtonText));
    p.drawText(text_rect, Qt::AlignHCenter | Qt::AlignTop, line);
    p.restore();
    p.setFont(base_font);
}

void DrawStackedCartridge(QPainter& p, const QPixmap& icon, const QRectF& slot, qreal depth,
                          qreal dpr, const QPalette& pal, qreal fog_scale) {
    const qreal d = std::abs(depth);
    const QRectF& art = slot;
    const qreal fade = std::min(d, 1.0);
    const qreal far_h = art.height() * (1.0 + (TiltHeight - 1.0) * fade);
    const qreal yc = art.center().y();
    const qreal aw = art.width();
    const qreal ah = art.height();
    QPolygonF one{QPointF(0, 0), QPointF(aw, 0), QPointF(aw, ah), QPointF(0, ah)};
    QPolygonF target;
    if (depth > 0.0) {
        target << QPointF(art.left(), art.top()) << QPointF(art.right(), yc - far_h / 2)
               << QPointF(art.right(), yc + far_h / 2) << QPointF(art.left(), art.bottom());
    } else {
        target << QPointF(art.left(), yc - far_h / 2) << QPointF(art.right(), art.top())
               << QPointF(art.right(), art.bottom()) << QPointF(art.left(), yc + far_h / 2);
    }
    QTransform tilt;
    if (!QTransform::quadToQuad(one, target, tilt)) {
        return;
    }
    const QPixmap frame = GameArt::CartridgePixmap(qRound(ah), dpr);
    if (frame.isNull()) {
        return;
    }
    p.save();
    p.setTransform(tilt, true);
    const QRectF body = GameArt::CartridgeBodyRect(QRectF(0, 0, aw, ah));
    const qreal body_radius =
        GameArt::CartridgeBodyRadius * aw / GameArt::CartridgeBase.width();
    QPainterPath clip;
    clip.addRoundedRect(body, body_radius, body_radius);
    p.setClipPath(clip);
    p.drawPixmap(QRectF(0, 0, aw, ah), frame,
                 QRectF(0, 0, frame.width(), frame.height()));
    const QRectF label = GameArt::CartridgeLabelRect(QRectF(0, 0, aw, ah));
    p.save();
    QPainterPath label_clip;
    label_clip.addRoundedRect(label, label.width() * 0.04, label.width() * 0.04);
    p.setClipPath(label_clip);
    GameArt::DrawCoverCropped(p, icon, label);
    p.restore();
    const int fog = qRound(std::min(FogMax, qRound(d * FogPerStep)) * fog_scale);
    p.fillRect(body, WithAlpha(pal.color(QPalette::Window), fog));
    p.restore();
}

void DrawCard(QPainter& p, const QModelIndex& index, const QRectF& rect, qreal depth,
              const QPalette& pal, bool focused, bool borders, qreal dpr, qreal peek,
              int center_bucket, int stack_bucket, qreal alpha, qreal fog_scale) {
    const qreal d = std::abs(depth);
    const bool centered = d < 0.01;
    const bool cartridge = borders && UISettings::values.game_cartridge_kind.GetValue() == 1;
    const QPixmap icon =
        ScaledCardIcon(index, centered ? center_bucket : stack_bucket, dpr,
                       centered ? MaxCenterSourcePx : MaxStackSourcePx, borders && !cartridge);
    if (icon.isNull()) {
        return;
    }
    if (d < 1.0 && !cartridge) {
        DrawCardShadow(p, rect, int((1.0 - d) * 13));
    }

    p.save();
    if (alpha < 1.0) {
        p.setOpacity(alpha);
    }
    const int side = icon.width();

    if (centered) {
        if (cartridge) {
            const QRectF& cart = rect;
            const QPixmap frame = GameArt::CartridgePixmap(qRound(cart.height()), dpr);
            if (!frame.isNull()) {
                const QRectF body = GameArt::CartridgeBodyRect(cart);
                const qreal body_radius =
                    GameArt::CartridgeBodyRadius * cart.width() /
                    GameArt::CartridgeBase.width();
                QPainterPath body_clip;
                body_clip.addRoundedRect(body, body_radius, body_radius);
                p.setClipPath(body_clip);
                p.drawPixmap(cart, frame, QRectF(0, 0, frame.width(), frame.height()));
                const QRectF label = GameArt::CartridgeLabelRect(cart);
                p.save();
                QPainterPath label_clip;
                label_clip.addRoundedRect(label, label.width() * 0.04, label.width() * 0.04);
                p.setClipPath(label_clip);
                GameArt::DrawCoverCropped(p, icon, label);
                p.restore();
            }
        } else {
            QPainterPath clip;
            clip.addRoundedRect(rect, rect.width() * 0.08, rect.width() * 0.08);
            p.setClipPath(clip);
            p.drawPixmap(rect.toRect(), icon);
        }
    } else if (cartridge) {
        DrawStackedCartridge(p, icon, rect, depth, dpr, pal, fog_scale);
    } else {
        const qreal fade = std::min(d, 1.0);
        const qreal far_h = rect.height() * (1.0 + (TiltHeight - 1.0) * fade);
        const qreal yc = rect.center().y();
        QPolygonF one{QPointF(0, 0), QPointF(side, 0), QPointF(side, side), QPointF(0, side)};
        QPolygonF target;
        if (depth > 0.0) {
            target << QPointF(rect.left(), rect.top()) << QPointF(rect.right(), yc - far_h / 2)
                   << QPointF(rect.right(), yc + far_h / 2) << QPointF(rect.left(), rect.bottom());
        } else {
            target << QPointF(rect.left(), yc - far_h / 2) << QPointF(rect.right(), rect.top())
                   << QPointF(rect.right(), rect.bottom())
                   << QPointF(rect.left(), yc + far_h / 2);
        }
        QTransform tilt;
        if (QTransform::quadToQuad(one, target, tilt)) {
            p.setTransform(tilt, true);
            QPainterPath clip;
            clip.addRoundedRect(QRectF(0, 0, side, side), side * 0.08, side * 0.08);
            p.setClipPath(clip);
            qreal margin;
            if (d < 1.0) {
                margin = rect.width();
            } else {
                const qreal frac = std::abs(d - std::round(d));
                margin = frac < 0.02 ? peek + 4.0 : 2.5 * peek + 8.0;
            }
            const qreal strip = std::min(qreal(side), margin / rect.width() * side);
            const QRectF src = depth > 0.0 ? QRectF(side - strip, 0.0, strip, side)
                                           : QRectF(0.0, 0.0, strip, side);
            p.drawPixmap(src, icon, src);
            const int fog = qRound(std::min(FogMax, qRound(d * FogPerStep)) * fog_scale);
            p.fillRect(src, WithAlpha(pal.color(QPalette::Window), fog));
        }
    }
    p.restore();

    if (centered && focused) {
        p.setBrush(Qt::NoBrush);
        const QRectF focus_rect = rect.adjusted(-1, -1, 1, 1);
        const qreal radius = rect.width() * 0.08 + 1;
        p.setPen(QPen(Qt::black, FocusRingWidth + 4));
        p.drawRoundedRect(focus_rect, radius, radius);
        p.setPen(QPen(Qt::white, FocusRingWidth + 2));
        p.drawRoundedRect(focus_rect, radius, radius);
        p.setPen(QPen(pal.color(QPalette::Highlight), FocusRingWidth));
        p.drawRoundedRect(focus_rect, radius, radius);
    }
}

}

GameCarouselItem::GameCarouselItem(QQuickItem* parent) : QQuickPaintedItem{parent} {
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
    setAntialiasing(true);

    loading_timer_.setInterval(32);
    connect(&loading_timer_, &QTimer::timeout, this, [this] { update(); });

    reveal_anim_.setDuration(240);
    reveal_anim_.setStartValue(0.0);
    reveal_anim_.setEndValue(1.0);
    reveal_anim_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&reveal_anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        reveal_opacity_ = value.toReal();
        emit layoutChanged();
        update();
    });

    if (QPixmapCache::cacheLimit() < 65536) {
        QPixmapCache::setCacheLimit(65536);
    }

    position_anim_.setDuration(AnimationMs);
    position_anim_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&position_anim_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& value) {
                position_ = value.toReal();
                update();
            });

    settle_timer_.setSingleShot(true);
    settle_timer_.setInterval(SettleMs);
    connect(&settle_timer_, &QTimer::timeout, this, [this] {
        emit centeredGameChanged();
        Announce();
    });
}

GameCarouselItem::~GameCarouselItem() = default;

QObject* GameCarouselItem::model() const {
    return model_.data();
}

void GameCarouselItem::setModel(QObject* model) {
    auto* rows = qobject_cast<GameRowsModel*>(model);
    if (rows == model_) {
        return;
    }
    if (model_) {
        disconnect(model_, nullptr, this, nullptr);
    }
    model_ = rows;
    if (model_) {
        const auto remember_center = [this] {
            if (restore_path_.isEmpty() && count() > 0) {
                restore_path_ = SourceAt(CurrentPosition())
                                    .data(GameListItemPath::FullPathRole)
                                    .toString();
            }
        };
        connect(model_, &QAbstractItemModel::rowsAboutToBeRemoved, this, remember_center);
        connect(model_, &QAbstractItemModel::modelAboutToBeReset, this, remember_center);
        connect(model_, &QAbstractItemModel::rowsInserted, this, [this] { ScheduleRelayout(); });
        connect(model_, &QAbstractItemModel::rowsRemoved, this, [this] { ScheduleRelayout(); });
        connect(model_, &QAbstractItemModel::modelReset, this, [this] { ScheduleRelayout(); });
        connect(model_, &QAbstractItemModel::layoutChanged, this, [this] { ScheduleRelayout(); });
        connect(model_, &QAbstractItemModel::dataChanged, this, [this] { update(); });
        connect(model_, &GameRowsModel::countChanged, this, &GameCarouselItem::countChanged);
    }
    emit modelChanged();
    emit countChanged();
    Relayout();
}

int GameCarouselItem::count() const {
    return model_ ? model_->rowCount() : 0;
}

QModelIndex GameCarouselItem::SourceAt(int row) const {
    return model_ ? model_->SourceIndex(row) : QModelIndex{};
}

void GameCarouselItem::setPopulating(bool populating) {
    if (populating_ == populating) {
        return;
    }
    populating_ = populating;
    if (populating_) {
        if (restore_path_.isEmpty() && count() > 0) {
            restore_path_ =
                SourceAt(CurrentPosition()).data(GameListItemPath::FullPathRole).toString();
        }
        reveal_anim_.stop();
        loading_clock_.start();
        loading_timer_.start();
        position_anim_.stop();
    } else {
        loading_timer_.stop();
        reveal_opacity_ = 0.0;
        reveal_anim_.start();
        ScheduleRelayout();
    }
    emit populatingChanged();
    emit layoutChanged();
    update();
}

void GameCarouselItem::setRevision(int revision) {
    if (revision_ == revision) {
        return;
    }
    revision_ = revision;
    emit layoutChanged();
    update();
}

qreal GameCarouselItem::slotBottom() const {
    const CarouselMetrics m = MetricsFor(boundingRect().size().toSize());
    return CardRect(0.0, m).bottom();
}

int GameCarouselItem::titleReserve() const {
    return UISettings::values.show_game_name.GetValue() ? TitleReserve : 0;
}

int GameCarouselItem::pagerReserve() const {
    return PagerReserve;
}

void GameCarouselItem::Relayout() {
    relayout_queued_ = false;
    int restored = -1;
    if (!restore_path_.isEmpty()) {
        for (int row = 0; row < count(); ++row) {
            if (SourceAt(row).data(GameListItemPath::FullPathRole) == restore_path_) {
                restored = row;
                break;
            }
        }
        if (restored < 0 && populating_) {
            update();
            return;
        }
        restore_path_.clear();
    }
    position_anim_.stop();
    pending_center_ = -1;
    if (count() == 0) {
        position_ = 0.0;
        current_ = -1;
        if (!announcement_.isEmpty()) {
            announcement_.clear();
            emit announcementChanged();
        }
        emit currentIndexChanged();
        emit centeredGameChanged();
        emit layoutChanged();
        update();
        return;
    }
    const bool kept = restored < 0 && current_ >= 0 && current_ < count();
    const int position =
        restored >= 0 ? restored
        : kept        ? current_
                      : std::clamp(int(std::lround(position_)), 0, count() - 1);
    position_ = position;
    if (current_ != position) {
        current_ = position;
        emit currentIndexChanged();
    }
    emit centeredGameChanged();
    emit layoutChanged();
    Announce();
    update();
}

void GameCarouselItem::ScheduleRelayout() {
    if (relayout_queued_ || populating_) {
        return;
    }
    relayout_queued_ = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            if (relayout_queued_ && !populating_) {
                Relayout();
            }
            relayout_queued_ = false;
        },
        Qt::QueuedConnection);
}

QString GameCarouselItem::centeredProgramId() const {
    const u64 program_id = CenteredProgramId();
    return program_id == 0 ? QString{}
                           : QStringLiteral("%1").arg(program_id, 16, 16, QLatin1Char('0'));
}

u64 GameCarouselItem::CenteredProgramId() const {
    if (count() == 0) {
        return 0;
    }
    const int row = pending_center_ >= 0 && pending_center_ < count()
                        ? pending_center_
                        : std::clamp(int(std::lround(position_)), 0, count() - 1);
    return SourceAt(row).data(GameListItemPath::ProgramIdRole).toULongLong();
}

int GameCarouselItem::CurrentPosition() const {
    if (current_ >= 0 && current_ < count()) {
        return current_;
    }
    if (pending_center_ >= 0 && pending_center_ < count()) {
        return pending_center_;
    }
    return std::clamp(int(std::lround(position_)), 0, std::max(0, count() - 1));
}

void GameCarouselItem::SetCurrent(int row, bool move) {
    if (count() == 0) {
        return;
    }
    row = std::clamp(row, 0, count() - 1);
    if (current_ != row) {
        current_ = row;
        emit currentIndexChanged();
    }
    if (move) {
        MoveTo(row);
    }
}

void GameCarouselItem::setCurrentIndex(int row) {
    SetCurrent(row, true);
}

void GameCarouselItem::MoveTo(int position, int duration_ms) {
    if (count() == 0) {
        position_ = 0.0;
        update();
        return;
    }
    position = std::clamp(position, 0, count() - 1);
    if (qFuzzyCompare(position_ + 1.0, qreal(position) + 1.0)) {
        position_ = position;
        update();
        return;
    }
    position_anim_.stop();
    position_anim_.setDuration(duration_ms < 0 ? AnimationMs : duration_ms);
    position_anim_.setEasingCurve(QEasingCurve::OutCubic);
    position_anim_.setKeyValues({{0.0, position_}, {1.0, qreal(position)}});
    pending_center_ = position;
    settle_timer_.start();
    const CarouselMetrics metrics = MetricsFor(boundingRect().size().toSize());
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const bool border = UISettings::values.game_icon_borders.GetValue() &&
                        UISettings::values.game_cartridge_kind.GetValue() != 1;
    ScaledCardIcon(SourceAt(position), SizeBucketOf(metrics.card_w), dpr, MaxCenterSourcePx, border);
    position_anim_.start();
}

void GameCarouselItem::Bounce(int direction) {
    if (count() == 0 || dragging_ || position_anim_.state() == QAbstractAnimation::Running) {
        return;
    }
    const qreal rest = std::round(position_);
    position_anim_.setDuration(260);
    position_anim_.setEasingCurve(QEasingCurve::InOutSine);
    position_anim_.setKeyValues({{0.0, rest}, {0.35, rest + 0.15 * direction}, {1.0, rest}});
    position_anim_.start();
}

void GameCarouselItem::step(int direction) {
    if (count() == 0) {
        return;
    }
    const int from = CurrentPosition();
    const int target = std::clamp(from + direction, 0, count() - 1);
    if (target == from && direction != 0) {
        Bounce(direction);
        return;
    }
    SetCurrent(target, true);
}

void GameCarouselItem::Announce() {
    if (count() == 0) {
        return;
    }
    const int position = CurrentPosition();
    const QString title = SourceAt(position).data(Qt::DisplayRole).toString().section(
        QLatin1Char('\n'), 0, 0);
    announcement_ = QCoreApplication::translate("GameCarousel", "%1, %2 of %3")
                        .arg(title)
                        .arg(position + 1)
                        .arg(count());
    emit announcementChanged();
    if (!QAccessible::isActive() || !hasActiveFocus()) {
        return;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QAccessibleAnnouncementEvent event(this, announcement_);
#else
    QAccessibleEvent event(this, QAccessible::DescriptionChanged);
#endif
    QAccessible::updateAccessibility(&event);
}

void GameCarouselItem::paint(QPainter* painter) {
    QPainter& p = *painter;
    const QPalette pal = QGuiApplication::palette();
    const QSize area = boundingRect().size().toSize();
    if (populating_) {
        p.setRenderHint(QPainter::Antialiasing);
        const QPointF center = boundingRect().center();
        const QRectF ring(center.x() - 15, center.y() - 30, 30, 30);
        p.setPen(QPen(pal.color(QPalette::Highlight), 3, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(ring, int(-(loading_clock_.elapsed() % 1000) * 360 * 16 / 1000), 240 * 16);
        p.setPen(pal.color(QPalette::WindowText));
        p.drawText(QRectF(0, center.y() + 10, area.width(), 30), Qt::AlignCenter,
                   QCoreApplication::translate("GameCarousel", "Scanning games..."));
        return;
    }
    if (count() == 0) {
        return;
    }
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    const CarouselMetrics m = MetricsFor(area);
    const bool borders = UISettings::values.game_icon_borders.GetValue();
    const bool focused = hasActiveFocus();
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const int center_bucket = SizeBucketOf(m.card_w);
    const int stack_bucket = SizeBucketOf(m.card_w * ScaleStep);

    struct Card {
        int position;
        qreal depth;
    };
    std::vector<Card> cards;
    const int max_depth = m.side_count;
    const int base = int(std::floor(position_));
    for (int position = std::max(0, base - max_depth - 1);
         position <= std::min(count() - 1, base + max_depth + 1); ++position) {
        cards.push_back({position, position - position_});
    }
    std::sort(cards.begin(), cards.end(), [](const Card& a, const Card& b) {
        if (!qFuzzyCompare(std::abs(a.depth) + 1.0, std::abs(b.depth) + 1.0)) {
            return std::abs(a.depth) > std::abs(b.depth);
        }
        return a.depth > b.depth;
    });
    for (const Card& card : cards) {
        const QRectF rect = CardRect(card.depth, m);
        if (rect.right() < 0.0 || rect.left() >= area.width()) {
            continue;
        }
        const qreal alpha = StackAlpha(card.depth, max_depth) * reveal_opacity_;
        if (alpha <= 0.0) {
            continue;
        }
        const bool hovered = card.position == hover_position_ && !dragging_;
        const bool pressed =
            pressed_ && !dragging_ && !caught_ && press_row_ >= 0 && card.position == press_row_;
        QRectF shown = rect;
        if (pressed) {
            shown = QRectF(QPointF(), rect.size() * PressScale);
            shown.moveCenter(rect.center());
        }
        DrawCard(p, SourceAt(card.position), shown, card.depth, pal, focused, borders, dpr,
                 m.peek, center_bucket, stack_bucket, alpha, hovered ? HoverFogScale : 1.0);
    }

    if (m.names) {
        const auto nearest =
            std::min_element(cards.begin(), cards.end(), [](const Card& a, const Card& b) {
                return std::abs(a.depth) < std::abs(b.depth);
            });
        if (nearest != cards.end() && std::abs(nearest->depth) < 0.5) {
            p.setOpacity(reveal_opacity_ *
                         std::max<qreal>(0.0, 1.0 - 2.0 * std::abs(nearest->depth)));
            DrawTitle(p, SourceAt(nearest->position), m, pal);
            p.setOpacity(1.0);
        }
    }
}

int GameCarouselItem::rowAt(qreal x, qreal y) const {
    if (count() == 0) {
        return -1;
    }
    const CarouselMetrics m = MetricsFor(boundingRect().size().toSize());
    const bool cartridge = UISettings::values.game_icon_borders.GetValue() &&
                           UISettings::values.game_cartridge_kind.GetValue() == 1;
    const int max_depth = m.side_count;
    int best = -1;
    qreal best_depth = 0.0;
    for (int position = 0; position < count(); ++position) {
        const qreal depth = position - position_;
        if (std::abs(depth) > max_depth + 1 || StackAlpha(depth, max_depth) <= 0.0) {
            continue;
        }
        const QRectF hit =
            cartridge ? GameArt::CartridgeBodyRect(CardRect(depth, m)) : CardRect(depth, m);
        if (hit.contains(QPointF(x, y)) && (best < 0 || std::abs(depth) < std::abs(best_depth))) {
            best = position;
            best_depth = depth;
        }
    }
    return best;
}

void GameCarouselItem::UpdateHover(const QPointF& pos) {
    const int position = rowAt(pos.x(), pos.y());
    setCursor(position >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (position != hover_position_) {
        hover_position_ = position;
        update();
    }
}

void GameCarouselItem::hoverMoveEvent(QHoverEvent* event) {
    if (!pressed_) {
        UpdateHover(event->position());
    }
}

void GameCarouselItem::hoverLeaveEvent(QHoverEvent*) {
    if (!pressed_ && hover_position_ >= 0) {
        hover_position_ = -1;
        update();
    }
}

void GameCarouselItem::wheelEvent(QWheelEvent* event) {
    if (count() == 0) {
        event->ignore();
        return;
    }
    constexpr int Notch = 120;
    const int delta = event->angleDelta().x() + event->angleDelta().y();
    if (delta == 0) {
        event->ignore();
        return;
    }
    if ((delta > 0) != (wheel_accum_ > 0)) {
        wheel_accum_ = 0;
    }
    wheel_accum_ += delta;
    const int steps = wheel_accum_ / Notch;
    wheel_accum_ -= steps * Notch;
    event->accept();
    if (steps == 0) {
        return;
    }
    const int from = CurrentPosition();
    const int position = std::clamp(from - steps, 0, count() - 1);
    if (position == from) {
        Bounce(steps > 0 ? -1 : 1);
        return;
    }
    SetCurrent(position, true);
}

void GameCarouselItem::keyPressEvent(QKeyEvent* event) {
    if (count() == 0 || event->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) {
        event->ignore();
        return;
    }
    switch (event->key()) {
    case Qt::Key_Left:
    case Qt::Key_Up:
        step(-1);
        break;
    case Qt::Key_Right:
    case Qt::Key_Down:
        step(1);
        break;
    case Qt::Key_Home:
        SetCurrent(0, true);
        break;
    case Qt::Key_End:
        SetCurrent(count() - 1, true);
        break;
    case Qt::Key_PageUp:
        step(-4);
        break;
    case Qt::Key_PageDown:
        step(4);
        break;
    default:
        event->ignore();
        return;
    }
    event->accept();
}

void GameCarouselItem::focusInEvent(QFocusEvent* event) {
    QQuickPaintedItem::focusInEvent(event);
    Announce();
    update();
}

void GameCarouselItem::focusOutEvent(QFocusEvent* event) {
    QQuickPaintedItem::focusOutEvent(event);
    update();
}

void GameCarouselItem::geometryChange(const QRectF& new_geometry, const QRectF& old_geometry) {
    QQuickPaintedItem::geometryChange(new_geometry, old_geometry);
    if (new_geometry.size() != old_geometry.size()) {
        emit layoutChanged();
        update();
    }
}

void GameCarouselItem::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::RightButton) {
        forceActiveFocus(Qt::MouseFocusReason);
        const int row = rowAt(event->position().x(), event->position().y());
        if (row >= 0 && row != CurrentPosition()) {
            SetCurrent(row, true);
        }
        emit contextMenuRequested(row, event->position().x(), event->position().y());
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton || count() == 0) {
        if (event->button() == Qt::LeftButton) {
            emit backgroundClicked();
        }
        event->accept();
        return;
    }
    forceActiveFocus(Qt::MouseFocusReason);
    pressed_ = true;
    dragging_ = false;
    press_pos_ = event->position();
    caught_ = false;
    if (position_anim_.state() == QAbstractAnimation::Running &&
        std::abs(position_anim_.endValue().toReal() - position_) > 0.5) {
        position_anim_.stop();
        caught_ = true;
    }
    press_row_ = caught_ ? -1 : rowAt(press_pos_.x(), press_pos_.y());
    update();
    event->accept();
}

void GameCarouselItem::mouseMoveEvent(QMouseEvent* event) {
    const QPointF pos = event->position();
    if (!pressed_ || !(event->buttons() & Qt::LeftButton)) {
        UpdateHover(pos);
        return;
    }
    const CarouselMetrics m = MetricsFor(boundingRect().size().toSize());
    if (!dragging_) {
        if (std::abs(pos.x() - press_pos_.x()) <
            QGuiApplication::styleHints()->startDragDistance()) {
            return;
        }
        dragging_ = true;
        setKeepMouseGrab(true);
        position_anim_.stop();
        const int grabbed = rowAt(press_pos_.x(), press_pos_.y());
        grab_position_ =
            grabbed >= 0 ? grabbed : std::clamp(int(std::lround(position_)), 0, count() - 1);
        grab_x_ = SlotCenterX(grab_position_ - position_, m);
        press_pos_ = pos;
        last_click_row_ = -1;
        drag_samples_.clear();
        drag_clock_.start();
        setCursor(Qt::ClosedHandCursor);
    }
    const qreal target_x = grab_x_ + (pos.x() - press_pos_.x()) * DragGain;
    const qreal raw = grab_position_ - DepthForSlotX(target_x, m);
    const qreal last = qreal(count() - 1);
    const auto resist = [](qreal over) { return 0.5 * over / (1.0 + over); };
    position_ = raw < 0.0 ? -resist(-raw) : raw > last ? last + resist(raw - last) : raw;

    drag_samples_.push_back({drag_clock_.elapsed(), raw});
    while (drag_samples_.size() > 2 && drag_samples_.back().ms - drag_samples_.front().ms > 100) {
        drag_samples_.erase(drag_samples_.begin());
    }
    pending_center_ = std::clamp(int(std::lround(position_)), 0, count() - 1);
    update();
}

void GameCarouselItem::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !pressed_) {
        event->accept();
        return;
    }
    pressed_ = false;
    setKeepMouseGrab(false);
    const QPointF pos = event->position();
    update();

    if (dragging_) {
        dragging_ = false;
        qreal velocity = 0.0;
        if (drag_samples_.size() >= 2) {
            const DragSample& first = drag_samples_.front();
            const DragSample& last = drag_samples_.back();
            if (drag_clock_.elapsed() - last.ms < 60 && last.ms > first.ms) {
                velocity = (last.position - first.position) * 1000.0 / qreal(last.ms - first.ms);
            }
        }
        const qreal carry =
            std::clamp(velocity * FlingSeconds, qreal(-MaxFlingCards), qreal(MaxFlingCards));
        const int target = std::clamp(int(std::lround(position_ + carry)), 0, count() - 1);
        const int duration =
            std::min(650, AnimationMs + 50 * int(std::abs(target - position_)));
        SetCurrent(target, false);
        MoveTo(target, duration);
        UpdateHover(pos);
        return;
    }

    if (caught_) {
        caught_ = false;
        last_click_row_ = -1;
        const int target = std::clamp(int(std::lround(position_)), 0, count() - 1);
        SetCurrent(target, true);
        return;
    }

    const int row = rowAt(pos.x(), pos.y());
    if (row < 0 || row != press_row_) {
        last_click_row_ = -1;
        if (row < 0 && press_row_ < 0) {
            emit backgroundClicked();
        }
        return;
    }
    last_click_row_ = row;
    last_click_center_ = row == CurrentPosition() && std::abs(position_ - row) < 0.05;
    if (!last_click_center_) {
        SetCurrent(row, true);
        UpdateHover(pos);
        return;
    }
    emit clicked(row);
}

void GameCarouselItem::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        event->accept();
        return;
    }
    pressed_ = false;
    if (last_click_row_ >= 0 && last_click_center_) {
        const int row = last_click_row_;
        last_click_row_ = -1;
        emit activated(row);
    }
    event->accept();
}
