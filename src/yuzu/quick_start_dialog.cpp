// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/quick_start_dialog.h"

#include <utility>

#include <QCloseEvent>
#include <QEvent>
#include <QGuiApplication>
#include <QPalette>
#include <QQmlContext>
#include <QQuickWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "yuzu/configuration/settings_theme.h"
#include "yuzu/util/title_bar.h"
#include "yuzu/util/window_decoration.h"
#include "yuzu/quick_start_model.h"
#include "yuzu/util/theme_icon_provider.h"

QuickStartDialog::QuickStartDialog(QWidget* parent, QuickStartSetup setup)
    : QDialog{parent},
      model{std::make_unique<QuickStartModel>(std::move(setup), this)}, theme{new SettingsTheme{this}} {
    setObjectName(QStringLiteral("quickStartDialog"));
    setWindowTitle(tr("Quick Start"));
    setModal(true);
    WindowChrome::PrepareWindow(this);
    if (parent != nullptr) {
        setWindowIcon(parent->windowIcon());
    }
    setMinimumSize(720, 520);

    view = new QQuickWidget(this);
    view->setObjectName(QStringLiteral("quickStartView"));
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->setClearColor(palette().color(QPalette::Window));
    view->engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider{this});
    view->rootContext()->setContextProperty(QStringLiteral("theme"), theme);
    view->rootContext()->setContextProperty(QStringLiteral("quickStart"), model.get());
    view->setSource(QUrl{QStringLiteral("qrc:/qml/QuickStart.qml")});

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(TitleBarCornerRadius, 0, TitleBarCornerRadius,
                               TitleBarCornerRadius);
    layout->addWidget(view);

    connect(model.get(), &QuickStartModel::finished, this, &QDialog::accept);
    connect(model.get(), &QuickStartModel::skipped, this, [this] { QDialog::reject(); });
    resize(880, 640);
}

QuickStartDialog::~QuickStartDialog() {
    view->setSource(QUrl{});
}

void QuickStartDialog::RefreshGames() {
    model->refreshGames();
}

QuickStartResult QuickStartDialog::chosenResult() const {
    return model->result();
}

void QuickStartDialog::reject() {
    if (model->importing()) {
        return;
    }
    model->skip();
}

void QuickStartDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        const QPalette palette = qApp->palette();
        theme->Update(palette);
        view->setClearColor(palette.color(QPalette::Window));
    }
    QDialog::changeEvent(event);
}

void QuickStartDialog::closeEvent(QCloseEvent* event) {
    if (model->importing()) {
        event->ignore();
        return;
    }
    QDialog::closeEvent(event);
}
