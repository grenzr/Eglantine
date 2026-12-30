// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <span>

#include <QAction>
#include <QActionGroup>
#include <QAccessible>
#include <QApplication>
#include <QLineEdit>
#include <QVBoxLayout>
#include <QColor>
#include <QDialog>
#include <QDir>
#include <QImage>
#include <QMainWindow>
#include <QMenu>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWidget>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include "find_item.h"
#include "qml_menu_ui.h"
#include "qt_common/icons.h"
#include "yuzu/configuration/profile_sidebar.h"
#include "yuzu/configuration/settings_frame.h"
#include "yuzu/util/image_store_provider.h"
#include "yuzu/util/theme_icon_provider.h"
#include "yuzu/util/qml_menu.h"
#include "yuzu/util/qml_status_bar.h"

namespace SettingsPages {

#include "yuzu/configuration/settings_pages.inc"

}

namespace {

QStringList* captured_warnings = nullptr;

void CaptureWarnings(QtMsgType type, const QMessageLogContext&, const QString& message) {
    if (captured_warnings != nullptr && type != QtDebugMsg) {
        captured_warnings->append(message);
    }
}

QmlMenuPopup* ActivePopup() {
    return qobject_cast<QmlMenuPopup*>(QApplication::activePopupWidget());
}

QList<QQuickItem*> FindItems(QQuickItem* item, const QString& name) {
    QList<QQuickItem*> found;
    if (item == nullptr) {
        return found;
    }
    if (item->objectName() == name) {
        found.push_back(item);
    }
    for (QQuickItem* child : item->childItems()) {
        found.append(FindItems(child, name));
    }
    return found;
}

class TestProfileSidebar final : public ProfileSidebarSource {
public:
    TestProfileSidebar() {
        profiles_ = QVariantList{
            QVariantMap{{QStringLiteral("index"), 0},
                        {QStringLiteral("username"), QStringLiteral("Eden")},
                        {QStringLiteral("uuid"), QStringLiteral("0000000000000000")},
                        {QStringLiteral("avatar"), QString{}}},
            QVariantMap{{QStringLiteral("index"), 1},
                        {QStringLiteral("username"), QStringLiteral("Alex")},
                        {QStringLiteral("uuid"), QStringLiteral("1111111111111111")},
                        {QStringLiteral("avatar"), QString{}}},
        };
        current_index_ = 0;
        current_username_ = profiles_[0].toMap().value(QStringLiteral("username")).toString();
    }

    [[nodiscard]] QVariantList profiles() const override {
        return profiles_;
    }
    [[nodiscard]] int currentProfileIndex() const override {
        return current_index_;
    }
    [[nodiscard]] QString currentUsername() const override {
        return current_username_;
    }
    [[nodiscard]] QString currentAvatar() const override {
        return current_avatar_;
    }
    [[nodiscard]] bool addEnabled() const override {
        return add_enabled_;
    }
    void selectProfile(int index) override {
        selected.push_back(index);
        if (index < 0 || index >= profiles_.size()) {
            return;
        }
        current_index_ = index;
        current_username_ = profiles_[index].toMap().value(QStringLiteral("username")).toString();
        emit currentUserChanged();
    }
    void addUser() override {
        ++add_calls;
    }
    void attachQmlEngine(QQmlEngine*) override {
        ++attach_calls;
    }

    QVariantList profiles_;
    QString current_username_;
    QString current_avatar_;
    int current_index_{};
    bool add_enabled_{true};
    QList<int> selected;
    int add_calls{};
    int attach_calls{};
};

void ClickQuickItem(QQuickWidget* view, QQuickItem* item) {
    if (view == nullptr || item == nullptr) {
        return;
    }
    const QPointF scene = item->mapToScene(QPointF{item->width() / 2, item->height() / 2});
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, scene.toPoint());
}

}

void QmlMenuUiTest::displayTextStripsMnemonics() {
    QCOMPARE(QmlMenu::DisplayText(QStringLiteral("&File")), QStringLiteral("File"));
    QCOMPARE(QmlMenu::DisplayText(QStringLiteral("Save && &Quit")), QStringLiteral("Save & Quit"));
    QCOMPARE(QmlMenu::Mnemonic(QStringLiteral("Save && &Quit")), QLatin1Char('q'));
    QCOMPARE(QmlMenu::Mnemonic(QStringLiteral("Plain")), QChar{});
}

void QmlMenuUiTest::entriesDescribeActions() {
    QMenu menu;
    QAction* open = menu.addAction(QStringLiteral("&Open"));
    open->setShortcut(QKeySequence{QStringLiteral("Ctrl+O")});
    menu.addSeparator();
    QActionGroup group{&menu};
    QAction* first = menu.addAction(QStringLiteral("&Tree View"));
    first->setCheckable(true);
    first->setChecked(true);
    group.addAction(first);
    QAction* hidden = menu.addAction(QStringLiteral("Hidden"));
    hidden->setVisible(false);
    QAction* disabled = menu.addAction(QStringLiteral("Disabled"));
    disabled->setEnabled(false);
    QMenu* sub = menu.addMenu(QStringLiteral("&More"));
    sub->addAction(QStringLiteral("Leaf"));

    const QVariantList entries = QmlMenu::Entries(menu.actions());
    QCOMPARE(entries.size(), 5);
    const QVariantMap open_entry = entries[0].toMap();
    QCOMPARE(open_entry.value(QStringLiteral("text")).toString(), QStringLiteral("Open"));
    QCOMPARE(open_entry.value(QStringLiteral("mnemonic")).toString(), QStringLiteral("o"));
    QCOMPARE(open_entry.value(QStringLiteral("shortcut")).toString(),
             QKeySequence{QStringLiteral("Ctrl+O")}.toString(QKeySequence::NativeText));
    QVERIFY(entries[1].toMap().value(QStringLiteral("separator")).toBool());
    const QVariantMap radio = entries[2].toMap();
    QVERIFY(radio.value(QStringLiteral("checkable")).toBool());
    QVERIFY(radio.value(QStringLiteral("checked")).toBool());
    QVERIFY(radio.value(QStringLiteral("radio")).toBool());
    QVERIFY(!entries[3].toMap().value(QStringLiteral("enabled")).toBool());
    QVERIFY(entries[4].toMap().value(QStringLiteral("hasSubmenu")).toBool());
}

void QmlMenuUiTest::menuBarListsMenusAndExposesShortcuts() {
    QMainWindow window;
    auto* bar = new QmlMenuBar{&window};
    bar->setNativeMenuBar(false);
    window.setMenuWidget(bar);
    auto* file = new QMenu{&window};
    file->setTitle(QStringLiteral("&File"));
    QAction* quit = file->addAction(QStringLiteral("E&xit"));
    quit->setShortcut(QKeySequence{QStringLiteral("Ctrl+Q")});
    auto* help = new QMenu{&window};
    help->setTitle(QStringLiteral("&Help"));
    bar->addMenu(file);
    bar->addMenu(help);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window, 1000));

    QCOMPARE(bar->status(), QQuickWidget::Ready);
    const QVariantList menus = bar->menus();
    QCOMPARE(menus.size(), 2);
    QCOMPARE(menus[0].toMap().value(QStringLiteral("text")).toString(), QStringLiteral("File"));
    QVERIFY(window.actions().contains(quit));

    QAction* late = file->addAction(QStringLiteral("Late"));
    QVERIFY(window.actions().contains(late));

    help->menuAction()->setVisible(false);
    QVERIFY(!bar->menus()[1].toMap().value(QStringLiteral("visible")).toBool());
}

