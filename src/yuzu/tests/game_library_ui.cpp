// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <vector>
#include <QAccessible>
#include <QApplication>
#include <QDir>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWidget>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

#include "common/fs/path_util.h"
#include "game_library_ui.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/game_list/game_list_p.h"
#include "yuzu/configuration/settings_theme.h"
#include "yuzu/game/game_rows_model.h"
#include "yuzu/game/library_settings.h"
#include "yuzu/game/game_art_item.h"
#include "yuzu/game/carousel_item.h"
#include "yuzu/util/theme_icon_provider.h"

namespace {

QQuickItem* FindQuickItem(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) {
        return item;
    }
    for (auto* child : item->childItems()) {
        if (auto* match = FindQuickItem(child, name)) {
            return match;
        }
    }
    return nullptr;
}

void SaveScreenshot(QWidget* widget, const QString& name) {
    const QString directory = qEnvironmentVariable("EGLANTINE_UI_EVIDENCE_DIR");
    if (directory.isEmpty()) {
        return;
    }
    QCoreApplication::processEvents();
    QDir{}.mkpath(directory);
    widget->grab().save(directory + QStringLiteral("/") + name);
}

QStandardItem* MakeGame(const QString& path, const QString& title, u64 program_id) {
    return new GameListItemPath(path, std::vector<u8>{}, title, QStringLiteral("NSP"), program_id,
                                0, QString{});
}

void FillTree(QStandardItemModel& model) {
    UISettings::values.game_dirs.clear();
    UISettings::values.game_dirs.append(UISettings::GameDir{"/games/a", false, true});
    UISettings::values.game_dirs.append(UISettings::GameDir{"/games/b", false, false});
    UISettings::values.favorited_ids.clear();

    auto* first = new GameListDir(UISettings::values.game_dirs[0]);
    first->appendRow(MakeGame(QStringLiteral("/games/a/zelda.nsp"), QStringLiteral("Zelda"),
                              0x0100000000010000ULL));
    first->appendRow(MakeGame(QStringLiteral("/games/a/mario.nsp"), QStringLiteral("Mario Kart"),
                              0x0100000000020000ULL));
    auto* second = new GameListDir(UISettings::values.game_dirs[1]);
    second->appendRow(MakeGame(QStringLiteral("/games/b/metroid.nsp"), QStringLiteral("Metroid"),
                               0x0100000000030000ULL));
    model.appendRow(new GameListFavorites());
    model.appendRow(first);
    model.appendRow(second);
    model.appendRow(new GameListAddDir());
}

QStringList Titles(const GameRowsModel& rows) {
    QStringList titles;
    for (int row = 0; row < rows.count(); ++row) {
        const QModelIndex index = rows.index(row);
        if (rows.data(index, GameRowsModel::KindRole).toInt() == GameRowsModel::Game) {
            titles << rows.data(index, GameRowsModel::TitleRole).toString();
        } else {
            titles << QStringLiteral("[%1]").arg(
                rows.data(index, GameRowsModel::KindRole).toInt());
        }
    }
    return titles;
}

}

LibraryTestModel::LibraryTestModel(GameRowsModel* flat, GameRowsModel* tree)
    : flat_{flat}, tree_{tree} {}

QObject* LibraryTestModel::flatRows() const { return flat_; }
QObject* LibraryTestModel::treeRows() const { return tree_; }

void LibraryTestModel::setFixedIconSize(bool fixed) {
    fixed_size = fixed;
    emit appearanceChanged();
}

bool LibraryTestModel::handleKey(int key, int row) {
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        activate(row);
        return true;
    }
    return false;
}

void GameLibraryUiTest::requestAddDirectory() {
    ++add_directory_requests;
}

void GameLibraryUiTest::init() {
    UISettings::values.row_1_text_id.SetValue(3);
    UISettings::values.row_2_text_id.SetValue(4);
    UISettings::values.favorites_expanded.SetValue(true);
}

void GameLibraryUiTest::librarySettingsIgnoreUnrelatedChanges() {
    const auto initial = UISettings::LibrarySettings();
    auto& timer = UISettings::values.show_session_timer;
    const bool show_timer = timer.GetValue();
    timer.SetValue(!show_timer);
    const auto after_timer = UISettings::LibrarySettings();
    timer.SetValue(show_timer);
    QVERIFY(initial == after_timer);

    auto& path = UISettings::values.show_path;
    const bool show_path = path.GetValue();
    path.SetValue(!show_path);
    const auto after_path = UISettings::LibrarySettings();
    path.SetValue(show_path);
    QVERIFY(initial != after_path);
    QVERIFY(initial == UISettings::LibrarySettings());
}

