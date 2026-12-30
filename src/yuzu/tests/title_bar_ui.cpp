// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "title_bar_ui.h"

#include <filesystem>
#include <memory>

#include <QApplication>
#include <QColor>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QPalette>
#include <QPointer>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>
#include <QVBoxLayout>
#include <QWindow>
#include <qpa/qwindowsysteminterface.h>

#include "common/fs/path_util.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/configuration/settings_theme.h"
#include "yuzu/util/title_bar.h"
#include "yuzu/util/window_decoration.h"

namespace {

QString EvidenceDir() {
    return qEnvironmentVariable("EGLANTINE_UI_EVIDENCE_DIR");
}

void AppendEvidence(const QString& name, const QString& text) {
    const QString directory = EvidenceDir();
    if (directory.isEmpty()) {
        return;
    }
    QDir{}.mkpath(directory);
    QFile file{directory + QStringLiteral("/") + name};
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        return;
    }
    QTextStream stream{&file};
    stream << text << Qt::endl;
}

void SaveScreenshot(QWidget* widget, const QString& name) {
    const QString directory = EvidenceDir();
    if (directory.isEmpty() || widget == nullptr) {
        return;
    }
    QCoreApplication::processEvents();
    QDir{}.mkpath(directory);
    widget->grab().save(directory + QStringLiteral("/") + name);
}

void ApplyTheme(const std::string& theme_id) {
    const auto& theme = UISettings::GetTheme(theme_id);
    const QPalette palette = UISettings::MakePalette(theme);
    qApp->setPalette(palette);
    QFile stylesheet(QStringLiteral(":/appearance/widgets.qss"));
    if (!stylesheet.open(QFile::ReadOnly)) {
        return;
    }
    QString rules = QString::fromUtf8(stylesheet.readAll());
    const bool dark_check_ink = qGray(palette.color(QPalette::HighlightedText).rgb()) < 128;
    rules.replace(QStringLiteral("@check-ink@"),
                  dark_check_ink ? QStringLiteral("dark") : QStringLiteral("light"));
    rules.replace(QStringLiteral("@menu-bar-background@"),
                  palette.color(QPalette::Window).name());
    const QColor border = SettingsTheme::Border(palette);
    rules.replace(QStringLiteral("@border@"),
                  border.alpha() == 0 ? QStringLiteral("transparent") : border.name());
    rules.replace(QStringLiteral("@gpu-accurate-background@"), QStringLiteral("transparent"));
    rules.replace(QStringLiteral("@gpu-accurate-border@"), QStringLiteral("none"));
    rules.replace(QStringLiteral("@gpu-accurate-text@"), QStringLiteral("palette(button-text)"));
    rules.replace(QStringLiteral("@gpu-fast-background@"), QStringLiteral("transparent"));
    rules.replace(QStringLiteral("@gpu-fast-border@"), QStringLiteral("none"));
    rules.replace(QStringLiteral("@gpu-fast-text@"), QStringLiteral("palette(button-text)"));
    qApp->setStyleSheet(rules);
}

struct TitleBarWindow {
    std::unique_ptr<QWidget> window;
    TitleBar* title_bar{};
};

std::unique_ptr<TitleBarWindow> MakeWindow() {
    auto fixture = std::make_unique<TitleBarWindow>();
    fixture->window = std::make_unique<QWidget>();
    fixture->window->setWindowTitle(QStringLiteral("Eglantine"));
    fixture->window->setWindowIcon(QIcon(QStringLiteral(":/img/eglantine.ico")));
    auto* layout = new QVBoxLayout(fixture->window.get());
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    fixture->title_bar = new TitleBar(fixture->window.get());
    layout->addWidget(fixture->title_bar);
    layout->addWidget(new QLabel(QStringLiteral("Content")));
    fixture->window->resize(720, 240);
    fixture->window->show();
    QCoreApplication::processEvents();
    return fixture;
}

TitleBar* FindTitleBar(QWidget* window) {
    return window->findChildren<TitleBar*>(QString(), Qt::FindDirectChildrenOnly).value(0);
}

QQuickItem* FindItem(QWidget* window, const char* name) {
    TitleBar* const title_bar = FindTitleBar(window);
    if (title_bar == nullptr || title_bar->rootObject() == nullptr) {
        return nullptr;
    }
    return title_bar->rootObject()->findChild<QQuickItem*>(QString::fromLatin1(name));
}