void QmlMenuUiTest::menuPopupSizesToContent() {
    QMainWindow window;
    auto* bar = new QmlMenuBar{&window};
    bar->setNativeMenuBar(false);
    window.setMenuWidget(bar);
    auto* file = new QMenu{&window};
    file->setTitle(QStringLiteral("&File"));
    for (int i = 0; i < 8; ++i) {
        file->addAction(QStringLiteral("Entry %1").arg(i));
    }
    bar->addMenu(file);
    window.resize(400, 300);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window, 1000));

    bar->openMenu(0);
    QTRY_VERIFY_WITH_TIMEOUT(ActivePopup() != nullptr, 1000);
    QmlMenuPopup* popup = ActivePopup();
    QVERIFY(popup->isVisible());
    QCOMPARE(popup->entries().size(), 8);
    QVERIFY2(popup->height() > 150, qPrintable(QString::number(popup->height())));
    QVERIFY(popup->width() >= 180);
    popup->closeAll();
}

void QmlMenuUiTest::execTriggersChosenAction() {
    QWidget host;
    host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&host, 1000));
    QMenu menu;
    menu.addAction(QStringLiteral("First"));
    menu.addSeparator();
    QAction* second = menu.addAction(QStringLiteral("Second"));
    QSignalSpy triggered{second, &QAction::triggered};
    QSignalSpy menu_triggered{&menu, &QMenu::triggered};
    QSignalSpy shown{&menu, &QMenu::aboutToShow};

    QTimer::singleShot(50, [] {
        QmlMenuPopup* popup = ActivePopup();
        QVERIFY(popup != nullptr);
        QCOMPARE(popup->entries().size(), 3);
        popup->activate(2);
    });
    QAction* chosen = QmlMenu::Exec(&menu, host.mapToGlobal(QPoint{10, 10}), &host);
    QCOMPARE(chosen, second);
    QCOMPARE(triggered.count(), 1);
    QCOMPARE(menu_triggered.count(), 1);
    QCOMPARE(shown.count(), 1);
}

void QmlMenuUiTest::escapeClosesWithoutTriggering() {
    QWidget host;
    host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&host, 1000));
    QMenu menu;
    QAction* only = menu.addAction(QStringLiteral("Only"));
    QSignalSpy triggered{only, &QAction::triggered};
    QSignalSpy hidden{&menu, &QMenu::aboutToHide};

    QTimer::singleShot(50, [] {
        QmlMenuPopup* popup = ActivePopup();
        QVERIFY(popup != nullptr);
        popup->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(popup));
        QTest::keyClick(popup, Qt::Key_Escape);
    });
    QCOMPARE(QmlMenu::Exec(&menu, host.mapToGlobal(QPoint{10, 10}), &host),
             static_cast<QAction*>(nullptr));
    QCOMPARE(triggered.count(), 0);
    QCOMPARE(hidden.count(), 1);
}

void QmlMenuUiTest::submenuOpensAndTriggersLeaf() {
    QWidget host;
    host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&host, 1000));
    QMenu menu;
    QMenu* sub = menu.addMenu(QStringLiteral("&More"));
    QAction* leaf = sub->addAction(QStringLiteral("&Leaf"));
    QSignalSpy triggered{leaf, &QAction::triggered};
    QSignalSpy parent_triggered{&menu, &QMenu::triggered};

    QTimer::singleShot(50, [] {
        QmlMenuPopup* popup = ActivePopup();
        QVERIFY(popup != nullptr);
        popup->openSubmenu(0, 0, 24, true);
        QTimer::singleShot(50, [] {
            QmlMenuPopup* child = ActivePopup();
            QVERIFY(child != nullptr);
            QVERIFY(child->activateMnemonic(QStringLiteral("l")));
        });
    });
    QCOMPARE(QmlMenu::Exec(&menu, host.mapToGlobal(QPoint{10, 10}), &host), leaf);
    QCOMPARE(triggered.count(), 1);
    QCOMPARE(parent_triggered.count(), 1);
}

void QmlMenuUiTest::clickParentActionWhileSubmenuIsClosing() {
    QMainWindow window;
    auto* bar = new QmlMenuBar{&window};
    bar->setNativeMenuBar(false);
    window.setMenuWidget(bar);
    auto* menu = new QMenu{QStringLiteral("Emulation"), &window};
    menu->addMenu(QStringLiteral("Save State Slot"))->addAction(QStringLiteral("Slot 1"));
    QAction* configure = menu->addAction(QStringLiteral("Configure"));
    QSignalSpy triggered{configure, &QAction::triggered};
    bar->addMenu(menu);
    window.resize(400, 300);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window, 1000));

    bar->openMenu(0);
    QmlMenuPopup* popup = ActivePopup();
    QVERIFY(popup != nullptr);
    const int height = popup->rootObject()->property("rowHeight").toInt();
    const int top = popup->height() / 2;
    popup->openSubmenu(0, top - height, height, false);
    QmlMenuPopup* child = ActivePopup();
    QVERIFY(child != nullptr && child != popup);
    popup->hoverEntry(1, top, height);
    const QPoint point{popup->width() / 2, top + height / 2};
    QTest::mousePress(child, Qt::LeftButton, Qt::NoModifier,
                      child->mapFromGlobal(popup->mapToGlobal(point)));
    QCOMPARE(ActivePopup(), popup);
    QCOMPARE(triggered.count(), 0);
    QTest::mouseRelease(popup, Qt::LeftButton, Qt::NoModifier, point);
    QTRY_COMPARE_WITH_TIMEOUT(triggered.count(), 1, 1000);
}

void QmlMenuUiTest::settingsFrameDestroysWithoutContextErrors() {
    QStringList warnings;
    auto* previous = qInstallMessageHandler(CaptureWarnings);
    captured_warnings = &warnings;
    {
        QDialog dialog;
        auto* frame = new ConfigurationShared::SettingsFrame(&dialog, nullptr, nullptr);
        frame->SetCategories(
            {{QStringLiteral("General"), {{QStringLiteral("General"), nullptr}}}});
        dialog.resize(640, 480);
        dialog.show();
        QApplication::processEvents();
        frame->RefreshPalette();
        QApplication::processEvents();
        dialog.close();
    }
    captured_warnings = nullptr;
    qInstallMessageHandler(previous);

    QStringList errors;
    for (const QString& warning : warnings) {
        if (warning.contains(QStringLiteral("of null")) ||
            warning.contains(QStringLiteral("ReferenceError"))) {
            errors.push_back(warning);
        }
    }
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
}

