// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/util/title_bar.h"

#include <QEvent>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQmlContext>
#include <QUrl>
#include <QWindow>

#include "yuzu/configuration/settings_theme.h"
#include "yuzu/util/theme_icon_provider.h"

TitleBarController::TitleBarController(QWidget* window, QObject* parent)
    : QObject{parent}, window_{window} {}

QString TitleBarController::title() const {
    return window_->windowTitle();
}

bool TitleBarController::maximized() const {
    return window_->isMaximized();
}

bool TitleBarController::hasWindowIcon() const {
    return !window_->windowIcon().isNull();
}

bool TitleBarController::canMinimize() const {
    return window_->windowFlags().testFlag(Qt::WindowMinimizeButtonHint);
}

bool TitleBarController::canMaximize() const {
    return window_->windowFlags().testFlag(Qt::WindowMaximizeButtonHint);
}

bool TitleBarController::canClose() const {
    return window_->windowFlags().testFlag(Qt::WindowCloseButtonHint);
}

void TitleBarController::minimize() {
    window_->showMinimized();
}

void TitleBarController::toggleMaximize() {
    if (!canMaximize()) {
        return;
    }
    if (window_->isMaximized()) {
        window_->showNormal();
    } else {
        window_->showMaximized();
    }
}

void TitleBarController::close() {
    window_->close();
}

void TitleBarController::startMove() {
    if (auto* handle = window_->windowHandle()) {
        handle->startSystemMove();
    }
}

void TitleBarController::NotifyChanged() {
    emit changed();
}

TitleBar::TitleBar(QWidget* window, QWidget* parent)
    : QQuickWidget{parent}, window_{window}, theme_{new SettingsTheme{this}},
      controller_{new TitleBarController{window, this}} {
    setObjectName(QStringLiteral("titleBar"));
    setClearColor(Qt::transparent);
    setAttribute(Qt::WA_TranslucentBackground);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider{window});
    rootContext()->setContextProperty(QStringLiteral("theme"), theme_);
    rootContext()->setContextProperty(QStringLiteral("titleBar"), controller_);
    setSource(QUrl{QStringLiteral("qrc:/qml/TitleBar.qml")});
    if (QQuickItem* root = rootObject()) {
        setFixedHeight(qRound(root->implicitHeight()));
    }
    window_->installEventFilter(this);
    RefreshTheme();
}

void TitleBar::RefreshTheme() {
    theme_->Update(qApp->palette());
}

bool TitleBar::IsCaptionPoint(const QPoint& position) const {
    QQuickItem* root = rootObject();
    if (root == nullptr || !isVisible()) {
        return false;
    }
    for (const char* name :
         {"titleBarMinimizeButton", "titleBarMaximizeButton", "titleBarCloseButton"}) {
        auto* item = root->findChild<QQuickItem*>(QString::fromLatin1(name));
        if (item == nullptr || !item->isVisible()) {
            continue;
        }
        const QPointF origin = item->mapToItem(root, QPointF{0.0, 0.0});
        const QRectF rect{origin, QSizeF{item->width(), item->height()}};
        if (rect.contains(position)) {
            return false;
        }
    }
    return true;
}

void TitleBar::changeEvent(QEvent* event) {
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        theme_->Update(qApp->palette());
    }
    QQuickWidget::changeEvent(event);
}

bool TitleBar::eventFilter(QObject* watched, QEvent* event) {
    if (watched == window_) {
        switch (event->type()) {
        case QEvent::WindowTitleChange:
        case QEvent::WindowIconChange:
        case QEvent::WindowStateChange:
            controller_->NotifyChanged();
            break;
        default:
            break;
        }
    }
    return QQuickWidget::eventFilter(watched, event);
}
