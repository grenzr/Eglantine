// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/util/qml_status_bar.h"

#include <algorithm>

#include <QApplication>
#include <QEvent>
#include <QIcon>
#include <QPixmap>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QScreen>
#include <QToolTip>
#include <QtMath>

#include "yuzu/configuration/settings_theme.h"
#include "yuzu/util/qml_menu.h"

StatusItem::StatusItem(Kind kind, const QString& name, const QString& role, bool stretch,
                       QObject* parent)
    : QObject{parent}, role_{role}, kind_{kind}, stretch_{stretch} {
    setObjectName(name);
}

void StatusItem::setText(const QString& text) {
    if (text_ == text) {
        return;
    }
    text_ = text;
    emit changed();
}

void StatusItem::clear() {
    setText({});
}

void StatusItem::setToolTip(const QString& tool_tip) {
    if (tool_tip_ == tool_tip) {
        return;
    }
    tool_tip_ = tool_tip;
    emit changed();
}

void StatusItem::setVisible(bool visible) {
    if (visible_ == visible) {
        return;
    }
    visible_ = visible;
    emit changed();
}

void StatusItem::show() {
    setVisible(true);
}

void StatusItem::hide() {
    setVisible(false);
}

void StatusItem::setEnabled(bool enabled) {
    if (enabled_ == enabled) {
        return;
    }
    enabled_ = enabled;
    emit changed();
}

void StatusItem::setDisabled(bool disabled) {
    setEnabled(!disabled);
}

void StatusItem::setCheckable(bool checkable) {
    if (checkable_ == checkable) {
        return;
    }
    checkable_ = checkable;
    emit changed();
}

void StatusItem::setChecked(bool checked) {
    if (!checkable_ || checked_ == checked) {
        return;
    }
    checked_ = checked;
    emit changed();
    emit toggled(checked_);
}

void StatusItem::setTextColor(const QColor& color) {
    const QColor normalized = color.isValid() ? color : QColor{0, 0, 0, 0};
    if (text_color_ == normalized) {
        return;
    }
    text_color_ = normalized;
    emit changed();
}

void StatusItem::setIcon(const QIcon& icon) {
    const QString source = QmlMenu::IconSource(icon);
    if (icon_source_ == source) {
        return;
    }
    icon_source_ = source;
    emit changed();
}

void StatusItem::setPixmap(const QPixmap& pixmap) {
    setIcon(pixmap.isNull() ? QIcon{} : QIcon{pixmap});
}

QPoint StatusItem::mapToGlobal(const QPoint& local) const {
    if (!view_) {
        return local;
    }
    return view_->mapToGlobal(geometry_.topLeft() + local);
}

void StatusItem::SetView(QWidget* view) {
    view_ = view;
}

void StatusItem::click() {
    if (!enabled_ || !visible_) {
        return;
    }
    if (checkable_) {
        checked_ = !checked_;
        emit changed();
        emit toggled(checked_);
    }
    emit clicked();
}

void StatusItem::requestContextMenu(qreal x, qreal y) {
    emit customContextMenuRequested(QPoint{qRound(x), qRound(y)});
}

void StatusItem::scroll(int angle_delta) {
    emit wheelScrolled(angle_delta);
}

void StatusItem::showToolTip(qreal x, qreal y) {
    if (view_ && !tool_tip_.isEmpty()) {
        QToolTip::showText(mapToGlobal(QPoint{qRound(x), qRound(y)}), tool_tip_, view_);
    }
}

void StatusItem::hideToolTip() {
    QToolTip::hideText();
}

void StatusItem::setGeometry(qreal x, qreal y, qreal width, qreal height) {
    geometry_ = QRect{qRound(x), qRound(y), qRound(width), qRound(height)};
}

QmlStatusBar::QmlStatusBar(QWidget* parent)
    : QQuickWidget{parent}, theme_{new SettingsTheme{this}} {
    setObjectName(QStringLiteral("statusbar"));
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setFocusPolicy(Qt::StrongFocus);
    setClearColor(Qt::transparent);
    setAttribute(Qt::WA_TranslucentBackground);
    QmlMenu::InstallIconProvider(engine());
    theme_->Update(parent != nullptr ? parent->palette() : qApp->palette());
    rootContext()->setContextProperty(QStringLiteral("theme"), theme_);
    rootContext()->setContextProperty(QStringLiteral("statusBar"), this);
    message_timer_.setSingleShot(true);
    connect(&message_timer_, &QTimer::timeout, this, &QmlStatusBar::clearMessage);
    setSource(QUrl{QStringLiteral("qrc:/qml/StatusBar.qml")});
    if (QQuickItem* root = rootObject()) {
        setFixedHeight(qCeil(root->implicitHeight()));
    }
}