void QmlMenuUiTest::settingsPagesCompileAndIconsResolve() {
    QCOMPARE(SettingsPages::settings_categories.size(), static_cast<size_t>(7));
    QCOMPARE(SettingsPages::game_categories.size(), static_cast<size_t>(5));

    for (const auto& category : SettingsPages::settings_categories) {
        const QString icon = QString::fromUtf8(category.icon);
        QVERIFY2(!icon.isEmpty(), category.label);
        QVERIFY2(!QtCommon::Icons::Pixmap(icon, 16, Qt::white).isNull(),
                 qPrintable(QStringLiteral("Missing Lucide icon: ") + icon));
    }
    for (const auto& category : SettingsPages::game_categories) {
        const QString icon = QString::fromUtf8(category.icon);
        QVERIFY2(!icon.isEmpty(), category.label);
        QVERIFY2(!QtCommon::Icons::Pixmap(icon, 16, Qt::white).isNull(),
                 qPrintable(QStringLiteral("Missing Lucide icon: ") + icon));
    }

    QQmlEngine engine;
    const std::array qml_files{
        "qrc:/qml/SettingsSidebar.qml",
        "qrc:/qml/SettingsFrameTabs.qml",
        "qrc:/qml/SettingsDraftReminder.qml",
        "qrc:/qml/SettingsPage.qml",
        "qrc:/qml/SettingsCard.qml",
        "qrc:/qml/ConfigureGeneral.qml",
        "qrc:/qml/ConfigureUi.qml",
        "qrc:/qml/ConfigureFilesystem.qml",
        "qrc:/qml/ConfigureSystem.qml",
        "qrc:/qml/ConfigureCpu.qml",
        "qrc:/qml/ConfigureGraphics.qml",
        "qrc:/qml/ConfigureGraphicsAdvanced.qml",
        "qrc:/qml/ConfigureGraphicsExtensions.qml",
        "qrc:/qml/ConfigureFrameGeneration.qml",
        "qrc:/qml/ConfigureShaders.qml",
        "qrc:/qml/ConfigureGpu.qml",
        "qrc:/qml/ConfigureAudio.qml",
        "qrc:/qml/ConfigureDebugTab.qml",
        "qrc:/qml/ConfigureDebugMcp.qml",
        "qrc:/qml/PerGameInfo.qml",
        "qrc:/qml/ConfigureInputPerGame.qml",
        "qrc:/qml/ConfigurePerGameTweaks.qml",
        "qrc:/qml/ProfileSwitcher.qml",
        "qrc:/qml/ControllerSetupWizard.qml",
        "qrc:/qml/ControllerAdvancedView.qml",
        "qrc:/qml/ConfigureInputAdvanced.qml",
        "qrc:/qml/NupEdit.qml",
        "qrc:/qml/NupMetadata.qml",
        "qrc:/qml/NxMetadata.qml",
    };
    for (const char* path : qml_files) {
        QQmlComponent component(&engine, QUrl{QString::fromLatin1(path)});
        QVERIFY2(component.status() == QQmlComponent::Ready,
                 qPrintable(QString::fromLatin1(path) + QStringLiteral(": ") +
                            component.errorString()));
    }
}

void QmlMenuUiTest::metadataFormsKeepTheirControls() {
    SettingsTheme theme;
    QQuickWidget view;
    auto* icons = new ImageStoreProvider;
    QImage icon(16, 16, QImage::Format_ARGB32);
    icon.fill(Qt::transparent);
    icons->Set(QStringLiteral("icon"), icon);
    view.engine()->addImageProvider(QStringLiteral("nupicon"), icons);
    view.engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider(&view));
    view.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    QQmlComponent model(view.engine());
    model.setData(R"(
        import QtQuick
        QtObject {
            property string name: "Example"
            property string publisher: "Publisher"
            property string version: "1.0"
            property bool hasIcon: false
            property int iconRevision: 0
            property bool searching: false
            property string iconHint: ""
            property int localizedSet: 0
            property var localized: [{tag: "en", label: "English", text: ""}]
            property string pathText: "Example.nup"
            property string pathsText: "Example.nsp"
            property string spaceText: ""
            property bool deleteSources: false
            property bool detectedIcon: true
            property bool canReset: true
            property bool versionManual: false
            property string versionAutoText: "Automatic"
            function fitHeight(height) {}
        }
    )", QUrl{});
    QVERIFY2(model.isReady(), qPrintable(model.errorString()));
    auto* dialog = model.create();
    QVERIFY(dialog != nullptr);
    dialog->setParent(view.engine());
    view.rootContext()->setContextProperty(QStringLiteral("dialog"), dialog);
    view.setResizeMode(QQuickWidget::SizeRootObjectToView);
    view.resize(600, 640);
    view.setSource(QUrl{QStringLiteral("qrc:/qml/NupEdit.qml")});
    QCOMPARE(view.status(), QQuickWidget::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view, 1000));
    auto* root = view.rootObject();
    QVERIFY(FindItem(root, QStringLiteral("nameField")));
    QVERIFY(FindItem(root, QStringLiteral("publisherField")));
    QVERIFY(FindItem(root, QStringLiteral("versionField")));
    QVERIFY(FindItem(root, QStringLiteral("saveButton")));
    auto* toggle = FindItem(root, QStringLiteral("localizedToggle"));
    QVERIFY(toggle != nullptr);
    ClickQuickItem(&view, toggle);
    auto* localized = FindItem(root, QStringLiteral("localized_en"));
    QVERIFY(localized != nullptr && localized->isVisible());

    view.setSource(QUrl{QStringLiteral("qrc:/qml/NupMetadata.qml")});
    QCOMPARE(view.status(), QQuickWidget::Ready);
    root = view.rootObject();
    QVERIFY(FindItem(root, QStringLiteral("convertButton")));
    QVERIFY(FindItem(root, QStringLiteral("lowStorageCheck")));
    auto* version = FindItem(root, QStringLiteral("versionField"));
    auto* manual = FindItem(root, QStringLiteral("versionManual"));
    QVERIFY(version != nullptr && !version->isEnabled());
    QVERIFY(manual != nullptr);
    ClickQuickItem(&view, manual);
    QVERIFY(version->isEnabled());
}

