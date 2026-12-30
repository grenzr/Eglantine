// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QPixmap>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QVariantAnimation>

#include "common/common_types.h"

class HomeBackground;

class HomeBackdropItem : public QQuickPaintedItem {
    Q_OBJECT

    Q_PROPERTY(QObject* background READ background WRITE setBackground NOTIFY backgroundChanged)
    Q_PROPERTY(QString bannerProgramId READ bannerProgramId WRITE setBannerProgramId NOTIFY
                   bannerChanged)
    Q_PROPERTY(bool bannerMode READ bannerMode WRITE setBannerMode NOTIFY bannerChanged)
    Q_PROPERTY(int topFade READ topFade WRITE setTopFade NOTIFY appearanceChanged)
    Q_PROPERTY(int revision READ revision WRITE setRevision NOTIFY appearanceChanged)
    Q_PROPERTY(bool scrim READ scrim WRITE setScrim NOTIFY appearanceChanged)
    Q_PROPERTY(bool hasImage READ hasImage NOTIFY frameChanged)

public:
    explicit HomeBackdropItem(QQuickItem* parent = nullptr);
    ~HomeBackdropItem() override;

    void paint(QPainter* painter) override;

    [[nodiscard]] QObject* background() const;
    void setBackground(QObject* background);
    [[nodiscard]] QString bannerProgramId() const;
    void setBannerProgramId(const QString& program_id);
    [[nodiscard]] bool bannerMode() const {
        return banner_mode_;
    }
    void setBannerMode(bool banner_mode);
    [[nodiscard]] int topFade() const {
        return top_fade_;
    }
    void setTopFade(int top_fade);
    [[nodiscard]] int revision() const {
        return revision_;
    }
    void setRevision(int revision);
    [[nodiscard]] bool scrim() const {
        return scrim_;
    }
    void setScrim(bool scrim);
    [[nodiscard]] bool hasImage() const;

    Q_INVOKABLE void refreshBanner();

signals:
    void frameChanged();
    void backgroundChanged();
    void bannerChanged();
    void appearanceChanged();

protected:
    void geometryChange(const QRectF& new_geometry, const QRectF& old_geometry) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
    void LoadBanner();
    void ShowBanner(const QPixmap& banner);
    void PaintBackdrop(QPainter& painter, const QRectF& area, qreal dpr);
    void PaintBackground(QPainter& painter, const QRectF& area, qreal dpr, const QColor& scrim);

    QPointer<HomeBackground> background_;
    QTimer resize_timer_;
    QVariantAnimation banner_anim_;
    QPixmap cached_;
    QPixmap banner_from_;
    QPixmap banner_to_;
    QSize cached_size_;
    qint64 cached_key_ = 0;
    qreal banner_alpha_ = 1.0;
    u64 banner_id_ = 0;
    int top_fade_ = 0;
    int revision_ = 0;
    bool banner_mode_ = false;
    bool banner_from_snapshot_ = false;
    bool scrim_ = true;
    u64 banner_request_ = 0;
};