void GameLibraryUiTest::treeRowsFollowExpansion() {
    QStandardItemModel model;
    FillTree(model);
    GameRowsModel rows{&model, true};
    rows.Rebuild();

    QCOMPARE(rows.count(), 5);
    QCOMPARE(rows.Total(), 3);
    QCOMPARE(rows.Visible(), 3);
    QCOMPARE(rows.data(rows.index(0), GameRowsModel::KindRole).toInt(),
             static_cast<int>(GameRowsModel::Section));
    QCOMPARE(rows.data(rows.index(0), GameRowsModel::SectionIconRole).toString(),
             QStringLiteral("bad_folder"));
    QVERIFY(rows.data(rows.index(0), GameRowsModel::ExpandedRole).toBool());
    QCOMPARE(rows.data(rows.index(0), GameRowsModel::ChildCountRole).toInt(), 2);
    QVERIFY(rows.isGame(1));
    QVERIFY(rows.isGame(2));
    QVERIFY(!rows.data(rows.index(3), GameRowsModel::ExpandedRole).toBool());
    QCOMPARE(rows.data(rows.index(4), GameRowsModel::KindRole).toInt(),
             static_cast<int>(GameRowsModel::AddDirectory));
    QCOMPARE(rows.data(rows.index(4), GameRowsModel::SectionIconRole).toString(),
             QStringLiteral("list-add"));

    rows.toggleExpanded(3);
    QCoreApplication::processEvents();
    QVERIFY(UISettings::values.game_dirs[1].expanded);
    QCOMPARE(rows.count(), 6);
    QCOMPARE(rows.data(rows.index(4), GameRowsModel::TitleRole).toString(),
             QStringLiteral("Metroid"));
    QCOMPARE(rows.SourceIndex(4).data(GameListItemPath::FullPathRole).toString(),
             QStringLiteral("/games/b/metroid.nsp"));
    QCOMPARE(rows.RowOf(rows.SourceIndex(4)), 4);

    rows.toggleExpanded(0);
    QCoreApplication::processEvents();
    QVERIFY(!UISettings::values.game_dirs[0].expanded);
    QCOMPARE(rows.count(), 4);
}

void GameLibraryUiTest::treeRowsFilterAndCount() {
    QStandardItemModel model;
    FillTree(model);
    GameRowsModel rows{&model, true};
    rows.Rebuild();

    rows.SetFilter(QStringLiteral("kart"));
    QCoreApplication::processEvents();
    QCOMPARE(rows.Visible(), 1);
    QCOMPARE(rows.Total(), 3);
    QCOMPARE(Titles(rows), (QStringList{QStringLiteral("[1]"), QStringLiteral("Mario Kart"),
                                        QStringLiteral("[2]")}));

    rows.SetFilter(QStringLiteral("zelda"));
    QCOMPARE(rows.Visible(), 1);
    QCOMPARE(rows.count(), 3);

    rows.SetFilter({});
    QCoreApplication::processEvents();
    QCOMPARE(rows.Visible(), 3);
    QCOMPARE(rows.count(), 5);
}

void GameLibraryUiTest::favoritesDistinguishCopies() {
    QStandardItemModel model;
    const auto older_path = QStringLiteral("/games/version-1.nsp");
    const auto newer_path = QStringLiteral("/games/version-2.nsp");
    constexpr u64 id = 0x0100000000010000ULL;
    model.appendRow(MakeGame(older_path, QStringLiteral("Racer"), id));
    model.appendRow(MakeGame(newer_path, QStringLiteral("Racer"), id));
    UISettings::values.favorite_games = {{newer_path, id}};

    GameRowsModel rows{&model, false};
    rows.Rebuild();
    QCOMPARE(rows.count(), 2);
    QVERIFY(!rows.index(0, 0).data(GameRowsModel::FavoriteRole).toBool());
    QVERIFY(rows.index(1, 0).data(GameRowsModel::FavoriteRole).toBool());
    UISettings::values.favorite_games.clear();
}

void GameLibraryUiTest::flatRowsFilter() {
    UISettings::values.favorited_ids.clear();
    QStandardItemModel model;
    model.appendRow(MakeGame(QStringLiteral("/g/zelda.nsp"), QStringLiteral("Zelda"),
                             0x0100000000010000ULL));
    model.appendRow(MakeGame(QStringLiteral("/g/metroid.nsp"), QStringLiteral("Metroid"),
                             0x0100000000030000ULL));
    GameRowsModel rows{&model, false};
    rows.Rebuild();
    QCOMPARE(rows.count(), 2);
    QCOMPARE(rows.Total(), 2);

    rows.SetFilter(QStringLiteral("metr"));
    QCoreApplication::processEvents();
    QCOMPARE(rows.count(), 1);
    QCOMPARE(rows.Visible(), 1);
    QCOMPARE(rows.data(rows.index(0), GameRowsModel::TitleRole).toString(),
             QStringLiteral("Metroid"));

    model.removeRow(1);
    QCOMPARE(rows.count(), 0);
}