void QmlMenuUiTest::hotkeyCellsRouteInput() {
    SettingsTheme theme;
    QQuickWidget view;
    view.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    QQmlComponent model(view.engine());
    model.setData(R"(
        import QtQuick
        QtObject {
            property int hotkeyWidthHint: 140
            property int controllerWidthHint: 140
            property var hotkeyGroups: [{name: "Test", actions: [
                {actionName: "Open", hotkey: "F1", controllerHotkey: "A"}]}]
            property int menuColumn: -1
            property int editor: -1
            function showContextMenu(group, action, column, x, y) { menuColumn = column }
            function configureHotkey(group, action) { editor = 0 }
            function configureController(group, action) { editor = 1 }
        }
    )", QUrl{});
    QVERIFY2(model.isReady(), qPrintable(model.errorString()));
    auto* page = model.create();
    QVERIFY(page != nullptr);
    page->setParent(view.engine());
    view.rootContext()->setContextProperty(QStringLiteral("page"), page);
    view.setResizeMode(QQuickWidget::SizeRootObjectToView);
    view.resize(800, 500);
    view.setSource(QUrl{QStringLiteral("qrc:/qml/ConfigureHotkeys.qml")});
    QCOMPARE(view.status(), QQuickWidget::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view, 1000));
    for (int column = 0; column < 3; ++column) {
        auto* cell = FindItem(view.rootObject(), QStringLiteral("hotkeyCell%1").arg(column));
        QVERIFY(cell != nullptr);
        const auto center = cell->mapToScene(cell->boundingRect().center()).toPoint();
        QTest::mouseClick(&view, Qt::RightButton, Qt::NoModifier, center);
        QCOMPARE(page->property("menuColumn").toInt(), column);
        page->setProperty("editor", -1);
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, center);
        QCOMPARE(page->property("editor").toInt(), column == 2 ? 1 : 0);
    }
}

void QmlMenuUiTest::sharedThemeUpdatesControls() {
    SettingsTheme theme;
    QQuickWidget view;
    view.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    view.setResizeMode(QQuickWidget::SizeRootObjectToView);
    view.resize(180, 48);
    QPalette palette;
    palette.setColor(QPalette::Window, Qt::white);
    palette.setColor(QPalette::WindowText, Qt::black);
    palette.setColor(QPalette::Base, Qt::white);
    theme.Update(palette);
    view.setSource(QUrl{QStringLiteral("qrc:/qml/SettingsTextField.qml")});
    QCOMPARE(view.status(), QQuickWidget::Ready);
    auto* field = view.rootObject();
    QCOMPARE(field->implicitHeight(), theme.controlHeight());
    auto* background = field->property("background").value<QQuickItem*>();
    QVERIFY(background != nullptr);
    QCOMPARE(background->property("radius").toInt(), theme.controlRadius());
    QCOMPARE(background->property("color").value<QColor>(), QColor(Qt::white));
    const auto light_error = theme.error();
    const auto light_icon = theme.iconUrl(QStringLiteral("keyboard"), theme.text());
    palette.setColor(QPalette::Window, Qt::black);
    palette.setColor(QPalette::WindowText, Qt::white);
    palette.setColor(QPalette::Base, Qt::darkGray);
    theme.Update(palette);
    QCOMPARE(background->property("color").value<QColor>(), QColor(Qt::darkGray));
    QVERIFY(theme.error() != light_error);
    QVERIFY(theme.iconUrl(QStringLiteral("keyboard"), theme.text()) != light_icon);
    view.setSource(QUrl{QStringLiteral("qrc:/qml/SettingsSpinBox.qml")});
    QCOMPARE(view.status(), QQuickWidget::Ready);
    view.resize(180, theme.controlHeight());
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view, 1000));
    QSignalSpy edited{view.rootObject(), SIGNAL(valueModified(int))};
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                      QPoint{view.width() - theme.compactHeight() / 2, view.height() / 2});
    QCOMPARE(edited.count(), 1);
    QCOMPARE(edited.first().first().toInt(), 1);
}

void QmlMenuUiTest::settingsDropdownAndTooltip() {
    SettingsTheme theme;
    QQuickWidget view;
    view.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    auto* component = new QQmlComponent(view.engine(), &view);
    component->setData(R"(
        import QtQuick
        Item {
            width: 900
            height: 300
            SettingRow {
                row: QtObject {
                    property string type: "combobox"
                    property string label: "Graphics path"
                    property string toolTip: "Select a graphics path"
                    property var options: [{text: "First"}, {text: "Second"}]
                    property int currentIndex: 0
                    property bool visible: true
                    property bool active: true
                    property bool controlEnabled: true
                    property bool highlighted: false
                    property bool hasRestore: false
                    property bool hasOther: false
                    property bool enabled: false
                    property bool checked: false
                    property bool otherChecked: false
                    property string placeholder: ""
                    property string text: ""
                    property string suffix: ""
                    property int spinMinimum: 0
                    property int spinMaximum: 1
                    property int spinValue: 0
                    property int sliderMinimum: 0
                    property int sliderMaximum: 1
                    property int sliderValue: 0
                    property string sliderText: ""
                }
            }
        }
    )", QUrl{QStringLiteral("qrc:/qml/DropdownTest.qml")});
    QVERIFY2(component->isReady(), qPrintable(component->errorString()));
    auto* root = qobject_cast<QQuickItem*>(component->create(view.rootContext()));
    QVERIFY(root != nullptr);
    view.setContent(component->url(), component, root);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view, 1000));
    auto* combo = FindItem(root, QStringLiteral("settingRowCombo"));
    auto* tip = root->findChild<QObject*>(QStringLiteral("settingRowTip"));
    auto* popup = root->findChild<QObject*>(QStringLiteral("settingsComboPopup"));
    QVERIFY(combo && tip && popup);
    const auto center = combo->mapToScene(combo->boundingRect().center());
    QMouseEvent move{QEvent::MouseMove, center, view.mapToGlobal(center), Qt::NoButton,
                     Qt::NoButton, Qt::NoModifier};
    QApplication::sendEvent(&view, &move);
    QTRY_VERIFY_WITH_TIMEOUT(tip->property("visible").toBool(), 1500);
    auto* content = tip->property("contentItem").value<QQuickItem*>();
    QVERIFY(content != nullptr);
    QCOMPARE(content->mapToScene({}).x(), combo->mapToScene({}).x() + theme.spacing());
    ClickQuickItem(&view, combo);
    QVERIFY(!tip->property("visible").toBool());
    QVERIFY(popup->property("visible").toBool());
    QVERIFY(!popup->property("dim").toBool());
    QVERIFY(popup->property("scale").toReal() < 1.0);
    QTRY_COMPARE(popup->property("scale").toReal(), 1.0);
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint{20, 220});
    QVERIFY(!popup->property("visible").toBool());
}