void ClickItem(TitleBar* title_bar, QQuickItem* item) {
    if (title_bar == nullptr || item == nullptr) {
        return;
    }
    const QPointF scene = item->mapToScene(QPointF{item->width() / 2, item->height() / 2});
    QTest::mouseClick(title_bar, Qt::LeftButton, Qt::NoModifier, scene.toPoint());
}

}

void TitleBarUiTest::titleFollowsWindowTitle() {
    auto fixture = MakeWindow();
    auto* title = FindItem(fixture->window.get(), "titleBarTitle");
    QVERIFY(title != nullptr);
    QCOMPARE(title->property("text").toString(), QStringLiteral("Eglantine"));

    fixture->window->setWindowTitle(QStringLiteral("Eglantine | Game"));
    QCoreApplication::processEvents();
    QCOMPARE(title->property("text").toString(), QStringLiteral("Eglantine | Game"));
}

void TitleBarUiTest::windowButtonsAreAccessible() {
    auto fixture = MakeWindow();
    for (const char* name : {"titleBarMinimizeButton", "titleBarMaximizeButton",
                             "titleBarCloseButton"}) {
        auto* button = FindItem(fixture->window.get(), name);
        QVERIFY2(button != nullptr, name);
        QVERIFY2(!button->property("description").toString().isEmpty(), name);
        QVERIFY2(button->isVisible(), name);
    }
    QCOMPARE(FindItem(fixture->window.get(), "titleBarMaximizeButton")
                 ->property("description")
                 .toString(),
             QStringLiteral("Maximize"));
}

void TitleBarUiTest::maximizeButtonReflectsWindowState() {
    auto fixture = MakeWindow();
    TitleBar* const title_bar = FindTitleBar(fixture->window.get());
    QVERIFY(title_bar != nullptr);
    auto* maximize = FindItem(fixture->window.get(), "titleBarMaximizeButton");
    QVERIFY(maximize != nullptr);

    ClickItem(title_bar, maximize);
    QCoreApplication::processEvents();
    QVERIFY(fixture->window->isMaximized());
    QCOMPARE(maximize->property("description").toString(), QStringLiteral("Restore"));

    ClickItem(title_bar, maximize);
    QCoreApplication::processEvents();
    QVERIFY(!fixture->window->isMaximized());
    QCOMPARE(maximize->property("description").toString(), QStringLiteral("Maximize"));
}

void TitleBarUiTest::closeButtonClosesWindow() {
    auto fixture = MakeWindow();
    TitleBar* const title_bar = FindTitleBar(fixture->window.get());
    auto* close = FindItem(fixture->window.get(), "titleBarCloseButton");
    QVERIFY(title_bar != nullptr);
    QVERIFY(close != nullptr);

    ClickItem(title_bar, close);
    QCoreApplication::processEvents();
    QVERIFY(!fixture->window->isVisible());
}

void TitleBarUiTest::titleBarRendersInEveryTheme() {
    auto fixture = MakeWindow();
    for (const auto& preset : UISettings::themes) {
        const char* theme = preset.id;
        ApplyTheme(theme);
        const QColor border = SettingsTheme::Border(qApp->palette());
        QCOMPARE(border.alpha() == 255, preset.high_contrast);
        QCoreApplication::processEvents();
        const QPixmap grab = fixture->title_bar->grab();
        QVERIFY2(!grab.isNull(), theme);
        SaveScreenshot(fixture->window.get(),
                       QStringLiteral("title-bar-%1.png").arg(QString::fromLatin1(theme)));
        AppendEvidence(QStringLiteral("title-bar.txt"),
                       QStringLiteral("%1: %2x%3")
                           .arg(QString::fromLatin1(theme))
                           .arg(grab.width())
                           .arg(grab.height()));
    }
}

void TitleBarUiTest::titleBarThemeFollowsPaletteChange() {
    auto fixture = MakeWindow();
    auto* theme = fixture->title_bar->findChild<SettingsTheme*>();
    QVERIFY(theme != nullptr);

    ApplyTheme("default_light");
    QCoreApplication::processEvents();
    QCOMPARE(theme->window(), qApp->palette().color(QPalette::Window));

    ApplyTheme("default_dark");
    QCoreApplication::processEvents();
    QCOMPARE(theme->window(), qApp->palette().color(QPalette::Window));
    QVERIFY(theme->isDark());
}