void GameLibraryUiTest::publishSortedScanOnce() {
    QStandardItemModel model;
    GameRowsModel rows{&model, false};
    QSignalSpy inserts{&rows, &QAbstractItemModel::rowsInserted};
    rows.SetPopulating(true);
    model.appendRow(MakeGame(QStringLiteral("/g/zelda.nsp"), QStringLiteral("Zelda"), 1));
    QCoreApplication::processEvents();
    QCOMPARE(rows.count(), 0);
    model.appendRow(MakeGame(QStringLiteral("/g/metroid.nsp"), QStringLiteral("Metroid"), 2));
    rows.SetFilter(QStringLiteral("e"));
    model.sort(0);
    QCoreApplication::processEvents();
    QCOMPARE(rows.count(), 0);
    rows.SetPopulating(false);
    QCOMPARE(inserts.count(), 1);
    QCOMPARE(Titles(rows), QStringList({QStringLiteral("Metroid"), QStringLiteral("Zelda")}));
    rows.SetFilter(QStringLiteral("metr"));
    QCOMPARE(rows.count(), 1);
}

void GameLibraryUiTest::placeholderLoadsAndRequestsDirectory() {
    SettingsTheme theme;
    QQuickWidget view;
    theme.Update(view.palette());
    view.setResizeMode(QQuickWidget::SizeRootObjectToView);
    view.engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider{&view});
    view.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    view.rootContext()->setContextProperty(QStringLiteral("placeholder"), this);
    view.setSource(QUrl{QStringLiteral("qrc:/qml/GameListPlaceholder.qml")});
    view.resize(640, 480);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view, 1000));
    QCOMPARE(view.status(), QQuickWidget::Ready);
    QVERIFY(view.errors().isEmpty());
    QQuickItem* root = view.rootObject();
    QVERIFY(root != nullptr);
    auto* text = root->findChild<QQuickItem*>(QStringLiteral("gameListPlaceholderText"));
    QVERIFY(text != nullptr);
    QCOMPARE(text->property("text").toString(),
             QStringLiteral("Double-click to add a new folder to the game list"));
    SaveScreenshot(&view, QStringLiteral("game-list-placeholder.png"));

    add_directory_requests = 0;
    QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint{320, 240});
    QTRY_COMPARE(add_directory_requests, 1);
}

void GameLibraryUiTest::fixedIconSizeLabelToggles() {
    QVERIFY(UISettings::values.fixed_game_icon_size.GetDefault());
    LibraryTestModel library{nullptr, nullptr};
    library.setFixedIconSize(true);
    SettingsTheme theme;
    theme.Update(qApp->palette());
    QQuickWidget view;
    view.setResizeMode(QQuickWidget::SizeRootObjectToView);
    view.engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider{&view});
    view.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    view.rootContext()->setContextProperty(QStringLiteral("library"), &library);
    view.setSource(QUrl{QStringLiteral("qrc:/qml/GameSearchBar.qml")});
    view.resize(800, 46);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view, 1000));
    QCOMPARE(view.status(), QQuickWidget::Ready);

    auto* checkbox = FindQuickItem(view.rootObject(), QStringLiteral("fixedIconSize"));
    QVERIFY(checkbox != nullptr);
    auto* indicator = checkbox->property("indicator").value<QQuickItem*>();
    QVERIFY(indicator != nullptr);
    const auto label = checkbox->mapToScene(
        QPointF{indicator->width() + checkbox->property("spacing").toReal() + 8,
                checkbox->height() / 2}).toPoint();
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, label);
    QVERIFY(!library.fixedIconSize());
    QVERIFY(!checkbox->property("checked").toBool());
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, label);
    QVERIFY(library.fixedIconSize());
    QVERIFY(checkbox->property("checked").toBool());
}

void GameLibraryUiTest::renderedLibraryViews_data() {
    QTest::addColumn<QString>("themeId");
    QTest::addColumn<QColor>("background");
    for (const auto& preset : UISettings::themes) {
        for (const QColor background : {QColor{Qt::black}, QColor{Qt::white}}) {
            const QByteArray label = QByteArray{preset.id} + '-' + background.name().mid(1).toLatin1();
            QTest::newRow(label.constData()) << QString::fromLatin1(preset.id) << background;
        }
    }
}

