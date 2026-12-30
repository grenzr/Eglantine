// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "qml_tab_ui.h"

#include <filesystem>
#include <memory>

#include <QApplication>
#include <QEvent>
#include <QQuickItem>
#include <QQuickItem>
#include <QQuickWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QVBoxLayout>

#include "common/fs/path_util.h"
#include "yuzu/configuration/qml_tab.h"

namespace {

class DeferredTab : public ConfigurationShared::QmlTab {
public:
    explicit DeferredTab(QWidget* parent = nullptr) : QmlTab(nullptr, parent) {
        Expose(QStringLiteral("page"), this);
        LoadQml(QUrl{QStringLiteral("qrc:/qml/SettingsButton.qml")});
    }

    void ApplyConfiguration() override {}
    void SetConfiguration() override {}

    bool loaded_before_show_event{};

protected:
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == View() && event->type() == QEvent::Show) {
            QmlTab::eventFilter(watched, event);
            loaded_before_show_event = View()->rootObject() != nullptr;
            return false;
        }
        return QmlTab::eventFilter(watched, event);
    }
};

}

void QmlTabUiTest::loadsBeforeQuickWidgetShowEvent() {
    QWidget window;
    auto* layout = new QVBoxLayout(&window);
    auto* tab = new DeferredTab(&window);
    layout->addWidget(tab);
    auto* view = tab->findChild<QQuickWidget*>();
    QVERIFY(view != nullptr);
    QCOMPARE(view->status(), QQuickWidget::Null);

    window.resize(320, 160);
    window.show();

    QVERIFY(tab->loaded_before_show_event);
    QCOMPARE(view->status(), QQuickWidget::Ready);
    QVERIFY(view->rootObject() != nullptr);
}

void QmlTabUiTest::opensDuringPreparation() {
    DeferredTab tab;
    auto* view = tab.QuickView();
    ConfigurationShared::QmlTab::PreparePage(&tab);
    QCOMPARE(view->status(), QQuickWidget::Null);
    tab.show();
    QVERIFY(tab.loaded_before_show_event);
    auto* root = view->rootObject();
    QVERIFY(root != nullptr);
    QVERIFY(root->opacity() < 1.0);
    QTRY_COMPARE(root->opacity(), 1.0);
    tab.hide();
    tab.show();
    QCOMPARE(view->rootObject(), root);
    QVERIFY(root->opacity() < 1.0);
    QTRY_COMPARE(root->opacity(), 1.0);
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
    if (qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND")) {
        qputenv("QT_QUICK_BACKEND", "software");
    }
    std::error_code error;
    std::filesystem::current_path(scratch.path().toStdString(), error);
    Common::FS::CreateEdenPaths();

    QApplication app{argc, argv};
    QmlTabUiTest test;
    return QTest::qExec(&test, argc, argv);
}