void TitleBarUiTest::dialogGetsCustomDecoration() {
    UISettings::values.custom_window_decoration = true;
    WindowDecoration decoration{qApp};
    QDialog dialog;
    dialog.setWindowTitle(QStringLiteral("Decoration Test"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(QStringLiteral("Content")));
    const int original_top = layout->contentsMargins().top();
    dialog.resize(420, 160);
    dialog.show();
    QCoreApplication::processEvents();

    QVERIFY(dialog.property("eglantineWindowDecoration").toBool());
#ifndef _WIN32
    QVERIFY(dialog.windowFlags().testFlag(Qt::FramelessWindowHint));
#endif
    const auto title_bars = dialog.findChildren<TitleBar*>(QString(), Qt::FindDirectChildrenOnly);
    QCOMPARE(title_bars.size(), 1);
    TitleBar* title_bar = title_bars.first();
    QCOMPARE(title_bar->width(), dialog.width());
    QCOMPARE(dialog.layout()->contentsMargins().top(), original_top + title_bar->height());
    QVERIFY(!dialog.mask().isEmpty());

    auto* title_item = FindItem(&dialog, "titleBarTitle");
    QVERIFY(title_item != nullptr);
    QCOMPARE(title_item->property("text").toString(), QStringLiteral("Decoration Test"));

    auto* maximize = FindItem(&dialog, "titleBarMaximizeButton");
    QVERIFY(maximize != nullptr);
    QVERIFY(!maximize->isVisible());
    auto* close = FindItem(&dialog, "titleBarCloseButton");
    QVERIFY(close != nullptr);
    QVERIFY(close->isVisible());

    SaveScreenshot(&dialog, QStringLiteral("decorated-dialog.png"));
}

void TitleBarUiTest::fixedSizeDialogGrowsForTitleBar() {
    UISettings::values.custom_window_decoration = true;
    WindowDecoration decoration{qApp};
    QDialog dialog;
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(QStringLiteral("Small")));
    dialog.setFixedSize(240, 120);
    dialog.show();
    QCoreApplication::processEvents();

    const auto title_bars = dialog.findChildren<TitleBar*>(QString(), Qt::FindDirectChildrenOnly);
    QCOMPARE(title_bars.size(), 1);
    QVERIFY(dialog.height() >= 120 + title_bars.first()->height());
}

void TitleBarUiTest::framelessAndSkippedWindowsKeepNativeDecoration() {
    UISettings::values.custom_window_decoration = true;
    WindowDecoration decoration{qApp};

    QDialog frameless;
    frameless.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    new QVBoxLayout(&frameless);
    frameless.show();
    QCoreApplication::processEvents();
    QVERIFY(frameless.findChildren<TitleBar*>(QString(), Qt::FindDirectChildrenOnly).isEmpty());

    QDialog skipped;
    skipped.setProperty("eglantineSkipWindowDecoration", true);
    new QVBoxLayout(&skipped);
    skipped.show();
    QCoreApplication::processEvents();
    QVERIFY(skipped.findChildren<TitleBar*>(QString(), Qt::FindDirectChildrenOnly).isEmpty());
}

void TitleBarUiTest::decoratedDialogClosesFromTitleBar() {
    UISettings::values.custom_window_decoration = true;
    WindowDecoration decoration{qApp};
    QDialog dialog;
    new QVBoxLayout(&dialog);
    dialog.show();
    QCoreApplication::processEvents();

    auto* close = FindItem(&dialog, "titleBarCloseButton");
    QVERIFY(close != nullptr);
    ClickItem(FindTitleBar(&dialog), close);
    QCoreApplication::processEvents();
    QVERIFY(!dialog.isVisible());
}

void TitleBarUiTest::roundedCornersFollowTheme() {
    ApplyTheme("default_dark");
    UISettings::values.custom_window_decoration = true;
    WindowDecoration decoration{qApp};
    QDialog dialog;
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(QStringLiteral("Content")));
    dialog.resize(400, 200);
    dialog.show();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();

    const auto title_bars = dialog.findChildren<TitleBar*>(QString(), Qt::FindDirectChildrenOnly);
    QCOMPARE(title_bars.size(), 1);
    TitleBar* title_bar = title_bars.first();

    QImage title_image(title_bar->size(), QImage::Format_ARGB32_Premultiplied);
    title_image.fill(Qt::magenta);
    title_bar->render(&title_image, QPoint(), QRegion(), QWidget::DrawChildren);
    QCOMPARE(title_image.pixelColor(0, 0), QColor(Qt::magenta));
    QCOMPARE(title_image.pixelColor(title_bar->width() - 1, 0), QColor(Qt::magenta));
    QVERIFY(title_image.pixelColor(title_bar->width() / 2, title_bar->height() / 2) !=
            QColor(Qt::magenta));

    QImage window_image(dialog.size(), QImage::Format_ARGB32_Premultiplied);
    window_image.fill(Qt::magenta);
    dialog.render(&window_image, QPoint(), QRegion(), QWidget::DrawChildren);
    QCOMPARE(window_image.pixelColor(0, dialog.height() - 1), QColor(Qt::magenta));
    QCOMPARE(window_image.pixelColor(dialog.width() - 1, dialog.height() - 1), QColor(Qt::magenta));
    QVERIFY(window_image.pixelColor(dialog.width() / 2, dialog.height() / 2) != QColor(Qt::magenta));
}

