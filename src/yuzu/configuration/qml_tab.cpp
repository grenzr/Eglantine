// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/configuration/qml_tab.h"

#include <utility>

#include <QEvent>
#include <QPalette>
#include <QPropertyAnimation>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "yuzu/util/theme_icon_provider.h"

namespace ConfigurationShared {

QmlTab::QmlTab(std::shared_ptr<std::vector<Tab*>> group, QWidget* parent)
    : Tab(std::move(group), parent), view_{std::make_unique<QQuickWidget>(this)} {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(view_.get());

    view_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view_->setClearColor(palette().color(QPalette::Window));
    view_->engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider{this});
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

void QmlTab::AddSearchItem(QString title, QString group, QString description, QString anchor) {
    if (anchor.isEmpty()) {
        anchor = group;
    }
    search_items_.push_back({std::move(title), std::move(group), std::move(description),
                             std::move(anchor)});
}

void QmlTab::ClearSearchItems() {
    search_items_.clear();
}

void QmlTab::PreparePage(QWidget* page) {
    auto* tab = qobject_cast<QmlTab*>(page);
    if (tab == nullptr || tab->loaded_ || tab->pending_ || tab->source_.isEmpty()) {
        return;
    }
    tab->pending_ = std::make_unique<QQmlComponent>(tab->view_->engine(), tab->source_,
                                                    QQmlComponent::Asynchronous);
}

void QmlTab::LoadPendingQml() {
    if (loaded_ || source_.isEmpty()) {
        return;
    }
    loaded_ = true;
    view_->setSource(source_);
    pending_.reset();
}

bool QmlTab::eventFilter(QObject* watched, QEvent* event) {
    if (watched == view_.get() && event->type() == QEvent::Show) {
        LoadPendingQml();
        if (auto* root = view_->rootObject()) {
            auto* fade = new QPropertyAnimation(root, "opacity", root);
            fade->setDuration(SettingsTheme::hoverDuration());
            fade->setStartValue(0.65);
            fade->setEndValue(1.0);
            fade->setEasingCurve(QEasingCurve::OutCubic);
            fade->start(QAbstractAnimation::DeleteWhenStopped);
        }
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