QmlStatusBar::~QmlStatusBar() {
    for (const QPointer<StatusItem>& item : items_) {
        if (item) {
            item->disconnect(this);
        }
    }
}

StatusItem* QmlStatusBar::AddItem(StatusItem::Kind kind, const QString& name, const QString& role,
                                  bool stretch) {
    auto* item = new StatusItem{kind, name, role, stretch, this};
    AddItem(item);
    return item;
}

void QmlStatusBar::AddItem(StatusItem* item) {
    item->SetView(this);
    items_.push_back(item);
    connect(item, &QObject::destroyed, this, [this] {
        items_.removeAll(nullptr);
        emit itemsChanged();
    });
    emit itemsChanged();
}

QList<QObject*> QmlStatusBar::items() const {
    QList<QObject*> list;
    for (const QPointer<StatusItem>& item : items_) {
        if (item) {
            list.push_back(item.data());
        }
    }
    return list;
}

void QmlStatusBar::showMessage(const QString& message, int timeout) {
    message_ = message;
    emit messageChanged(message_);
    if (timeout > 0) {
        message_timer_.start(timeout);
    } else {
        message_timer_.stop();
    }
}

void QmlStatusBar::clearMessage() {
    message_timer_.stop();
    if (message_.isEmpty()) {
        return;
    }
    message_.clear();
    emit messageChanged(message_);
}

void QmlStatusBar::SetBadgeColors(const QColor& accurate, const QColor& fast,
                                  const QColor& accurate_text) {
    const auto normalized = [](const QColor& color) {
        return color.isValid() ? color : QColor{0, 0, 0, 0};
    };
    gpu_accurate_ = normalized(accurate);
    gpu_fast_ = normalized(fast);
    gpu_accurate_text_ = normalized(accurate_text);
    emit badgeChanged();
}

void QmlStatusBar::setRoundedBottom(bool rounded) {
    if (rounded_bottom_ == rounded) {
        return;
    }
    rounded_bottom_ = rounded;
    emit badgeChanged();
}

void QmlStatusBar::changeEvent(QEvent* event) {
    if (event->type() == QEvent::PaletteChange) {
        theme_->Update(palette());
    }
    QQuickWidget::changeEvent(event);
}

QmlSliderPopup::QmlSliderPopup(QWidget* parent)
    : QQuickWidget{parent}, theme_{new SettingsTheme{this}} {
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setObjectName(QStringLiteral("volume_slider"));
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setClearColor(Qt::transparent);
    setAttribute(Qt::WA_TranslucentBackground);
    theme_->Update(parent != nullptr ? parent->palette() : qApp->palette());
    rootContext()->setContextProperty(QStringLiteral("theme"), theme_);
    rootContext()->setContextProperty(QStringLiteral("slider"), this);
    setSource(QUrl{QStringLiteral("qrc:/qml/SliderPopup.qml")});
}

void QmlSliderPopup::setValue(int value) {
    value = std::clamp(value, 0, maximum_);
    if (value_ == value) {
        return;
    }
    value_ = value;
    emit valueChanged(value_);
}

void QmlSliderPopup::userSetValue(int value) {
    setValue(value);
}

void QmlSliderPopup::setMaximum(int maximum) {
    maximum_ = std::max(0, maximum);
    emit rangeChanged();
    setValue(value_);
}

void QmlSliderPopup::setPageStep(int step) {
    page_step_ = std::max(1, step);
    emit rangeChanged();
}

void QmlSliderPopup::PopupAbove(const QPoint& global_bottom_left, int width) {
    theme_->Update(qApp->palette());
    int height = 40;
    if (QQuickItem* root = rootObject()) {
        height = qCeil(root->implicitHeight());
    }
    const int popup_width = std::max(200, width);
    QPoint top_left{global_bottom_left.x(), global_bottom_left.y() - height};
    if (QScreen* screen = QGuiApplication::screenAt(global_bottom_left)) {
        const QRect available = screen->availableGeometry();
        top_left.setX(std::clamp(top_left.x(), available.left(),
                                 std::max(available.left(), available.right() - popup_width)));
        top_left.setY(std::max(available.top(), top_left.y()));
    }
    setGeometry(QRect{top_left, QSize{popup_width, height}});
    show();
    setFocus(Qt::PopupFocusReason);
}