void QmlMenuUiTest::joyConShouldersLightAcrossViews() {
    QQuickWidget preview;
    SettingsTheme theme;
    QPalette palette;
    palette.setColor(QPalette::Highlight, Qt::green);
    theme.Update(palette);
    preview.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    preview.setResizeMode(QQuickWidget::SizeRootObjectToView);
    preview.resize(500, 336);
    preview.setSource(QUrl{QStringLiteral("qrc:/qml/ControllerCanvas.qml")});
    QCOMPARE(preview.status(), QQuickWidget::Ready);
    auto* canvas = preview.rootObject();
    canvas->setProperty("interactive", false);
    canvas->setProperty("showBadges", false);
    preview.show();
    QVERIFY(QTest::qWaitForWindowExposed(&preview, 1000));

    const auto lit_views = [&preview] {
        const QImage image = preview.grabFramebuffer();
        std::array<bool, 3> lit{};
        for (int y = 0; y < image.height() / 2; ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (image.pixelColor(x, y) == QColor(Qt::green)) {
                    lit[3 * x / image.width()] = true;
                }
            }
        }
        return std::count(lit.begin(), lit.end(), true);
    };
    for (const auto* variant : {"Left Joycon", "Right Joycon", "Joy-Con 2 (L)", "Joy-Con 2 (R)"}) {
        const QString name = QString::fromLatin1(variant);
        canvas->setProperty("variant", name);
        const bool left = name.contains(QStringLiteral("Left")) || name.endsWith(QStringLiteral("(L)"));
        const QString button = left ? QStringLiteral("lb") : QStringLiteral("rb");
        canvas->setProperty("pressedButtons", QVariantMap{{button, true}});
        QTRY_COMPARE_WITH_TIMEOUT(lit_views(), 3, 1000);
        canvas->setProperty("pressedButtons", QVariantMap{});
        QTRY_COMPARE_WITH_TIMEOUT(lit_views(), 0, 1000);
    }
}

void QmlMenuUiTest::settingsFrameOrganizationAndNavigation() {
    QStringList warnings;
    auto* previous = qInstallMessageHandler(CaptureWarnings);
    captured_warnings = &warnings;
    {
        QDialog dialog;
        SettingsTheme page_theme;
        page_theme.Update(dialog.palette());
        auto* frame = new ConfigurationShared::SettingsFrame(&dialog, nullptr, nullptr);

        auto* sample_page = new QQuickWidget(&dialog);
        sample_page->setResizeMode(QQuickWidget::SizeRootObjectToView);
        sample_page->setClearColor(dialog.palette().color(QPalette::Window));
        sample_page->rootContext()->setContextProperty(QStringLiteral("theme"), &page_theme);
        sample_page->setSource(QUrl{QStringLiteral("qrc:/qml/SettingsPage.qml")});
        QVERIFY(sample_page->status() == QQuickWidget::Ready);

        auto* anchor_page = new QQuickWidget(&dialog);
        anchor_page->setResizeMode(QQuickWidget::SizeRootObjectToView);
        anchor_page->setClearColor(dialog.palette().color(QPalette::Window));
        anchor_page->rootContext()->setContextProperty(QStringLiteral("theme"), &page_theme);
        const QByteArray anchor_qml = R"(
            import QtQuick
            SettingsPage {
                spacing: 12
                SettingsCard {
                    objectName: "cpuCard"
                    title: "CPU"
                    Text { text: "Backend and V-Cache pinning"; color: theme.text }
                }
                SettingsCard {
                    objectName: "memoryCard"
                    title: "Clocks & Memory"
                    subtitle: "Clock overrides and guest memory settings"
                    Text { text: "Memory layout and cold hint"; color: theme.text }
                }
            }
        )";
        auto* comp = new QQmlComponent(anchor_page->engine(), anchor_page);
        comp->setData(anchor_qml, QUrl{QStringLiteral("qrc:/qml/AnchorTest.qml")});
        QVERIFY2(comp->status() == QQmlComponent::Ready, qPrintable(comp->errorString()));
        auto* root_item = qobject_cast<QQuickItem*>(comp->create(anchor_page->rootContext()));
        QVERIFY(root_item != nullptr);
        anchor_page->setContent(QUrl{QStringLiteral("qrc:/qml/AnchorTest.qml")}, comp, root_item);

        std::vector<ConfigurationShared::SettingsFrame::Category> categories;
        for (const auto& info : SettingsPages::settings_categories) {
            ConfigurationShared::SettingsFrame::Category category;
            category.name = QString::fromUtf8(info.label);
            category.icon = QString::fromUtf8(info.icon);
            category.separator = info.separator;
            if (category.name == QStringLiteral("Graphics")) {
                category.tabs = {
                    {QStringLiteral("Graphics"), sample_page},
                    {QStringLiteral("Shaders"), nullptr},
                    {QStringLiteral("Frame Generation"), nullptr},
                    {QStringLiteral("Advanced"), nullptr},
                    {QStringLiteral("Hacks & Extensions"), nullptr},
                };
            } else if (category.name == QStringLiteral("Performance")) {
                category.tabs = {
                    {QStringLiteral("CPU & Memory"), anchor_page},
                    {QStringLiteral("GPU Tuning"), sample_page},
                };
            } else if (category.name == QStringLiteral("Audio")) {
                category.tabs = {{QStringLiteral("Audio"), sample_page}};
            } else if (category.name == QStringLiteral("Controls")) {
                for (int i = 1; i <= 8; ++i) {
                    category.tabs.push_back({QStringLiteral("Player %1").arg(i), nullptr});
                }
                category.tabs.push_back({QStringLiteral("Advanced"), nullptr});
                category.tabs.push_back({QStringLiteral("Hotkeys"), nullptr});
            } else if (category.name == QStringLiteral("Debug")) {
                category.tabs = {
                    {QStringLiteral("Debug"), nullptr},
                    {QStringLiteral("MCP & Servers"), nullptr},
                };
            } else {
                category.tabs = {
                    {category.name, sample_page},
                    {QStringLiteral("UI"), nullptr},
                    {QStringLiteral("Updates"), nullptr},
                    {QStringLiteral("Web"), nullptr},
                };
            }
            categories.push_back(std::move(category));
        }

        frame->SetCategories(std::move(categories));
        dialog.resize(1260, 720);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
        QTest::qWait(30);

        auto* sidebar = dialog.findChild<QQuickWidget*>(QStringLiteral("settingsSidebar"));
        auto* tab_bar = dialog.findChild<QQuickWidget*>(QStringLiteral("settingsTabBar"));
        QVERIFY(sidebar != nullptr && sidebar->rootObject() != nullptr);
        QVERIFY(tab_bar != nullptr && tab_bar->rootObject() != nullptr);
        QCOMPARE(sidebar->width(), 260);
        auto* category = FindItem(sidebar->rootObject(), QStringLiteral("category_0"));
        QVERIFY(category != nullptr);
        QCOMPARE(category->height(), qreal{SettingsTheme::controlHeight()});
        QCOMPARE(sidebar->geometry().bottom(), dialog.rect().bottom());
        auto* pages = dialog.findChild<QWidget*>(QStringLiteral("settingsPages"));
        QVERIFY(pages != nullptr);
        QCOMPARE(pages->geometry().bottom(), dialog.rect().bottom());
        auto* profile_footer =
            FindItem(sidebar->rootObject(), QStringLiteral("settingsProfileFooter"));
        QVERIFY(profile_footer != nullptr);
        QVERIFY(!profile_footer->isVisible());
        QCOMPARE(frame->categories().size(), 7);
        auto* general_ui = FindItem(sidebar->rootObject(), QStringLiteral("settingsSubpage_0_1"));
        QVERIFY(general_ui != nullptr && general_ui->isVisible());
        QTest::mouseClick(sidebar, Qt::LeftButton, Qt::NoModifier,
                          general_ui->mapToScene(general_ui->boundingRect().center()).toPoint());
        QCOMPARE(frame->currentTab(), 1);

        frame->Select(3, 0);
        QTest::qWait(40);
        QVERIFY(FindItem(sidebar->rootObject(), QStringLiteral("settingsSubpage_0_1")) == nullptr);
        QVERIFY(FindItem(sidebar->rootObject(), QStringLiteral("settingsSubpage_3_1")) != nullptr);
        QMetaObject::invokeMethod(anchor_page->rootObject(), "revealAnchor",
                                  Q_ARG(QVariant, QStringLiteral("Clocks & Memory")));
        QTest::qWait(40);
        auto* mem_card = FindItem(anchor_page->rootObject(), QStringLiteral("memoryCard"));
        QVERIFY(mem_card != nullptr);
        QCOMPARE(mem_card->property("highlighted").toBool(), true);

        auto* second_tab = FindItem(tab_bar->rootObject(), QStringLiteral("tab_1"));
        QVERIFY(second_tab != nullptr);
        QWidget* prepared = nullptr;
        connect(frame, &ConfigurationShared::SettingsFrame::pageHovered, &dialog,
                [&](QWidget* page) { prepared = page; });
        const QPoint position = second_tab->mapToScene(second_tab->boundingRect().center()).toPoint();
        QMouseEvent move{QEvent::MouseMove, position, tab_bar->mapToGlobal(position),
                         Qt::NoButton, Qt::NoButton, Qt::NoModifier};
        QApplication::sendEvent(tab_bar, &move);
        QVERIFY2(prepared == sample_page, qPrintable(warnings.join(QLatin1Char('\n'))));
        QCOMPARE(frame->CurrentPage(), anchor_page);
        QTest::mousePress(tab_bar, Qt::LeftButton, Qt::NoModifier, position);
        QCOMPARE(frame->CurrentPage(), sample_page);
        QTest::mouseRelease(tab_bar, Qt::LeftButton, Qt::NoModifier, position);
        frame->Select(3, 0);

        const QString evidence_dir = qEnvironmentVariable("EGLANTINE_UI_EVIDENCE_DIR");
        if (!evidence_dir.isEmpty()) {
            QDir().mkpath(evidence_dir);
            dialog.grab().save(evidence_dir + QStringLiteral("/settings-global-performance.png"));
        }

        frame->Select(4, 0);
        QTest::qWait(40);
        auto* single_title =
            FindItem(tab_bar->rootObject(), QStringLiteral("settingsSingleTitle"));
        QVERIFY(single_title != nullptr);
        QVERIFY(single_title->isVisible());
        QCOMPARE(single_title->property("text").toString(), QStringLiteral("Audio"));

        frame->Select(5, 0);
        QTest::qWait(40);
        if (!evidence_dir.isEmpty()) {
            dialog.grab().save(evidence_dir + QStringLiteral("/settings-global-controls.png"));
        }

        dialog.close();
        sample_page->setSource(QUrl{});
        anchor_page->setSource(QUrl{});
    }
    captured_warnings = nullptr;
    qInstallMessageHandler(previous);

    QStringList errors;
    for (const QString& warning : warnings) {
        if (warning.contains(QStringLiteral("of null")) ||
            warning.contains(QStringLiteral("ReferenceError"))) {
            errors.push_back(warning);
        }
    }
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
}