void TitleBarUiTest::resizeBeforeShowKeepsNativeWindow() {
    UISettings::values.custom_window_decoration = true;
    WindowDecoration decoration{qApp};
    QDialog dialog;
    auto* layout = new QVBoxLayout(&dialog);
    auto* label = new QLabel(QStringLiteral("Content"));
    layout->addWidget(label);
    dialog.resize(420, 160);
    dialog.winId();
    const QPointer<QWindow> native_window = dialog.windowHandle();
    QVERIFY(!native_window.isNull());

    QWindowSystemInterface::handleGeometryChange<QWindowSystemInterface::SynchronousDelivery>(
        native_window, QRect(0, 0, 500, 220));
    QCOMPARE(dialog.size(), QSize(500, 220));
    QVERIFY(!native_window.isNull());
    QVERIFY(FindTitleBar(&dialog) == nullptr);

    dialog.show();
    QCoreApplication::processEvents();
    TitleBar* title_bar = FindTitleBar(&dialog);
    QVERIFY(title_bar != nullptr);
    QCOMPARE(title_bar->width(), dialog.width());
    QVERIFY(label->geometry().top() >= title_bar->height());
    QVERIFY(label->width() > dialog.width() / 2);

    dialog.resize(600, 300);
    QCoreApplication::processEvents();
    QCOMPARE(title_bar->width(), 600);
    QVERIFY(label->width() > 500);
}

void TitleBarUiTest::titleBarButtonsAreNotCaption() {
    auto fixture = MakeWindow();
    TitleBar* const title_bar = FindTitleBar(fixture->window.get());
    QVERIFY(title_bar != nullptr);
    QVERIFY(title_bar->IsCaptionPoint(QPoint{20, title_bar->height() / 2}));
    auto* maximize = FindItem(fixture->window.get(), "titleBarMaximizeButton");
    QVERIFY(maximize != nullptr);
    const QPointF center =
        maximize->mapToItem(title_bar->rootObject(), QPointF{maximize->width() / 2,
                                                             maximize->height() / 2});
    QVERIFY(!title_bar->IsCaptionPoint(center.toPoint()));
}

void TitleBarUiTest::modalDialogResizesFromEdge() {
    UISettings::values.custom_window_decoration = true;
    WindowDecoration decoration{qApp};
    QDialog dialog;
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(QStringLiteral("Content")));
    dialog.resize(420, 200);
    dialog.setModal(true);
    dialog.show();
    QCoreApplication::processEvents();
    QCOMPARE(QApplication::activeModalWidget(), static_cast<QWidget*>(&dialog));

    const QPoint local_edge{dialog.width() - 1, dialog.height() / 2};
    const QPoint global_edge = dialog.mapToGlobal(local_edge);
    QMouseEvent move{QEvent::MouseMove, QPointF{local_edge}, QPointF{global_edge},
                     Qt::NoButton, Qt::NoButton, Qt::NoModifier};
    QCoreApplication::sendEvent(&dialog, &move);
    QVERIFY(QApplication::overrideCursor() != nullptr);
    QCOMPARE(QApplication::overrideCursor()->shape(), Qt::SizeHorCursor);

    QEvent leave{QEvent::Leave};
    QCoreApplication::sendEvent(&dialog, &leave);
    QVERIFY(QApplication::overrideCursor() == nullptr);
}

int main(int argc, char** argv) {
    QTemporaryDir scratch;
    if (!scratch.isValid()) {
        return 1;
    }
    qputenv("XDG_CONFIG_HOME", (scratch.path() + QStringLiteral("/config")).toUtf8());
    qputenv("XDG_DATA_HOME", (scratch.path() + QStringLiteral("/data")).toUtf8());
    qputenv("XDG_CACHE_HOME", (scratch.path() + QStringLiteral("/cache")).toUtf8());
    qputenv("HOME", scratch.path().toUtf8());
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    std::error_code error;
    std::filesystem::current_path(scratch.path().toStdString(), error);
    Common::FS::CreateEdenPaths();

    QApplication app{argc, argv};
    TitleBarUiTest test;
    return QTest::qExec(&test, argc, argv);
}
