// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/util/qml_dialog.h"

#include <QEvent>
#include <QPalette>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWidget>
#include <QVBoxLayout>

#include "yuzu/configuration/settings_theme.h"
#include "yuzu/util/theme_icon_provider.h"
#include "yuzu/util/title_bar.h"
#include "yuzu/util/window_decoration.h"

QmlDialog::QmlDialog(QWidget* parent) : QDialog{parent}, theme{new SettingsTheme{this}} {
    WindowChrome::PrepareWindow(this);
    view = new QQuickWidget{this};
    view->setObjectName(QStringLiteral("qmlDialogView"));
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider{this});
    view->rootContext()->setContextProperty(QStringLiteral("theme"), theme);
    view->rootContext()->setContextProperty(QStringLiteral("dialog"), this);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(view);
    RefreshPalette();
}

QmlDialog::~QmlDialog() {
    view->setSource(QUrl{});
}

void QmlDialog::Expose(const QString& name, QObject* object) {
    view->rootContext()->setContextProperty(name, object);
}

void QmlDialog::LoadQml(const QUrl& source) {
    view->setSource(source);
    if (QObject* root = view->rootObject()) {
        QSize size{root->property("implicitWidth").toInt(),
                   root->property("implicitHeight").toInt()};
        if (size.isValid() && !size.isEmpty()) {
            const bool decorated =
                qApp->property("eglantineWindowDecorationActive").toBool() &&
                (WindowChrome::IsDecorated(this) || WindowChrome::CanDecorate(this));
            if (decorated) {
                size.rwidth() += 2 * TitleBarCornerRadius;
                size.rheight() +=
                    TitleBarCornerRadius + qMax(30, theme->fontSize() + 18);
            }
            resize(size);
        }
    }
}

void QmlDialog::RefreshPalette() {
    const QPalette current = palette();
    theme->Update(current);
    view->setClearColor(current.color(QPalette::Window));
}

void QmlDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        RefreshPalette();
    }
    QDialog::changeEvent(event);
}