void QmlMenuUiTest::settingsDraftRemindsWhileEditorHasFocus() {
    QDialog dialog;
    auto* frame = new ConfigurationShared::SettingsFrame(&dialog, nullptr, nullptr);
    auto* page = new QWidget(&dialog);
    auto* layout = new QVBoxLayout(page);
    auto* editor = new QLineEdit(QStringLiteral("Saved value"), page);
    auto* next = new QLineEdit(page);
    layout->addWidget(editor);
    layout->addWidget(next);
    layout->addStretch();
    frame->SetCategories({{QStringLiteral("General"), {{QStringLiteral("General"), page}}}});
    frame->TrackDraftObject(editor, true);
    frame->SaveDraftBaseline();
    dialog.resize(800, 550);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));

    editor->setFocus();
    QTRY_VERIFY(editor->hasFocus());
    editor->setText(QStringLiteral("Draft"));
    QTRY_VERIFY_WITH_TIMEOUT(frame->reminderVisible(), 500);
    QVERIFY(editor->hasFocus());

    auto* reminder = dialog.findChild<QQuickWidget*>(QStringLiteral("settingsDraftReminder"));
    QVERIFY(reminder != nullptr);
    QCOMPARE(reminder->status(), QQuickWidget::Ready);
    auto* reset = FindItem(reminder->rootObject(), QStringLiteral("resetSettingsDraft"));
    QVERIFY(reset != nullptr);
    QTest::mouseClick(reminder, Qt::LeftButton, Qt::NoModifier,
                      reset->mapToScene(reset->boundingRect().center()).toPoint());
    QTRY_COMPARE(editor->text(), QStringLiteral("Saved value"));
    QTRY_VERIFY(!frame->reminderVisible());

    editor->setFocus();
    editor->setText(QStringLiteral("New saved value"));
    next->setFocus();
    QTRY_VERIFY(frame->reminderVisible());
    connect(frame, &ConfigurationShared::SettingsFrame::applyRequested, frame,
            &ConfigurationShared::SettingsFrame::SaveDraftBaseline);
    auto* apply = FindItem(reminder->rootObject(), QStringLiteral("applySettingsDraft"));
    QVERIFY(apply != nullptr);
    QTest::mouseClick(reminder, Qt::LeftButton, Qt::NoModifier,
                      apply->mapToScene(apply->boundingRect().center()).toPoint());
    QTRY_VERIFY(!frame->reminderVisible());
    QCOMPARE(editor->text(), QStringLiteral("New saved value"));
}

