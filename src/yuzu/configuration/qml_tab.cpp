// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/configuration/qml_tab.h"

#include <QEvent>
#include <QPalette>
#include <QQmlContext>
#include <QQuickWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace ConfigurationShared {

QmlTab::QmlTab(std::shared_ptr<std::vector<Tab*>> group, QWidget* parent)
    : Tab(std::move(group), parent), view_{std::make_unique<QQuickWidget>(this)} {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(view_.get());

    view_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view_->setClearColor(palette().color(QPalette::Window));
    view_->rootContext()->setContextProperty(QStringLiteral("theme"), &theme_);
    view_->rootContext()->setContextProperty(QStringLiteral("settingsPageWidget"), this);
    view_->installEventFilter(this);
    RefreshPalette();
}

QmlTab::~QmlTab() = default;

void QmlTab::Expose(const QString& name, QObject* object) {
    view_->rootContext()->setContextProperty(name, object);
}

void QmlTab::LoadQml(const QUrl& source) {
    source_ = source;
    if (isVisible()) {
        LoadPendingQml();
    }
}

void QmlTab::LoadPendingQml() {
    if (loaded_ || source_.isEmpty()) {
        return;
    }
    loaded_ = true;
    view_->setSource(source_);
}

bool QmlTab::eventFilter(QObject* watched, QEvent* event) {
    if (watched == view_.get() && event->type() == QEvent::Show) {
        LoadPendingQml();
    }
    return Tab::eventFilter(watched, event);
}

void QmlTab::RefreshPalette() {
    const QPalette current = palette();
    theme_.Update(current);
    view_->setClearColor(current.color(QPalette::Window));
}

void QmlTab::changeEvent(QEvent* event) {
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        RefreshPalette();
    }
    Tab::changeEvent(event);
}

}