void GameLibraryUiTest::renderedLibraryViews() {
    QFETCH(QString, themeId);
    QFETCH(QColor, background);
    QStandardItemModel tree_source;
    FillTree(tree_source);
    GameRowsModel tree{&tree_source, true};
    tree.Rebuild();
    QStandardItemModel flat_source;
    flat_source.appendRow(MakeGame(QStringLiteral("/g/zelda.nsp"), QStringLiteral("Zelda"),
                                   0x0100000000010000ULL));
    flat_source.appendRow(MakeGame(QStringLiteral("/g/mario.nsp"), QStringLiteral("Mario Kart"),
                                   0x0100000000020000ULL));
    GameRowsModel flat{&flat_source, false};
    flat.Rebuild();
    LibraryTestModel library{&flat, &tree};
    const auto palette = UISettings::MakePalette(UISettings::GetTheme(themeId.toStdString()));
    qApp->setPalette(palette);
    SettingsTheme theme;
    theme.Update(palette);
    for (const auto& name : {QStringLiteral("GameTreeView"), QStringLiteral("GameGridView"),
                             QStringLiteral("GameCarouselView")}) {
        QQuickWidget view;
        view.setResizeMode(QQuickWidget::SizeRootObjectToView);
        view.setClearColor(background);
        view.engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider{&view});
        view.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        view.rootContext()->setContextProperty(QStringLiteral("library"), &library);
        const bool is_tree = name == QStringLiteral("GameTreeView");
        const bool is_grid = name == QStringLiteral("GameGridView");
        QVariantMap properties;
        if (is_tree || is_grid) {
            properties.insert(QStringLiteral("startupReveal"), QVariant::fromValue(&library));
        }
        if (is_grid) {
            properties.insert(QStringLiteral("reflowing"), false);
        }
        const QUrl source{QStringLiteral("qrc:/qml/%1.qml").arg(name)};
        auto* component = new QQmlComponent(view.engine(), source, &view);
        auto* content = component->createWithInitialProperties(properties, view.rootContext());
        QVERIFY2(content != nullptr, qPrintable(component->errorString()));
        view.setContent(source, component, content);
        view.resize(800, 600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view, 1000));
        QCOMPARE(view.status(), QQuickWidget::Ready);
        auto* root = view.rootObject();
        QVERIFY(root != nullptr);
        if (is_tree || is_grid) {
            const auto icon_size = [&] { return root->property("iconSize").toInt(); };
            QCOMPARE(icon_size(), 96);
            view.resize(800, 500);
            QTRY_COMPARE(icon_size(), 80);
            library.setFixedIconSize(true);
            QTRY_COMPARE(icon_size(), 96);
            view.resize(800, 600);
            QTRY_COMPARE(icon_size(), 96);
            library.setFixedIconSize(false);
        }
        const int row = is_tree ? 1 : 0;
        QVERIFY(root->setProperty("currentIndex", row));
        QCoreApplication::processEvents();
        view.setFocus(Qt::TabFocusReason);
        root->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY(root->hasActiveFocus());
        library.activated = -1;
        QTest::keyClick(&view, Qt::Key_Return);
        QTRY_COMPARE(library.activated, row);
        if (is_tree || is_grid) {
            const QString item_name = is_tree ? QStringLiteral("gameTreeRow_1")
                                              : QStringLiteral("GameCard");
            auto* item = FindQuickItem(root, item_name);
            QVERIFY(item != nullptr);
            auto* accessible = QAccessible::queryAccessibleInterface(item);
            QVERIFY(accessible != nullptr);
            QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("Zelda"));
            QCOMPARE(accessible->role(), is_tree ? QAccessible::TreeItem : QAccessible::ListItem);
            QVERIFY(accessible->state().selected);
            QVERIFY(accessible->actionInterface() != nullptr);
            library.activated = -1;
            accessible->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
            QCOMPARE(library.activated, row);
            auto* card = FindQuickItem(root, is_tree ? QStringLiteral("gameTreeCard_1")
                                                   : QStringLiteral("gameGridCard_0"));
            QVERIFY(card != nullptr);
            QCOMPARE(card->property("color").value<QColor>().alpha(), 255);
            auto* focus = is_tree ? FindQuickItem(root, QStringLiteral("gameTreeFocus_1")) : card;
            QVERIFY(focus != nullptr);
            auto* border = focus->property("border").value<QObject*>();
            QVERIFY(border != nullptr);
            QCOMPARE(border->property("width").toInt(), 2);
            const QPointF point = card->mapToScene(QPointF(card->width() - 12, card->height() - 12));
            const QImage image = view.grabFramebuffer();
            const QPoint pixel = (point * image.devicePixelRatio()).toPoint();
            QCOMPARE(image.pixelColor(pixel).rgba(), card->property("color").value<QColor>().rgba());
            if (is_tree) {
                QCOMPARE(card->x(), 24.0);
                QCOMPARE(item->width() - card->x() - card->width(), 24.0);
                auto* icon = FindQuickItem(root, QStringLiteral("gameTreeSectionIcon_0"));
                QVERIFY(icon != nullptr);
                QTRY_COMPARE(icon->property("status").toInt(), 1);
                const auto icon_url = icon->property("source").toUrl();
                QCOMPARE(icon_url.path(), QStringLiteral("/bad_folder"));
                QCOMPARE(QColor{QUrlQuery{icon_url}.queryItemValue(QStringLiteral("color"), QUrl::FullyDecoded)}.rgba(),
                         theme.text().rgba());
                if (themeId == QStringLiteral("eglantine_dark") && background == QColor{Qt::white}) {
                    theme.Update(UISettings::MakePalette(UISettings::GetTheme("high_contrast_light")));
                    QTRY_COMPARE(QColor{QUrlQuery{icon->property("source").toUrl()}.queryItemValue(
                                     QStringLiteral("color"), QUrl::FullyDecoded)}.rgba(),
                                 theme.text().rgba());
                    QTRY_COMPARE(icon->property("status").toInt(), 1);
                    theme.Update(palette);
                }
            }
        } else {
            auto* carousel = FindQuickItem(root, QStringLiteral("gameCarousel"));
            QVERIFY(carousel != nullptr);
            auto* accessible = QAccessible::queryAccessibleInterface(carousel);
            QVERIFY(accessible != nullptr);
            QCOMPARE(accessible->role(), QAccessible::List);
            QCOMPARE(accessible->text(QAccessible::Description), QStringLiteral("Zelda, 1 of 2"));
            QTest::keyClick(&view, Qt::Key_Right);
            QTRY_COMPARE_WITH_TIMEOUT(accessible->text(QAccessible::Description),
                                      QStringLiteral("Mario Kart, 2 of 2"), 1500);
            library.activated = -1;
            QTest::keyClick(&view, Qt::Key_Return);
            QTRY_COMPARE(library.activated, 1);
            QTest::qWait(250);
            const auto focusChangesRendering = [&] {
                const QImage focused = view.grabFramebuffer();
                view.clearFocus();
                QCoreApplication::processEvents();
                const QImage unfocused = view.grabFramebuffer();
                int changed = 0;
                for (int y = 0; y < focused.height(); ++y) {
                    for (int x = 0; x < focused.width(); ++x) {
                        if (focused.pixel(x, y) != unfocused.pixel(x, y)) {
                            ++changed;
                        }
                    }
                }
                view.setFocus(Qt::TabFocusReason);
                root->forceActiveFocus(Qt::TabFocusReason);
                return changed > 50;
            };
            QVERIFY(focusChangesRendering());
            if (themeId == QStringLiteral("eglantine_dark") && background == QColor{Qt::white}) {
                const bool old_borders = UISettings::values.game_icon_borders.GetValue();
                const auto old_kind = UISettings::values.game_cartridge_kind.GetValue();
                UISettings::values.game_icon_borders.SetValue(true);
                UISettings::values.game_cartridge_kind.SetValue(1);
                carousel->setProperty("revision", theme.revision() + 1);
                QCoreApplication::processEvents();
                const bool cartridge_focus = focusChangesRendering();
                UISettings::values.game_icon_borders.SetValue(old_borders);
                UISettings::values.game_cartridge_kind.SetValue(old_kind);
                QVERIFY(cartridge_focus);
            }
            auto* pager = FindQuickItem(root, QStringLiteral("carouselPagerBackground"));
            QVERIFY(pager != nullptr);
            QCOMPARE(pager->property("color").value<QColor>().alpha(), 255);
        }
        const QString directory = qEnvironmentVariable("EGLANTINE_UI_EVIDENCE_DIR");
        if (!directory.isEmpty()) {
            QDir{}.mkpath(directory);
            view.grabFramebuffer().save(directory + QStringLiteral("/library-%1-%2-%3.png")
                                                        .arg(themeId, name, background.name().mid(1)));
        }
        view.setSource(QUrl{});
    }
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
    qmlRegisterType<GameArtItem>("Eglantine.Library", 1, 0, "GameArt");
    qmlRegisterType<GameCarouselItem>("Eglantine.Library", 1, 0, "GameCarousel");
    GameLibraryUiTest test;
    return QTest::qExec(&test, argc, argv);
}