void QmlMenuUiTest::settingsFramePerGameHeaderAndDetails() {
    QStringList warnings;
    auto* previous = qInstallMessageHandler(CaptureWarnings);
    captured_warnings = &warnings;
    {
        QDialog dialog;
        SettingsTheme page_theme;
        page_theme.Update(dialog.palette());
        TestGameHeader game_header{&dialog};
        auto* frame = new ConfigurationShared::SettingsFrame(&dialog, nullptr, nullptr);
        auto* sidebar_icons = new ImageStoreProvider;
        QImage icon_img(256, 256, QImage::Format_ARGB32);
        icon_img.fill(QColor(0x52, 0x38, 0x6b));
        {
            QPainter p(&icon_img);
            p.setPen(Qt::white);
            p.drawRect(16, 16, 224, 224);
        }
        sidebar_icons->Set(QStringLiteral("icon"), icon_img);
        frame->SetGameHeader(&game_header, sidebar_icons);

        auto* details_page = new QQuickWidget(&dialog);
        details_page->setResizeMode(QQuickWidget::SizeRootObjectToView);
        details_page->setClearColor(dialog.palette().color(QPalette::Window));
        auto* details_icons = new ImageStoreProvider;
        details_icons->Set(QStringLiteral("icon"), icon_img);
        details_page->engine()->addImageProvider(QStringLiteral("pergame"), details_icons);
        details_page->rootContext()->setContextProperty(QStringLiteral("theme"), &page_theme);
        details_page->rootContext()->setContextProperty(QStringLiteral("game"), &game_header);
        details_page->setSource(QUrl{QStringLiteral("qrc:/qml/PerGameInfo.qml")});
        QVERIFY2(details_page->status() == QQuickWidget::Ready,
                 qPrintable(details_page->errors().isEmpty()
                                ? QString{}
                                : details_page->errors().first().toString()));

        std::vector<ConfigurationShared::SettingsFrame::Category> categories;
        for (const auto& info : SettingsPages::game_categories) {
            ConfigurationShared::SettingsFrame::Category category;
            category.name = QString::fromUtf8(info.label);
            category.icon = QString::fromUtf8(info.icon);
            category.separator = info.separator;
            if (category.name == QStringLiteral("Game")) {
                category.tabs = {
                    {QStringLiteral("Add-Ons"), nullptr},
                    {QStringLiteral("Tweaks"), nullptr},
                    {QStringLiteral("Details"), details_page},
                };
            } else {
                category.tabs = {{category.name, nullptr}};
            }
            categories.push_back(std::move(category));
        }
        frame->SetCategories(std::move(categories));
        frame->Select(0, 2);

        dialog.resize(1080, 680);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
        QTest::qWait(50);

        auto* sidebar = dialog.findChild<QQuickWidget*>(QStringLiteral("settingsSidebar"));
        QVERIFY(sidebar != nullptr);
        QCOMPARE(sidebar->width(), 236);
        auto* game_icon = FindItem(sidebar->rootObject(), QStringLiteral("gameIcon"));
        QVERIFY(game_icon != nullptr);
        QVERIFY(game_icon->isVisible());

        auto* name_field = FindItem(details_page->rootObject(), QStringLiteral("display_name"));
        auto* tid_field = FindItem(details_page->rootObject(), QStringLiteral("display_title_id"));
        QVERIFY(name_field != nullptr);
        QVERIFY(tid_field != nullptr);
        QCOMPARE(name_field->property("text").toString(), game_header.gameName());
        QCOMPARE(tid_field->property("text").toString(), game_header.titleId());

        const QString evidence_dir = qEnvironmentVariable("EGLANTINE_UI_EVIDENCE_DIR");
        if (!evidence_dir.isEmpty()) {
            QDir().mkpath(evidence_dir);
            dialog.grab().save(evidence_dir + QStringLiteral("/settings-pergame-details.png"));
        }

        dialog.close();
        details_page->setSource(QUrl{});
    }
    captured_warnings = nullptr;
    qInstallMessageHandler(previous);

    QStringList errors;
    for (const QString& warning : warnings) {
        if (warning.contains(QStringLiteral("of null")) ||
            warning.contains(QStringLiteral("ReferenceError"))) {
            errors.push_back(warning);
        }
    }
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
}

