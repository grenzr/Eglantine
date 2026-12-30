// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <vector>

#include <QElapsedTimer>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QString>
#include <QTimer>
#include <QVariantAnimation>

#include "common/common_types.h"

class GameRowsModel;

class GameCarouselItem : public QQuickPaintedItem {
    Q_OBJECT

    Q_PROPERTY(QObject* model READ model WRITE setModel NOTIFY modelChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY
                   currentIndexChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool populating READ populating WRITE setPopulating NOTIFY populatingChanged)
    Q_PROPERTY(int revision READ revision WRITE setRevision NOTIFY layoutChanged)
    Q_PROPERTY(QString centeredProgramId READ centeredProgramId NOTIFY centeredGameChanged)
    Q_PROPERTY(qreal slotBottom READ slotBottom NOTIFY layoutChanged)
    Q_PROPERTY(int titleReserve READ titleReserve NOTIFY layoutChanged)
    Q_PROPERTY(int pagerReserve READ pagerReserve CONSTANT)
    Q_PROPERTY(qreal revealOpacity READ revealOpacity NOTIFY layoutChanged)
    Q_PROPERTY(QString announcement READ announcement NOTIFY announcementChanged)

public:
    explicit GameCarouselItem(QQuickItem* parent = nullptr);
    ~GameCarouselItem() override;

    void paint(QPainter* painter) override;

    [[nodiscard]] QObject* model() const;
    void setModel(QObject* model);
    [[nodiscard]] int currentIndex() const {
        return current_;
    }
    void setCurrentIndex(int row);
    [[nodiscard]] int count() const;
    [[nodiscard]] bool populating() const {
        return populating_;
    }
    void setPopulating(bool populating);
    [[nodiscard]] int revision() const {
        return revision_;
    }
    void setRevision(int revision);
    [[nodiscard]] QString centeredProgramId() const;
    [[nodiscard]] u64 CenteredProgramId() const;
    [[nodiscard]] qreal slotBottom() const;
    [[nodiscard]] int titleReserve() const;
    [[nodiscard]] int pagerReserve() const;
    [[nodiscard]] qreal revealOpacity() const {
        return reveal_opacity_;
    }
    [[nodiscard]] QString announcement() const {
        return announcement_;
    }

    Q_INVOKABLE void step(int direction);
    Q_INVOKABLE int rowAt(qreal x, qreal y) const;

signals:
    void modelChanged();
    void currentIndexChanged();
    void countChanged();
    void populatingChanged();
    void layoutChanged();
    void centeredGameChanged();
    void announcementChanged();
    void clicked(int row);
    void activated(int row);
    void backgroundClicked();
    void contextMenuRequested(int row, qreal x, qreal y);

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void geometryChange(const QRectF& new_geometry, const QRectF& old_geometry) override;

private:
    [[nodiscard]] int CurrentPosition() const;
    [[nodiscard]] QModelIndex SourceAt(int row) const;
    void MoveTo(int position, int duration_ms = -1);
    void Bounce(int direction);
    void UpdateHover(const QPointF& pos);
    void Relayout();
    void ScheduleRelayout();
    void Announce();
    void SetCurrent(int row, bool move);

    QPointer<GameRowsModel> model_;
    QVariantAnimation position_anim_;
    QVariantAnimation reveal_anim_;
    QTimer settle_timer_;
    QTimer loading_timer_;
    QElapsedTimer loading_clock_;
    QElapsedTimer drag_clock_;
    QString restore_path_;
    QString announcement_;
    struct DragSample {
        qint64 ms;
        qreal position;
    };
    std::vector<DragSample> drag_samples_;
    QPointF press_pos_;
    qreal position_ = 0.0;
    qreal reveal_opacity_ = 1.0;
    qreal grab_x_ = 0.0;
    int current_ = -1;
    int pending_center_ = -1;
    int wheel_accum_ = 0;
    int grab_position_ = 0;
    int press_row_ = -1;
    int last_click_row_ = -1;
    int hover_position_ = -1;
    int revision_ = 0;
    bool populating_ = false;
    bool relayout_queued_ = false;
    bool pressed_ = false;
    bool dragging_ = false;
    bool caught_ = false;
    bool last_click_center_ = false;
};