void QmlMenuUiTest::settingsSidebarProfileSwitcher() {
    QDialog dialog;
    TestProfileSidebar profile;
    auto* general_page = new QWidget(&dialog);
    auto* profile_page = new QWidget(&dialog);
    profile_page->setObjectName(QStringLiteral("profileManagerPage"));
    auto* frame = new ConfigurationShared::SettingsFrame(&dialog, nullptr, nullptr, &profile,
                                                         profile_page);

    std::vector<ConfigurationShared::SettingsFrame::Category> categories;
    categories.push_back({QStringLiteral("General"),
                          {{QStringLiteral("General"), general_page}},
                          QStringLiteral("settings"), false});
    categories.push_back({QStringLiteral("System"),
                          {{QStringLiteral("System"), general_page},
                           {QStringLiteral("Profiles"), profile_page}},
                          QStringLiteral("microchip"), false});
    frame->SetCategories(std::move(categories));

    dialog.resize(1120, 720);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    QTest::qWait(50);

    auto* sidebar = dialog.findChild<QQuickWidget*>(QStringLiteral("settingsSidebar"));
    QVERIFY(sidebar != nullptr && sidebar->rootObject() != nullptr);
    QCOMPARE(profile.attach_calls, 1);

    auto* footer = FindItem(sidebar->rootObject(), QStringLiteral("settingsProfileFooter"));
    QVERIFY(footer != nullptr && footer->isVisible());
    auto* profile_name = FindItem(sidebar->rootObject(), QStringLiteral("settingsProfileName"));
    QVERIFY(profile_name != nullptr);
    QCOMPARE(profile_name->property("text").toString(), QStringLiteral("Eden"));
    auto* profile_subtitle =
        FindItem(sidebar->rootObject(), QStringLiteral("settingsProfileSubtitle"));
    QVERIFY(profile_subtitle != nullptr);
    QCOMPARE(profile_subtitle->property("text").toString(), QStringLiteral("Switch user"));

    auto* profile_button = FindItem(sidebar->rootObject(), QStringLiteral("settingsProfileButton"));
    QVERIFY(profile_button != nullptr);
    ClickQuickItem(sidebar, profile_button);

    auto* popup = dialog.findChild<QQuickWidget*>(QStringLiteral("settingsProfileSwitcher"));
    QVERIFY(popup != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(popup->isVisible(), 1000);
    auto* popup_root = popup->rootObject();
    QVERIFY(popup_root != nullptr);
    QVERIFY(popup_root->opacity() < 1.0);
    QVERIFY(popup_root->scale() < 1.0);
    QTRY_COMPARE(popup_root->scale(), 1.0);
    QCOMPARE(popup_root->opacity(), 1.0);

    const QString evidence_dir = qEnvironmentVariable("EGLANTINE_UI_EVIDENCE_DIR");
    if (!evidence_dir.isEmpty()) {
        QDir().mkpath(evidence_dir);
        dialog.grab().save(evidence_dir + QStringLiteral("/settings-sidebar-profile.png"));
        popup->grab().save(evidence_dir + QStringLiteral("/settings-sidebar-profile-switcher.png"));
    }

    auto* title = FindItem(popup_root, QStringLiteral("profileSwitcherTitle"));
    QVERIFY(title != nullptr);
    QCOMPARE(title->property("text").toString(), QStringLiteral("Switch user"));
    auto* list = FindItem(popup_root, QStringLiteral("profileSwitcherList"));
    QVERIFY(list != nullptr);
    QCOMPARE(list->property("count").toInt(), 2);

    QTest::mouseClick(popup, Qt::LeftButton, Qt::NoModifier,
                      QPoint{popup->width() + 20, popup->height() / 2});
    QVERIFY(!popup->isVisible());
    QVERIFY(profile.selected.isEmpty());
    QVERIFY(dialog.isVisible());
    ClickQuickItem(sidebar, profile_button);
    QTRY_VERIFY_WITH_TIMEOUT(popup->isVisible(), 1000);
    QVERIFY(popup_root->opacity() < 1.0);
    QTRY_COMPARE(popup_root->opacity(), 1.0);

    QQuickItem* second_row = nullptr;
    for (QQuickItem* row : FindItems(popup_root, QStringLiteral("profileSwitcherRow"))) {
        if (row->property("index").toInt() == 1) {
            second_row = row;
            break;
        }
    }
    QVERIFY(second_row != nullptr);
    ClickQuickItem(popup, second_row);
    QCOMPARE(profile.selected, QList<int>{1});
    QTRY_VERIFY_WITH_TIMEOUT(!popup->isVisible(), 1000);
    QCOMPARE(profile.currentProfileIndex(), 1);
    QTRY_COMPARE(profile_name->property("text").toString(), QStringLiteral("Alex"));

    ClickQuickItem(sidebar, profile_button);
    QTRY_VERIFY_WITH_TIMEOUT(popup->isVisible(), 1000);
    auto* close_button = FindItem(popup_root, QStringLiteral("profileSwitcherCloseButton"));
    QVERIFY(close_button != nullptr);
    ClickQuickItem(popup, close_button);
    QTRY_VERIFY_WITH_TIMEOUT(!popup->isVisible(), 1000);

    ClickQuickItem(sidebar, profile_button);
    QTRY_VERIFY_WITH_TIMEOUT(popup->isVisible(), 1000);
    auto* add_button = FindItem(popup_root, QStringLiteral("profileSwitcherAddButton"));
    QVERIFY(add_button != nullptr);
    QVERIFY(add_button->isEnabled());
    ClickQuickItem(popup, add_button);
    QCOMPARE(profile.add_calls, 1);
    QTRY_VERIFY_WITH_TIMEOUT(!popup->isVisible(), 1000);

    ClickQuickItem(sidebar, profile_button);
    QTRY_VERIFY_WITH_TIMEOUT(popup->isVisible(), 1000);
    auto* manage_button = FindItem(popup_root, QStringLiteral("profileSwitcherManageButton"));
    QVERIFY(manage_button != nullptr);
    ClickQuickItem(popup, manage_button);
    QTRY_VERIFY_WITH_TIMEOUT(!popup->isVisible(), 1000);
    QCOMPARE(frame->currentCategory(), 1);
    QCOMPARE(frame->currentTab(), 1);

    dialog.close();
}

void QmlMenuUiTest::statusItemsBehaveLikeWidgets() {
    QWidget host;
    auto* bar = new QmlStatusBar{&host};
    StatusItem* button = bar->AddItem(StatusItem::Button, QStringLiteral("GPUStatusBarButton"),
                                      QStringLiteral("gpu"));
    StatusItem* label = bar->AddItem(StatusItem::Label, QStringLiteral("label"));
    host.resize(640, 120);
    host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&host, 1000));
    QCOMPARE(bar->status(), QQuickWidget::Ready);
    QCOMPARE(bar->items().size(), 2);
    QCOMPARE(button->textColor().alpha(), 0);
    QCOMPARE(bar->gpuAccurateColor().alpha(), 0);
    QCOMPARE(bar->gpuAccurateText().alpha(), 0);
    button->setTextColor(QColor{});
    QCOMPARE(button->textColor().alpha(), 0);
    bar->SetBadgeColors(QColor{}, QColor{}, QColor{});
    QCOMPARE(bar->gpuFastColor().alpha(), 0);

    QSignalSpy clicked{button, &StatusItem::clicked};
    button->click();
    QCOMPARE(clicked.count(), 1);
    QVERIFY(!button->isChecked());
    button->setCheckable(true);
    button->click();
    QVERIFY(button->isChecked());
    button->setDisabled(true);
    button->click();
    QCOMPARE(clicked.count(), 2);

    QSignalSpy menu{label, &StatusItem::customContextMenuRequested};
    label->requestContextMenu(3, 4);
    QCOMPARE(menu.count(), 1);
    QCOMPARE(menu.first().first().toPoint(), QPoint(3, 4));

    label->setText(QStringLiteral("60 FPS"));
    QCOMPARE(label->text(), QStringLiteral("60 FPS"));
    label->hide();
    QVERIFY(label->isHidden());
    label->clear();
    QVERIFY(label->text().isEmpty());
}

void QmlMenuUiTest::statusBarKeyboardAndAccessibility() {
    QWidget host;
    auto* bar = new QmlStatusBar{&host};
    auto* button = bar->AddItem(StatusItem::Button, QStringLiteral("testStatusButton"));
    button->setText(QStringLiteral("GPU accuracy"));
    button->setCheckable(true);
    host.resize(640, 120);
    host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&host, 1000));
    auto* delegate = FindItem(bar->rootObject(), QStringLiteral("testStatusButtonDelegate"));
    QVERIFY(delegate != nullptr);
    auto* accessible = QAccessible::queryAccessibleInterface(delegate);
    QVERIFY(accessible != nullptr);
    QCOMPARE(accessible->role(), QAccessible::Button);
    QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("GPU accuracy"));
    QSignalSpy clicked{button, &StatusItem::clicked};
    bar->setFocus();
    QTest::keyClick(bar, Qt::Key_Tab);
    QTRY_VERIFY(delegate->hasActiveFocus());
    QTest::keyClick(bar, Qt::Key_Space);
    QCOMPARE(clicked.count(), 1);
    QVERIFY(button->isChecked());
    button->setDisabled(true);
    QTest::keyClick(bar, Qt::Key_Return);
    QCOMPARE(clicked.count(), 1);
}

void QmlMenuUiTest::statusBarMessagesExpire() {
    QWidget host;
    auto* bar = new QmlStatusBar{&host};
    QSignalSpy changed{bar, &QmlStatusBar::messageChanged};
    bar->showMessage(QStringLiteral("State saved"), 50);
    QCOMPARE(bar->currentMessage(), QStringLiteral("State saved"));
    QTRY_VERIFY_WITH_TIMEOUT(bar->currentMessage().isEmpty(), 1000);
    QCOMPARE(changed.count(), 2);
    bar->showMessage(QStringLiteral("Busy"));
    QTest::qWait(80);
    QCOMPARE(bar->currentMessage(), QStringLiteral("Busy"));
}

void QmlMenuUiTest::sliderPopupClampsAndEmits() {
    QWidget host;
    QmlSliderPopup popup{&host};
    QCOMPARE(popup.status(), QQuickWidget::Ready);
    popup.setMaximum(200);
    QSignalSpy changed{&popup, &QmlSliderPopup::valueChanged};
    popup.setValue(250);
    QCOMPARE(popup.value(), 200);
    popup.setValue(200);
    QCOMPARE(changed.count(), 1);
    popup.userSetValue(-5);
    QCOMPARE(popup.value(), 0);
    QCOMPARE(changed.count(), 2);
}

int main(int argc, char** argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    if (qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND")) {
        qputenv("QT_QUICK_BACKEND", "software");
    }
    QApplication app{argc, argv};
    QmlMenuUiTest test;
    return QTest::qExec(&test, argc, argv);
}
