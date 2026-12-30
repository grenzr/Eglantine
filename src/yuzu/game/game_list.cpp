// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2015 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <filesystem>
#include <functional>
#include <string_view>

#include <QActionGroup>
#include <QApplication>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPointer>
#include <QProcess>
#include <QQmlContext>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSet>
#include <QStyleHints>
#include <QThreadPool>
#include <QUrl>
#include <QVariantMap>
#include <QtQml/qqml.h>
#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#endif

#include "common/common_types.h"
#include "common/fs/fs.h"
#include "common/fs/path_util.h"
#include "common/game_presets.h"
#include "common/logging.h"
#include "core/core.h"
#include "core/file_sys/nup_writer.h"
#ifdef EGLANTINE_NX_TOOLS
#include "yuzu/nx_tools.h"
#endif
#include "core/file_sys/card_image.h"
#include "core/file_sys/common_funcs.h"
#include "core/file_sys/content_archive.h"
#include "core/file_sys/patch_manager.h"
#include "core/file_sys/registered_cache.h"
#include "core/file_sys/submission_package.h"
#include "core/hle/service/am.h"
#include "core/loader/loader.h"
#include "core/loader/nx.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/game_list/game_list_p.h"
#include "qt_common/game_list/model.h"
#include "qt_common/game_list/worker.h"
#include "qt_common/qt_common.h"
#include "qt_common/util/game.h"
#include "qt_common/util/game_art.h"
#include "yuzu/configuration/settings_theme.h"
#include "yuzu/game/carousel_item.h"
#include "yuzu/game/common.h"
#include "yuzu/game/flat_game_list.h"
#include "yuzu/game/game_art_item.h"
#include "yuzu/game/game_details.h"
#include "yuzu/game/game_list.h"
#include "yuzu/game/game_rows_model.h"
#include "yuzu/game/home_backdrop_item.h"
#include "yuzu/game/home_background.h"
#include "yuzu/game/home_customize.h"
#include "yuzu/game/menu_icons.h"
#include "yuzu/main_window.h"
#include "yuzu/shader_warm_dialog.h"
#include "yuzu/util/controller_navigation.h"
#include "yuzu/util/qml_menu.h"
#include "yuzu/util/qml_message_box.h"
#include "yuzu/util/theme_icon_provider.h"

namespace {

#include "yuzu/game/game_list_tables.inc"

void RegisterLibraryTypes() {
    static bool registered = false;
    if (registered) {
        return;
    }
    registered = true;
    qmlRegisterType<GameArtItem>("Eglantine.Library", 1, 0, "GameArt");
    qmlRegisterType<GameCarouselItem>("Eglantine.Library", 1, 0, "GameCarousel");
    qmlRegisterType<HomeBackdropItem>("Eglantine.Library", 1, 0, "HomeBackdrop");
}

bool IsDirectory(GameListItemType type) {
    return type == GameListItemType::CustomDir || type == GameListItemType::SdmcDir ||
           type == GameListItemType::UserNandDir || type == GameListItemType::SysNandDir;
}

GameListItemType TypeOf(const QModelIndex& index) {
    return index.sibling(index.row(), 0).data(GameListItem::TypeRole).value<GameListItemType>();
}

void CollapseSeparators(QMenu* menu) {
    bool previous_separator = true;
    QAction* last_separator = nullptr;
    for (QAction* action : menu->actions()) {
        if (action->isSeparator()) {
            if (previous_separator) {
                menu->removeAction(action);
                continue;
            }
            previous_separator = true;
            last_separator = action;
            continue;
        }
        previous_separator = false;
        last_separator = nullptr;
        if (QMenu* sub = action->menu()) {
            CollapseSeparators(sub);
        }
    }
    if (last_separator) {
        menu->removeAction(last_separator);
    }
}

void RevealPath(const QString& path) {
    const QFileInfo info(path);
#if defined(Q_OS_WIN)
    QProcess::startDetached(QStringLiteral("explorer.exe"),
                            {QStringLiteral("/select,"),
                             QDir::toNativeSeparators(info.absoluteFilePath())});
#elif defined(Q_OS_MACOS)
    QProcess::startDetached(QStringLiteral("open"),
                            {QStringLiteral("-R"), info.absoluteFilePath()});
#else
#ifdef Q_OS_LINUX
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.FileManager1"),
        QStringLiteral("/org/freedesktop/FileManager1"),
        QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("ShowItems"));
    call << QStringList{QUrl::fromLocalFile(info.absoluteFilePath()).toString()} << QString{};
    if (QDBusConnection::sessionBus().call(call, QDBus::Block, 1000).type() !=
        QDBusMessage::ErrorMessage) {
        return;
    }
#endif
    QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
#endif
}

}

GameList::GameList(FileSys::VirtualFilesystem vfs_, FileSys::ManualContentProvider* provider_,
                   PlayTime::PlayTimeManager& play_time_manager_, Core::System& system_,
                   MainWindow* parent)
    : QQuickWidget{parent}, vfs{std::move(vfs_)}, provider{provider_}, main_window{parent},
      theme{new SettingsTheme{this}},
      item_model{new GameListModel(vfs, provider, play_time_manager_, system_, this)},
      flat_model{new FlatGameList(item_model, this)},
      tree_rows{new GameRowsModel(item_model, true, this)},
      flat_rows{new GameRowsModel(flat_model, false, this)},
      background{new HomeBackground(this)}, details{new GameDetailsModel(this)},
      customize{new HomeCustomizeModel(background, this)},
      controller_navigation{new ControllerNavigation(system_.HIDCore(), this)},
      details_pool{new QThreadPool(this)}, play_time_manager{play_time_manager_},
      system{system_} {
    RegisterLibraryTypes();
    setObjectName(QStringLiteral("gameLibrary"));
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setFocusPolicy(Qt::StrongFocus);
    game_list_mode = UISettings::values.game_list_mode.GetValue();

    details_pool->setMaxThreadCount(1);
    QmlMenu::InstallIconProvider(engine());
    engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider{this});
    engine()->addImageProvider(QStringLiteral("libraryglyph"), new MenuIcons::GlyphProvider);
    theme->Update(palette());
    setClearColor(palette().color(QPalette::Window));
    rootContext()->setContextProperty(QStringLiteral("theme"), theme);
    rootContext()->setContextProperty(QStringLiteral("library"), this);

    details_timer.setSingleShot(true);
    details_timer.setInterval(120);
    connect(&details_timer, &QTimer::timeout, this, [this] {
        if (current_index.isValid() && current_index != details_index && details_open) {
            ShowGameDetails(current_index);
        }
    });
    double_click_timer.setSingleShot(true);
    connect(&double_click_timer, &QTimer::timeout, this, [this] {
        qApp->removeEventFilter(this);
        clicked_index = QPersistentModelIndex{};
    });

    for (GameRowsModel* rows : {tree_rows, flat_rows}) {
        connect(rows, &GameRowsModel::resultsChanged, this, &GameList::resultsChanged);
    }

    connect(controller_navigation, &ControllerNavigation::TriggerKeyboardEvent, this,
            [this](Qt::Key key) {
                if (system.IsPoweredOn() || !isActiveWindow()) {
                    return;
                }
                if (!controller_used) {
                    controller_used = true;
                    emit controllerHintsChanged();
                }
                emit viewFocusRequested();
                QCoreApplication::postEvent(this,
                                            new QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier));
            });

    connect(item_model, &GameListModel::PopulatingCompleted, this,
            &GameList::OnPopulatingCompleted);
    connect(item_model, &GameListModel::ShowList, this, &GameList::ShowList);
    connect(item_model, &GameListModel::SaveConfig, this, &GameList::SaveConfig);
    connect(item_model, &GameListModel::PopulatingStarted, this, &GameList::OnPopulate);

    qRegisterMetaType<QList<QStandardItem*>>("QList<QStandardItem*>");

    SetupCustomization();
    SetupGameDetails();
    ApplySort();

    setSource(QUrl{QStringLiteral("qrc:/qml/GameLibrary.qml")});
}

GameList::~GameList() {
    UnloadController();
}

void GameList::SetNupConversionRunning(bool running) {
    nup_conversion_running = running;
}

void GameList::SetNxToolRunning(bool running) {
    nx_tool_running = running;
}

QObject* GameList::TreeRows() const {
    return tree_rows;
}

QObject* GameList::FlatRows() const {
    return flat_rows;
}

QObject* GameList::Background() const {
    return background;
}

QObject* GameList::Details() const {
    return details;
}

QObject* GameList::Customize() const {
    return customize;
}

int GameList::Mode() const {
    switch (game_list_mode) {
    case Settings::GameListMode::GridView:
        return 1;
    case Settings::GameListMode::CarouselView:
        return 2;
    case Settings::GameListMode::TreeView:
        break;
    }
    return 0;
}

int GameList::IconSize() const {
    return static_cast<int>(UISettings::IconSizeSetting(game_list_mode).GetValue());
}

int GameList::MinIconSize() const {
    return static_cast<int>(UISettings::IconRange(game_list_mode).minimum);
}

int GameList::MaxIconSize() const {
    return static_cast<int>(UISettings::IconRange(game_list_mode).maximum);
}

bool GameList::FixedIconSize() const {
    return UISettings::values.fixed_game_icon_size.GetValue();
}

bool GameList::ShowNames() const {
    return UISettings::values.show_game_name.GetValue();
}

bool GameList::ShowPath() const {
    return UISettings::values.show_path.GetValue();
}

bool GameList::Borders() const {
    return UISettings::values.game_icon_borders.GetValue();
}

bool GameList::Cartridge() const {
    return Borders() && UISettings::values.game_cartridge_kind.GetValue() == 1;
}

bool GameList::BannerBackground() const {
    return UISettings::values.carousel_banner_background.GetValue();
}

bool GameList::BackgroundActive() const {
    return !background->IsEmpty();
}

QVariantList GameList::Columns() const {
    QVariantList columns;
    const QFontMetrics metrics(font());
    for (const GameListColumn& column : game_list_columns) {
        if (!column.shown()) {
            continue;
        }
        const int width =
            column.chars > 0 ? metrics.averageCharWidth() * column.chars + 20 : column.width;
        columns << QVariantMap{{QStringLiteral("id"), QString::fromLatin1(column.id)},
                               {QStringLiteral("width"), width},
                               {QStringLiteral("stretch"), column.stretch}};
    }
    return columns;
}

int GameList::VisibleResults() const {
    return ActiveRows()->Visible();
}

int GameList::TotalResults() const {
    return ActiveRows()->Total();
}

QString GameList::SortLabel() const {
    const int column = UISettings::values.game_list_sort_column.GetValue();
    for (const GameSortColumn& entry : game_sort_columns) {
        if (entry.column == column) {
            return QCoreApplication::translate("GameListSearchField", entry.label);
        }
    }
    return QCoreApplication::translate("GameListSearchField", game_sort_columns[0].label);
}

bool GameList::SortDescending() const {
    return UISettings::values.game_list_sort_descending.GetValue();
}

int GameList::DetailsWidth() const {
    return static_cast<int>(UISettings::values.home_details_panel_width.GetValue());
}

int GameList::CustomizeWidth() const {
    return static_cast<int>(UISettings::values.home_customize_panel_width.GetValue());
}

QString GameList::ControllerHints() const {
    if (!controller_used) {
        return {};
    }
    return QStringList{tr("\u24B6 Play"), tr("\u2295 Options"), tr("\u24CE Favorite"),
                       tr("\u24CD Settings")}
        .join(QStringLiteral("   "));
}

GameRowsModel* GameList::ActiveRows() const {
    return game_list_mode == Settings::GameListMode::TreeView ? tree_rows : flat_rows;
}

QModelIndex GameList::SourceAt(int row) const {
    const QModelIndex index = ActiveRows()->SourceIndex(row);
    if (!index.isValid() || index.model() != flat_model) {
        return index;
    }
    return flat_model->mapToSource(index);
}

int GameList::RowFor(const QModelIndex& source) const {
    if (!source.isValid()) {
        return -1;
    }
    const QModelIndex key = source.sibling(source.row(), 0);
    if (game_list_mode == Settings::GameListMode::TreeView) {
        return tree_rows->RowOf(key);
    }
    QModelIndex flat = flat_model->mapFromSource(key);
    if (!flat.isValid()) {
        const auto entry = GameListItemPath::Entry(key);
        flat = flat_model->mapFromSource(FindGame(entry.path, entry.program_id));
    }
    return flat_rows->RowOf(flat);
}

void GameList::Touch() {
    ++appearance;
    emit appearanceChanged();
    tree_rows->Refresh();
    flat_rows->Refresh();
}

void GameList::SyncCurrentRow() {
    emit currentRowRequested(RowFor(current_index));
}

QString GameList::GetLastFilterResultItem() const {
    const QString filter = filter_text.toLower();
    if (game_list_mode == Settings::GameListMode::TreeView) {
        QString file_path;
        for (int i = 1; i < item_model->rowCount() - 1; ++i) {
            const QStandardItem* folder = item_model->item(i, 0);
            for (int j = 0; j < folder->rowCount(); ++j) {
                const QStandardItem* child = folder->child(j, 0);
                if (child && Yuzu::FilterMatches(filter, child)) {
                    file_path = child->data(GameListItemPath::FullPathRole).toString();
                }
            }
        }
        return file_path;
    }
    for (int row = 0; row < flat_model->rowCount(); ++row) {
        const QModelIndex index = flat_model->index(row, 0);
        if (Yuzu::FilterMatches(filter, index)) {
            return index.data(GameListItemPath::FullPathRole).toString();
        }
    }
    return {};
}

void GameList::ClearFilter() {
    setFilterText({});
}

void GameList::setFilterText(const QString& text) {
    if (filter_text == text) {
        return;
    }
    filter_text = text;
    ApplyFilter();
    emit filterChanged();
    emit resultsChanged();
}

void GameList::ApplyFilter() {
    const QString filter = filter_text.toLower();
    tree_rows->SetFilter(filter);
    flat_rows->SetFilter(filter);
}

void GameList::SetFilterFocus() {
    if (item_model->rowCount() > 0) {
        setFocus();
        emit filterFocusRequested();
    }
}

void GameList::SetFilterVisible(bool visibility) {
    if (filter_visible != visibility) {
        filter_visible = visibility;
        emit filterVisibleChanged();
    }
}

bool GameList::IsEmpty() const {
    return item_model->IsEmpty();
}

bool GameList::IsPopulating() const {
    return populating;
}

void GameList::OnPopulate() {
    populating = true;
    tree_rows->SetPopulating(true);
    flat_rows->SetPopulating(true);
    emit populatingChanged();
    emit PopulatingStarted();
    emit ShowList(true);
    Touch();
}

void GameList::PopulateAsync(QVector<UISettings::GameDir>& game_dirs) {
    item_model->PopulateAsync(game_dirs);
}

void GameList::SetScanEnabled(bool enabled) {
    item_model->SetScanEnabled(enabled);
    if (!enabled) {
        details_pool->waitForDone();
    }
}

void GameList::SaveInterfaceLayout() {
    const int column = UISettings::values.game_list_sort_column.GetValue();
    const bool known = std::any_of(game_sort_columns.begin(), game_sort_columns.end(),
                                   [column](const GameSortColumn& entry) {
                                       return entry.column == column;
                                   });
    if (!known) {
        UISettings::values.game_list_sort_column = static_cast<u8>(game_sort_columns[0].column);
    }
}

void GameList::LoadInterfaceLayout() {
    SaveInterfaceLayout();
    ApplySort();
}

void GameList::ApplySort() {
    const int column = UISettings::values.game_list_sort_column.GetValue();
    const Qt::SortOrder order =
        SortDescending() ? Qt::DescendingOrder : Qt::AscendingOrder;
    item_model->sort(column, order);
    flat_model->sort(column, order);
    emit sortChanged();
}

QStandardItemModel* GameList::GetModel() const {
    return item_model;
}

void GameList::UnloadController() {
    controller_navigation->UnloadController();
}

void GameList::ResetViewMode() {
    const auto mode = UISettings::values.game_list_mode.GetValue();
    const bool switching = mode != game_list_mode;
    game_list_mode = mode;
    customize->SyncFromSettings();
    Touch();
    emit viewChanged();
    emit resultsChanged();
    if (switching && mode == Settings::GameListMode::CarouselView && BannerBackground()) {
        emit bannerRefreshRequested();
    }
    SyncCurrentRow();
}

void GameList::ApplyBackground(int kind) {
    const auto saved_color = [](const auto& setting) {
        return HomeBackground::ColorFromString(QString::fromStdString(setting.GetValue()));
    };
    switch (HomeBackground::KindFromInt(kind)) {
    case HomeBackground::Kind::Solid:
        background->SetSolid(saved_color(UISettings::values.home_background_color));
        break;
    case HomeBackground::Kind::Gradient:
        background->SetGradient(saved_color(UISettings::values.home_background_color),
                                saved_color(UISettings::values.home_background_color2));
        break;
    case HomeBackground::Kind::Picture: {
        const QString saved = QString::fromStdString(UISettings::values.home_background.GetValue());
        if (!background->SetSource(saved) && !saved.isEmpty()) {
            LOG_WARNING(Frontend, "Home screen background {} could not be loaded",
                        saved.toStdString());
        }
        break;
    }
    }
    Touch();
}

void GameList::SetupCustomization() {
    connect(customize, &HomeCustomizeModel::CloseRequested, this,
            [this] { ShowCustomizePanel(false); });
    connect(customize, &HomeCustomizeModel::BackgroundChosen, this, &GameList::SetHomeBackground);
    connect(customize, &HomeCustomizeModel::RecentBackgroundRemoved, this,
            &GameList::RemoveRecentBackground);
    connect(customize, &HomeCustomizeModel::BackgroundKindRequested, this,
            [this](HomeBackground::Kind kind) {
                UISettings::values.home_background_kind = static_cast<u8>(kind);
                ApplyBackground(static_cast<int>(kind));
                customize->SyncFromSettings();
                emit SaveConfig();
            });
    connect(customize, &HomeCustomizeModel::BackgroundColorRequested, this,
            [this](int index, const QColor& color) {
                auto& setting = index == 1 ? UISettings::values.home_background_color2
                                           : UISettings::values.home_background_color;
                setting = color.name().toStdString();
                ApplyBackground(UISettings::values.home_background_kind.GetValue());
                customize->SyncFromSettings();
                emit SaveConfig();
            });
    connect(customize, &HomeCustomizeModel::BackgroundColorResetRequested, this, [this](int index) {
        auto& setting = index == 1 ? UISettings::values.home_background_color2
                                   : UISettings::values.home_background_color;
        setting = setting.GetDefault();
        ApplyBackground(UISettings::values.home_background_kind.GetValue());
        customize->SyncFromSettings();
        emit SaveConfig();
    });
    connect(customize, &HomeCustomizeModel::ResetOptionsRequested, this, [this] {
        UISettings::values.home_background_kind =
            UISettings::values.home_background_kind.GetDefault();
        UISettings::values.home_background = UISettings::values.home_background.GetDefault();
        UISettings::values.home_background_color =
            UISettings::values.home_background_color.GetDefault();
        UISettings::values.home_background_color2 =
            UISettings::values.home_background_color2.GetDefault();
        UISettings::values.game_icon_borders = UISettings::values.game_icon_borders.GetDefault();
        UISettings::values.game_cartridge_kind =
            UISettings::values.game_cartridge_kind.GetDefault();
        UISettings::values.carousel_side_count =
            UISettings::values.carousel_side_count.GetDefault();
        UISettings::values.carousel_banner_background =
            UISettings::values.carousel_banner_background.GetDefault();

        background->SetSource(QString{});
        Touch();
        auto& fixed_size = UISettings::values.fixed_game_icon_size;
        fixed_size.SetValue(fixed_size.GetDefault());
        for (const auto mode : {Settings::GameListMode::TreeView, Settings::GameListMode::GridView,
                                Settings::GameListMode::CarouselView}) {
            auto& percent = UISettings::IconPercentSetting(mode);
            auto& pixels = UISettings::FixedIconSizeSetting(mode);
            percent.SetValue(percent.GetDefault());
            pixels.SetValue(pixels.GetDefault());
        }
        emit GameListModeRequested(UISettings::values.game_list_mode.GetDefault());
        emit GameIconSizeRequested(UISettings::IconSizeSetting(game_list_mode).GetValue());
        customize->SyncFromSettings();
        emit SaveConfig();
    });
    connect(customize, &HomeCustomizeModel::GameListModeRequested, this,
            &GameList::GameListModeRequested);
    connect(customize, &HomeCustomizeModel::GameIconBordersRequested, this, [this](bool show) {
        UISettings::values.game_icon_borders = show;
        customize->SyncFromSettings();
        Touch();
    });
    connect(customize, &HomeCustomizeModel::CartridgeKindRequested, this, [this](u8 kind) {
        UISettings::values.game_cartridge_kind = kind;
        customize->SyncFromSettings();
        Touch();
        emit SaveConfig();
    });
    connect(customize, &HomeCustomizeModel::CarouselSideCountRequested, this, [this](u8 count) {
        UISettings::values.carousel_side_count = count;
        customize->SyncFromSettings();
        Touch();
        emit SaveConfig();
    });
    connect(customize, &HomeCustomizeModel::CarouselBannerBackgroundRequested, this,
            [this](bool show) {
                UISettings::values.carousel_banner_background = show;
                customize->SyncFromSettings();
                Touch();
                if (show) {
                    emit bannerRefreshRequested();
                }
                emit SaveConfig();
            });

    ApplyBackground(UISettings::values.home_background_kind.GetValue());
}

void GameList::ShowCustomizePanel(bool show) {
    if (show) {
        HideGameDetails();
        customize->SyncFromSettings();
    }
    if (customize_open == show) {
        return;
    }
    customize_open = show;
    emit panelsChanged();
}

void GameList::toggleCustomize() {
    ShowCustomizePanel(!customize_open);
}

void GameList::closeCustomize() {
    ShowCustomizePanel(false);
}

void GameList::closeDetails() {
    HideGameDetails();
}

void GameList::panelWidthChosen(bool details_panel, int width) {
    auto& setting = details_panel ? UISettings::values.home_details_panel_width
                                  : UISettings::values.home_customize_panel_width;
    setting = static_cast<u32>(std::max(0, width));
    emit panelsChanged();
    emit SaveConfig();
}

void GameList::SetupGameDetails() {
    connect(details, &GameDetailsModel::CloseRequested, this, &GameList::HideGameDetails);
    connect(details, &GameDetailsModel::PlayRequested, this, [this] {
        if (details_index.isValid()) {
            ValidateEntry(details_index);
        }
    });
    connect(details, &GameDetailsModel::ConfigureRequested, this, [this] {
        const GameDetailsInfo& game = details->Game();
        emit OpenPerGameGeneralRequested(game.path.toStdString());
        if (details_index.isValid()) {
            LoadGameDetailsExtras(game.program_id, game.path);
        }
    });
    connect(details, &GameDetailsModel::OpenLocationRequested, this,
            [this] { emit OpenDirectory(QFileInfo(details->Game().path).absolutePath()); });
    connect(details, &GameDetailsModel::PrecompileShadersRequested, this, [this] {
        const GameDetailsInfo& game = details->Game();
        emit PrepareShaderWarmRequested(game.program_id, game.path.toStdString());
        if (details_index.isValid()) {
            LoadGameDetailsExtras(game.program_id, game.path);
        }
    });
    connect(details, &GameDetailsModel::DisabledAddOnsChanged, this,
            [this](const QStringList& disabled) {
                const GameDetailsInfo& game = details->Game();
                ApplyDisabledAddOns(game.program_id, game.path, disabled);
            });
    connect(details, &GameDetailsModel::FavoriteToggled, this,
            [this] { ToggleFavorite({details->Game().path, details->Game().program_id}); });
    connect(details, &GameDetailsModel::MoreRequested, this, [this](const QPoint& pos) {
        const QPersistentModelIndex selected = details_index;
        QTimer::singleShot(0, this, [this, selected, pos] {
            if (!selected.isValid()) {
                return;
            }
            QMenu menu(this);
            FillMenu(menu, "game", selected);
            ExecMenu(menu, pos);
        });
    });
    connect(details, &GameDetailsModel::IconChanged, this, &GameList::UpdateGameIcon);
    connect(details, &GameDetailsModel::HeroChanged, this,
            [this](u64) { emit bannerRefreshRequested(); });
}

QModelIndex GameList::FindGame(const QString& path, std::optional<u64> program_id) const {
    const auto matches = [&](const QString& item_path) {
        return !item_path.isEmpty() &&
               (item_path == path ||
                (!program_id && (path.startsWith(item_path + QLatin1Char('/')) ||
                                 path.startsWith(item_path + QLatin1Char('\\')))));
    };
    QModelIndex favorite_match;
    const std::function<QModelIndex(QStandardItem*, bool)> visit =
        [&](QStandardItem* parent, bool in_favorites) -> QModelIndex {
        for (int row = 0; row < parent->rowCount(); ++row) {
            QStandardItem* child = parent->child(row, 0);
            if (!child) {
                continue;
            }
            const auto type = child->data(GameListItem::TypeRole).value<GameListItemType>();
            if (type == GameListItemType::Game &&
                matches(child->data(GameListItemPath::FullPathRole).toString()) &&
                (!program_id || GameListItemPath::Entry(child->index()).program_id == *program_id)) {
                if (!in_favorites) {
                    return child->index();
                }
                if (!favorite_match.isValid()) {
                    favorite_match = child->index();
                }
            }
            if (const QModelIndex found =
                    visit(child, in_favorites || type == GameListItemType::Favorites);
                found.isValid()) {
                return found;
            }
        }
        return {};
    };
    const QModelIndex found = visit(item_model->invisibleRootItem(), false);
    return found.isValid() ? found : favorite_match;
}

namespace {

bool HasBootableApplicationProgram(const FileSys::VirtualFile& file, Loader::FileType file_type,
                                   u64 launch_program_id, std::size_t launch_program_index,
                                   u64 target_program_id) {
    const auto has_nsp_program = [&](const FileSys::NSP& nsp) {
        if (nsp.GetStatus() != Loader::ResultStatus::Success) {
            return false;
        }
        if (nsp.IsExtractedType()) {
            return nsp.GetExtractedTitleID() == target_program_id &&
                   Loader::IsBootableGameContainer(file, file_type, launch_program_id,
                                                   launch_program_index);
        }
        return nsp.GetProgramTitleID() == target_program_id &&
               nsp.GetProgramStatus() == Loader::ResultStatus::Success &&
               nsp.GetNCA(target_program_id, FileSys::ContentRecordType::Program,
                          FileSys::TitleType::Application) != nullptr;
    };
    if (file_type == Loader::FileType::NSP || file_type == Loader::FileType::NSZ) {
        const FileSys::NSP nsp{file, launch_program_id, launch_program_index};
        return has_nsp_program(nsp);
    }
    if (file_type == Loader::FileType::XCI || file_type == Loader::FileType::XCZ) {
        const FileSys::XCI xci{file, launch_program_id, launch_program_index};
        if (xci.GetStatus() == Loader::ResultStatus::Success) {
            const auto secure_nsp = xci.GetSecurePartitionNSP();
            if (secure_nsp != nullptr && secure_nsp->GetStatus() == Loader::ResultStatus::Success) {
                return has_nsp_program(*secure_nsp);
            }
        }
        if (file_type == Loader::FileType::XCZ) {
            const FileSys::NSP nsp{file, launch_program_id, launch_program_index};
            return has_nsp_program(nsp);
        }
        return false;
    }
    return Loader::IsBootableGameContainer(file, file_type, launch_program_id,
                                           launch_program_index);
}

bool IsBootableCandidate(Core::System& system, const FileSys::VirtualFilesystem& vfs,
                         const QString& candidate_path, u64 program_id) {
    const auto file = Core::GetGameFileFromPath(vfs, candidate_path.toUtf8().constData());
    if (!file) {
        return false;
    }
    u64 launch_program_id = program_id;
    std::size_t launch_program_index = 0;
    if (program_id > static_cast<u64>(Service::AM::AppletProgramId::MaxProgramId)) {
        launch_program_id = FileSys::GetBaseTitleID(program_id);
        launch_program_index = static_cast<std::size_t>(program_id - launch_program_id);
    }
    const auto loader = Loader::GetLoader(system, file, launch_program_id, launch_program_index);
    if (!loader) {
        return false;
    }
    const auto file_type = loader->GetFileType();
    if (file_type == Loader::FileType::Error || file_type == Loader::FileType::Unknown) {
        return false;
    }
    u64 selected_program_id = 0;
    if (loader->ReadProgramId(selected_program_id) != Loader::ResultStatus::Success ||
        selected_program_id != program_id) {
        return false;
    }
    if (file_type == Loader::FileType::NCA) {
        const auto candidate_type = Loader::IdentifyFile(file);
        if (candidate_type != Loader::FileType::NCA) {
            if (!Loader::IsContainerType(candidate_type)) {
                return true;
            }
            return HasBootableApplicationProgram(file, candidate_type, launch_program_id,
                                                 launch_program_index, program_id);
        }
        const FileSys::NCA nca{file};
        if (nca.GetStatus() != Loader::ResultStatus::Success ||
            nca.GetType() != FileSys::NCAContentType::Program) {
            return false;
        }
        auto exefs = nca.GetExeFS();
        if (exefs == nullptr) {
            const auto update_nca = system.GetContentProvider().GetEntry(
                FileSys::GetUpdateTitleID(nca.GetTitleId()), FileSys::ContentRecordType::Program);
            if (update_nca != nullptr) {
                exefs = update_nca->GetExeFS();
            }
        }
        return exefs != nullptr;
    }
    if (Loader::IsContainerType(file_type)) {
        return HasBootableApplicationProgram(file, file_type, launch_program_id,
                                             launch_program_index, program_id);
    }
    return true;
}

}

QString GameList::FindGamePathByProgramId(u64 program_id) const {
    if (program_id == 0) {
        return {};
    }
    const u64 base_program_id = FileSys::GetBaseTitleID(program_id);
    u64 wanted_row_id = program_id;
    const std::function<QString(QStandardItem*)> visit = [&](QStandardItem* parent) -> QString {
        for (int row = 0; row < parent->rowCount(); ++row) {
            QStandardItem* child = parent->child(row, 0);
            if (!child) {
                continue;
            }
            const auto type = child->data(GameListItem::TypeRole).value<GameListItemType>();
            const u64 item_program_id = child->data(GameListItemPath::ProgramIdRole).toULongLong();
            if (type == GameListItemType::Game && item_program_id == wanted_row_id) {
                const QString file_path = child->data(GameListItemPath::FullPathRole).toString();
                const QFileInfo file_info(file_path);
                if (file_info.exists()) {
                    QString candidate_path;
                    if (file_info.isDir()) {
                        const QDir dir{file_path};
                        const QStringList matching_main =
                            dir.entryList({QStringLiteral("main")}, QDir::Files);
                        if (matching_main.size() == 1) {
                            candidate_path = dir.path() + QDir::separator() + matching_main[0];
                        }
                    } else {
                        candidate_path = file_path;
                    }
                    if (!candidate_path.isEmpty() &&
                        IsBootableCandidate(system, vfs, candidate_path, program_id)) {
                        return candidate_path;
                    }
                }
            }
            if (const QString found = visit(child); !found.isEmpty()) {
                return found;
            }
        }
        return {};
    };
    if (QString exact = visit(item_model->invisibleRootItem()); !exact.isEmpty() ||
                                                                base_program_id == program_id) {
        return exact;
    }
    wanted_row_id = base_program_id;
    return visit(item_model->invisibleRootItem());
}

void GameList::ShowGameDetailsForPath(const QString& path) {
    pending_details_path = path;
    RevealPendingGame();
}

void GameList::ExpandParent(const QModelIndex& index) {
    const QModelIndex parent = index.parent();
    if (!parent.isValid() || !IsDirectory(TypeOf(parent))) {
        return;
    }
    const int dir_index = parent.data(GameListDir::GameDirRole).toInt();
    if (dir_index < 0 || dir_index >= UISettings::values.game_dirs.size() ||
        UISettings::values.game_dirs[dir_index].expanded) {
        return;
    }
    UISettings::values.game_dirs[dir_index].expanded = true;
    tree_rows->Rebuild();
}

bool GameList::RevealPendingGame() {
    if (pending_details_path.isEmpty()) {
        return false;
    }
    const QModelIndex index = FindGame(pending_details_path);
    if (!index.isValid()) {
        return false;
    }
    if (game_list_mode == Settings::GameListMode::TreeView) {
        ExpandParent(index);
    }
    if (RowFor(index) < 0) {
        return false;
    }
    current_index = index;
    SyncCurrentRow();
    ShowGameDetails(index);
    return true;
}

void GameList::RememberGame(const QModelIndex& index) {
    if (index.isValid() && TypeOf(index) == GameListItemType::Game) {
        UISettings::values.last_selected_game = GameListItemPath::Entry(index);
    }
}

bool GameList::RestoreSelectedGame(bool show_details) {
    const auto& entry = UISettings::values.last_selected_game;
    if (entry.path.isEmpty()) {
        return false;
    }
    const auto index = FindGame(entry.path, entry.program_id);
    if (!index.isValid()) {
        return false;
    }
    if (game_list_mode == Settings::GameListMode::TreeView) {
        ExpandParent(index);
    }
    if (RowFor(index) < 0) {
        return false;
    }
    current_index = index;
    SyncCurrentRow();
    if (show_details) {
        ShowGameDetails(index);
    }
    return true;
}

void GameList::activate(int row) {
    const QModelIndex index = SourceAt(row);
    if (index.isValid()) {
        ValidateEntry(index);
    }
}

void GameList::clicked(int row, qreal x, qreal y) {
    const QModelIndex index = SourceAt(row);
    if (!index.isValid()) {
        return;
    }
    current_index = index;
    RememberGame(index);
    clicked_global_pos = mapToGlobal(QPointF(x, y).toPoint());
    OnItemClicked(index);
}

void GameList::OnItemClicked(const QModelIndex& index) {
    pending_details_path.clear();
    if (TypeOf(index) != GameListItemType::Game) {
        return;
    }
    if (game_list_mode != Settings::GameListMode::CarouselView) {
        clicked_index = index;
        qApp->installEventFilter(this);
        double_click_timer.start(QApplication::doubleClickInterval());
    }
    ShowGameDetails(index);
}

void GameList::pressedEmpty() {
    clicked_index = QPersistentModelIndex{};
    current_index = QPersistentModelIndex{};
    emit currentRowRequested(-1);
    HideGameDetails();
}

void GameList::setCurrentRow(int row) {
    if (populating) {
        return;
    }
    const QModelIndex index = SourceAt(row);
    if (QPersistentModelIndex(index) == current_index) {
        return;
    }
    current_index = index;
    RememberGame(index);
    if (details_open && index.isValid()) {
        details_timer.start();
    }
}

bool GameList::handleKey(int key, int row) {
    const QModelIndex index = SourceAt(row);
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (index.isValid()) {
            ValidateEntry(index);
            return true;
        }
        break;
    case Qt::Key_Escape:
        if (details_open) {
            HideGameDetails();
            return true;
        }
        break;
    case Qt::Key_Menu:
        if (index.isValid()) {
            ShowGameDetails(index);
            return true;
        }
        break;
    case Qt::Key_Favorites:
    case Qt::Key_Settings:
        if (!index.isValid() || TypeOf(index) != GameListItemType::Game) {
            break;
        }
        if (key == Qt::Key_Favorites) {
            ToggleFavorite(GameListItemPath::Entry(index));
        } else {
            emit OpenPerGameGeneralRequested(
                index.data(GameListItemPath::FullPathRole).toString().toStdString());
        }
        return true;
    default:
        break;
    }
    return false;
}

void GameList::searchAccepted() {
    if (VisibleResults() != 1) {
        return;
    }
    const QString file_path = GetLastFilterResultItem();
    setFilterText({});
    emit GameChosen(file_path);
}

void GameList::requestMode(int mode) {
    static constexpr std::array<Settings::GameListMode, 3> modes{
        Settings::GameListMode::TreeView,
        Settings::GameListMode::GridView,
        Settings::GameListMode::CarouselView,
    };
    if (mode >= 0 && mode < static_cast<int>(modes.size())) {
        emit GameListModeRequested(modes[static_cast<size_t>(mode)]);
    }
}

void GameList::requestIconSize(int size) {
    const int clamped = std::clamp(size, MinIconSize(), MaxIconSize());
    if (clamped != IconSize()) {
        emit GameIconSizeRequested(static_cast<u32>(clamped));
    }
}

void GameList::setFixedIconSize(bool fixed) {
    if (fixed != FixedIconSize()) {
        UISettings::values.fixed_game_icon_size.SetValue(fixed);
        emit GameIconSizeRequested(static_cast<u32>(IconSize()));
        emit SaveConfig();
    }
}

void GameList::toggleShowNames() {
    emit ShowGameNameToggleRequested();
}

void GameList::sortMenu(qreal x, qreal y) {
    const QPoint global = mapToGlobal(QPointF(x, y).toPoint());
    QTimer::singleShot(0, this, [this, global] {
        QMenu menu(this);
        auto* columns = new QActionGroup(&menu);
        const int current = UISettings::values.game_list_sort_column.GetValue();
        for (const GameSortColumn& entry : game_sort_columns) {
            QAction* action =
                menu.addAction(QCoreApplication::translate("GameListSearchField", entry.label));
            action->setCheckable(true);
            action->setChecked(entry.column == current);
            columns->addAction(action);
            const int column = entry.column;
            connect(action, &QAction::triggered, this, [this, column] {
                UISettings::values.game_list_sort_column = static_cast<u8>(column);
                ApplySort();
            });
        }
        menu.addSeparator();
        auto* orders = new QActionGroup(&menu);
        for (const bool descending : {false, true}) {
            QAction* action = menu.addAction(
                descending ? QCoreApplication::translate("GameListSearchField", "Descending")
                           : QCoreApplication::translate("GameListSearchField", "Ascending"));
            action->setCheckable(true);
            action->setChecked(descending == SortDescending());
            orders->addAction(action);
            connect(action, &QAction::triggered, this, [this, descending] {
                UISettings::values.game_list_sort_descending = descending;
                ApplySort();
            });
        }
        ExecMenu(menu, global);
    });
}

void GameList::revealInFileManager(const QString& path) {
    RevealPath(path);
}

void GameList::contextMenu(int row, qreal x, qreal y) {
    const QPersistentModelIndex selected{row >= 0 ? SourceAt(row) : QModelIndex{}};
    const QPoint global = mapToGlobal(QPointF(x, y).toPoint());
    QTimer::singleShot(0, this, [this, selected, global] { PopupContextMenu(selected, global); });
}

void GameList::ExecMenu(QMenu& menu, const QPoint& global_pos) {
    CollapseSeparators(&menu);
    QmlMenu::Exec(&menu, global_pos, this);
}

void GameList::PopupContextMenu(const QPersistentModelIndex& selected, const QPoint& global_pos) {
    QMenu menu(this);
    if (!selected.isValid()) {
        FillMenu(menu, "blank", selected);
        ExecMenu(menu, global_pos);
        return;
    }
    switch (TypeOf(selected)) {
    case GameListItemType::Game:
        FillMenu(menu, "game", selected);
        break;
    case GameListItemType::CustomDir:
    case GameListItemType::SdmcDir:
    case GameListItemType::UserNandDir:
    case GameListItemType::SysNandDir:
        FillMenu(menu, "directory", selected);
        break;
    case GameListItemType::Favorites:
        FillMenu(menu, "favorites", selected);
        break;
    default:
        return;
    }
    ExecMenu(menu, global_pos);
}

void GameList::FillMenu(QMenu& menu, const char* name, const QPersistentModelIndex& selected) {
    const auto type = selected.isValid() ? TypeOf(selected) : GameListItemType::AddDir;
    const bool game = selected.isValid() && type == GameListItemType::Game;
    const u64 program_id =
        game ? selected.data(GameListItemPath::ProgramIdRole).toULongLong() : 0;
    const std::string path =
        game ? selected.data(GameListItemPath::FullPathRole).toString().toStdString()
             : std::string{};
    const bool has_shader_warm = game && ShaderWarmFilesExist(program_id);
    const bool is_nup_dump =
        game && FileSys::Nup::DumpRootFromMain(std::filesystem::path{Common::FS::ToU8String(path)})
                    .has_value();
    const bool is_nup_archive =
        game && !is_nup_dump &&
        QString::fromStdString(path).endsWith(QStringLiteral(".nup"), Qt::CaseInsensitive);
    const auto lower_path = QString::fromStdString(path).toLower();
    const bool can_dump_exefs =
        is_nup_dump || is_nup_archive || lower_path.endsWith(QStringLiteral(".nsp")) ||
        lower_path.endsWith(QStringLiteral(".nsz")) || lower_path.endsWith(QStringLiteral(".xci")) ||
        lower_path.endsWith(QStringLiteral(".xcz")) || lower_path.endsWith(QStringLiteral(".nca")) ||
        lower_path.endsWith(QStringLiteral(".nx"));
#ifdef EGLANTINE_NX_TOOLS
    const bool can_convert_nx = game && NxTools::CanConvert(path);
    const bool is_nx_archive = game && NxTools::IsNxArchive(path);
#else
    const bool can_convert_nx = false;
    const bool is_nx_archive = false;
#endif
#if defined(__APPLE__)
    const bool shortcuts = false;
#else
    const bool shortcuts = true;
#endif
    const bool directory = selected.isValid() && IsDirectory(type);
    const int dir_index = directory ? selected.data(GameListDir::GameDirRole).toInt() : -1;
    const bool dir_known = dir_index >= 0 && dir_index < UISettings::values.game_dirs.size();

    const auto holds = [&](GameMenuCondition condition) {
        switch (condition) {
        case GameMenuCondition::Always:
            return true;
        case GameMenuCondition::ProgramId:
            return program_id != 0;
        case GameMenuCondition::Favorite:
            return UISettings::values.favorite_games.contains(GameListItemPath::Entry(selected));
        case GameMenuCondition::ShaderWarm:
            return has_shader_warm;
        case GameMenuCondition::Nup:
            return is_nup_archive || is_nup_dump;
        case GameMenuCondition::NupIdle:
            return !nup_conversion_running;
        case GameMenuCondition::NupArchive:
            return is_nup_archive;
        case GameMenuCondition::ExefsDump:
            return can_dump_exefs;
        case GameMenuCondition::NxArchive:
            return is_nx_archive;
        case GameMenuCondition::NxIdle:
            return !nx_tool_running;
        case GameMenuCondition::NupDumpNxConvert:
            return is_nup_dump && can_convert_nx;
        case GameMenuCondition::NupDump:
            return is_nup_dump;
        case GameMenuCondition::NxConvert:
            return can_convert_nx;
        case GameMenuCondition::Shortcuts:
            return shortcuts;
        case GameMenuCondition::GamePreset:
            return game && Settings::FindGamePreset(program_id) != nullptr;
        case GameMenuCondition::NotTree:
            return game_list_mode != Settings::GameListMode::TreeView;
        case GameMenuCondition::CanMoveUp:
            return directory && selected.row() > 1;
        case GameMenuCondition::CanMoveDown:
            return directory && selected.row() < item_model->rowCount() - 2;
        case GameMenuCondition::CustomDir:
            return selected.isValid() && type == GameListItemType::CustomDir;
        case GameMenuCondition::DeepScan:
            return dir_known && UISettings::values.game_dirs[dir_index].deep_scan;
        }
        return false;
    };

    const std::function<void(QMenu*, int, MenuIcons::Glyph)> build =
        [&](QMenu* target, int parent, MenuIcons::Glyph inherited) {
            for (size_t i = 0; i < game_menu_entries.size(); ++i) {
                const GameMenuEntry& entry = game_menu_entries[i];
                if (entry.parent != parent || std::string_view{entry.menu} != name) {
                    continue;
                }
                if (entry.kind == GameMenuKind::Separator) {
                    target->addSeparator();
                    continue;
                }
                if (!holds(entry.when)) {
                    continue;
                }
                const bool alternate = entry.alt_when != GameMenuCondition::Always &&
                                       holds(entry.alt_when);
                MenuIcons::Glyph glyph = alternate && entry.alt_glyph != MenuIcons::Glyph::None
                                             ? entry.alt_glyph
                                             : entry.glyph;
                if (glyph == MenuIcons::Glyph::None) {
                    glyph = inherited;
                }
                const QString text = QCoreApplication::translate(
                    "GameList", alternate && entry.alt_text ? entry.alt_text : entry.text);
                if (entry.kind == GameMenuKind::Menu) {
                    if (!holds(entry.inline_unless)) {
                        build(target, static_cast<int>(i), glyph);
                        continue;
                    }
                    QMenu* sub = target->addMenu(MenuIcons::Make(glyph), text);
                    sub->setEnabled(holds(entry.enabled_if));
                    build(sub, static_cast<int>(i), MenuIcons::Glyph::None);
                    if (sub->actions().isEmpty()) {
                        target->removeAction(sub->menuAction());
                    }
                    continue;
                }
                QAction* action = target->addAction(MenuIcons::Make(glyph), text);
                action->setEnabled(holds(entry.enabled_if));
                if (entry.checked_if != GameMenuCondition::Always) {
                    action->setCheckable(true);
                    action->setChecked(holds(entry.checked_if));
                }
                if (entry.tooltip) {
                    action->setToolTip(QCoreApplication::translate("GameList", entry.tooltip));
                    target->setToolTipsVisible(true);
                }
                const int command = static_cast<int>(entry.command);
                connect(action, &QAction::triggered, this,
                        [this, command, selected] { RunCommand(command, selected); });
            }
        };
    build(&menu, -1, MenuIcons::Glyph::None);
}

void GameList::RunCommand(int command, const QPersistentModelIndex& selected) {
    const bool game = selected.isValid() && TypeOf(selected) == GameListItemType::Game;
    const u64 program_id =
        game ? selected.data(GameListItemPath::ProgramIdRole).toULongLong() : 0;
    const std::string path =
        game ? selected.data(GameListItemPath::FullPathRole).toString().toStdString()
             : std::string{};
    const int dir_index = selected.isValid() && IsDirectory(TypeOf(selected))
                              ? selected.data(GameListDir::GameDirRole).toInt()
                              : -1;
    const bool dir_known = dir_index >= 0 && dir_index < UISettings::values.game_dirs.size();
    using Remove = QtCommon::Game::GameListRemoveTarget;
    using Entry = QtCommon::Game::InstalledEntryType;
    switch (static_cast<GameMenuCommand>(command)) {
    case GameMenuCommand::None:
        break;
    case GameMenuCommand::Favorite:
        ToggleFavorite(GameListItemPath::Entry(selected));
        break;
    case GameMenuCommand::Boot:
        RememberGame(selected);
        emit BootGame(QString::fromStdString(path), StartGameType::Normal);
        break;
    case GameMenuCommand::BootGlobal:
        RememberGame(selected);
        emit BootGame(QString::fromStdString(path), StartGameType::Global);
        break;
    case GameMenuCommand::OpenSave:
        emit OpenFolderRequested(program_id, GameListOpenTarget::SaveData, path);
        break;
    case GameMenuCommand::OpenMod:
        emit OpenFolderRequested(program_id, GameListOpenTarget::ModData, path);
        break;
    case GameMenuCommand::OpenPipelineCache:
        emit OpenTransferableShaderCacheRequested(program_id);
        break;
    case GameMenuCommand::PrepareShaders:
        emit PrepareShaderWarmRequested(program_id, path);
        break;
    case GameMenuCommand::RemoveUpdate:
        emit RemoveInstalledEntryRequested(program_id, Entry::Update);
        break;
    case GameMenuCommand::RemoveDlc:
        emit RemoveInstalledEntryRequested(program_id, Entry::AddOnContent);
        break;
    case GameMenuCommand::RemoveCustomConfig:
        emit RemoveFileRequested(program_id, Remove::CustomConfiguration, path);
        break;
    case GameMenuCommand::RemoveCacheStorage:
        emit RemoveFileRequested(program_id, Remove::CacheStorage, path);
        break;
    case GameMenuCommand::RemoveVkCache:
        emit RemoveFileRequested(program_id, Remove::VkShaderCache, path);
        break;
    case GameMenuCommand::RemoveAllCaches:
        emit RemoveFileRequested(program_id, Remove::AllShaderCache, path);
        break;
    case GameMenuCommand::RemoveShaderWarm:
        emit DeleteShaderWarmRequested(program_id);
        break;
    case GameMenuCommand::RemoveAllContent:
        emit RemoveInstalledEntryRequested(program_id, Entry::Game);
        break;
    case GameMenuCommand::SetPlayTime:
        emit SetPlayTimeRequested(program_id);
        break;
    case GameMenuCommand::RemovePlayTime:
        emit RemovePlayTimeRequested(program_id);
        break;
    case GameMenuCommand::ExtractMusic:
        emit ExtractMusicRequested(path);
        break;
    case GameMenuCommand::ExtractNup:
        emit ExtractNupRequested(path);
        break;
    case GameMenuCommand::DumpRomfs:
        emit DumpRomFSRequested(program_id, path, DumpRomFSTarget::Normal);
        break;
    case GameMenuCommand::DumpRomfsSdmc:
        emit DumpRomFSRequested(program_id, path, DumpRomFSTarget::SDMC);
        break;
    case GameMenuCommand::DumpExefs:
        emit DumpExeFSRequested(program_id, path);
        break;
    case GameMenuCommand::ExtractNx:
        emit ExtractNxRequested(path);
        break;
    case GameMenuCommand::Verify:
        emit VerifyIntegrityRequested(path);
        break;
    case GameMenuCommand::CopyTid:
        emit CopyTIDRequested(program_id);
        break;
    case GameMenuCommand::ConvertNup:
        emit ConvertToNupRequested(path);
        break;
    case GameMenuCommand::ConvertNx:
        emit ConvertToNxRequested(path);
        break;
    case GameMenuCommand::AddToNx:
        emit AddToNxRequested(path);
        break;
    case GameMenuCommand::RemoveFromNx:
        emit RemoveFromNxRequested(path);
        break;
    case GameMenuCommand::EditNxMetadata:
        emit EditNxMetadataRequested(path);
        break;
    case GameMenuCommand::ShortcutDesktop:
        emit CreateShortcut(program_id, path, QtCommon::Game::ShortcutTarget::Desktop);
        break;
    case GameMenuCommand::ShortcutApplications:
        emit CreateShortcut(program_id, path, QtCommon::Game::ShortcutTarget::Applications);
        break;
    case GameMenuCommand::EditNup:
        emit EditNupMetadataRequested(path);
        break;
    case GameMenuCommand::Configure:
        emit OpenPerGameGeneralRequested(path);
        break;
    case GameMenuCommand::ResetRecommended:
        emit ResetRecommendedSettingsPromptRequested(program_id);
        break;
    case GameMenuCommand::AddDirectory:
        emit AddDirectory();
        break;
    case GameMenuCommand::Customize:
        ShowCustomizePanel(true);
        break;
    case GameMenuCommand::MoveUp:
        MoveDirectory(selected, -1);
        break;
    case GameMenuCommand::MoveDown:
        MoveDirectory(selected, 1);
        break;
    case GameMenuCommand::OpenDirectory:
        if (dir_known) {
            emit OpenDirectory(
                QString::fromStdString(UISettings::values.game_dirs[dir_index].path));
        }
        break;
    case GameMenuCommand::DeepScan:
        if (dir_known) {
            auto& game_dir = UISettings::values.game_dirs[dir_index];
            game_dir.deep_scan = !game_dir.deep_scan;
            PopulateAsync(UISettings::values.game_dirs);
        }
        break;
    case GameMenuCommand::RemoveDirectory:
        if (dir_known) {
            UISettings::values.game_dirs.removeAt(dir_index);
            PopulateAsync(UISettings::values.game_dirs);
        }
        break;
    case GameMenuCommand::ClearFavorites:
        UISettings::values.favorited_ids.clear();
        UISettings::values.favorite_games.clear();
        details->SetFavorite(false);
        if (QStandardItem* favorites = item_model->invisibleRootItem()->child(0)) {
            favorites->removeRows(0, favorites->rowCount());
        }
        tree_rows->Rebuild();
        flat_rows->Refresh();
        emit SaveConfig();
        break;
    }
}

void GameList::MoveDirectory(const QPersistentModelIndex& selected, int delta) {
    if (!selected.isValid()) {
        return;
    }
    const int row = selected.row();
    const int other_row = row + delta;
    if (other_row < 1 || other_row > item_model->rowCount() - 2) {
        return;
    }
    const QModelIndex other = item_model->index(other_row, 0);
    const int game_dir_index = selected.data(GameListDir::GameDirRole).toInt();
    const int other_index = other.data(GameListDir::GameDirRole).toInt();
    const int count = static_cast<int>(UISettings::values.game_dirs.size());
    if (game_dir_index < 0 || game_dir_index >= count || other_index < 0 ||
        other_index >= count) {
        return;
    }
    std::swap(UISettings::values.game_dirs[game_dir_index],
              UISettings::values.game_dirs[other_index]);
    item_model->setData(selected, QVariant(other_index), GameListDir::GameDirRole);
    item_model->setData(other, QVariant(game_dir_index), GameListDir::GameDirRole);
    const QList<QStandardItem*> items = item_model->takeRow(row);
    item_model->invisibleRootItem()->insertRow(other_row, items);
}

void GameList::ToggleFavorite(const UISettings::GameEntry& entry) {
    item_model->ToggleFavorite(entry);
    const bool favorite = UISettings::values.favorite_games.contains(entry);
    if (UISettings::GameEntry{details->Game().path, details->Game().program_id} == entry) {
        details->SetFavorite(favorite);
    }
    if (favorite) {
        ApplySort();
    }
    tree_rows->Rebuild();
    tree_rows->Refresh();
    flat_rows->Refresh();
}

void GameList::ShowGameDetails(const QModelIndex& index) {
    const QModelIndex selected = index.sibling(index.row(), 0);
    if (TypeOf(selected) != GameListItemType::Game) {
        return;
    }
    const GameDetailsInfo info = MakeDetailsInfo(selected);
    details_index = selected;
    details->SetGame(info);
    LoadGameDetailsExtras(info.program_id, info.path);
    if (customize_open) {
        ShowCustomizePanel(false);
    }
    if (!details_open) {
        details_open = true;
        emit panelsChanged();
    }
}

void GameList::HideGameDetails() {
    pending_details_path.clear();
    details_index = QPersistentModelIndex{};
    details_timer.stop();
    if (details_open) {
        details_open = false;
        emit panelsChanged();
    }
}

void GameList::UpdateGameIcon(u64 program_id) {
    const u32 size = UISettings::MaxGameIconSize;
    QPixmap custom;
    if (QtCommon::GameArt::HasIcon(program_id)) {
        custom.load(QtCommon::GameArt::IconPath(program_id));
        if (!custom.isNull()) {
            custom = custom.scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
    }

    const std::function<void(QStandardItem*)> visit = [&](QStandardItem* parent) {
        for (int row = 0; row < parent->rowCount(); ++row) {
            QStandardItem* child = parent->child(row, 0);
            if (!child) {
                continue;
            }
            if (child->type() == static_cast<int>(GameListItemType::Game) &&
                child->data(GameListItemPath::ProgramIdRole).toULongLong() == program_id) {
                child->setData(custom.isNull() ? child->data(GameListItemPath::OriginalIconRole)
                                               : QVariant(custom),
                               Qt::DecorationRole);
            }
            visit(child);
        }
    };
    visit(item_model->invisibleRootItem());

    if (details_index.isValid() && details->Game().program_id == program_id) {
        QPixmap icon;
        if (QtCommon::GameArt::HasIcon(program_id)) {
            icon.load(QtCommon::GameArt::IconPath(program_id));
        }
        if (icon.isNull()) {
            icon = details_index.data(Qt::DecorationRole).value<QPixmap>();
        }
        details->SetIcon(icon);
    }
}

void GameList::ApplyThemeBackgroundColor(const QColor& color) {
    if (HomeBackground::KindFromInt(UISettings::values.home_background_kind.GetValue()) !=
            HomeBackground::Kind::Solid ||
        background->Color() == color) {
        return;
    }

    UISettings::values.home_background_color = color.name().toStdString();
    background->SetSolid(color);
    customize->SyncFromSettings();
    Touch();
    emit SaveConfig();
}

GameDetailsInfo GameList::MakeDetailsInfo(const QModelIndex& selected, bool with_icon) const {
    const auto column_text = [&](int column) {
        return selected.sibling(selected.row(), column).data(Qt::DisplayRole).toString().trimmed();
    };

    GameDetailsInfo info;
    info.path = selected.data(GameListItemPath::FullPathRole).toString();
    info.program_id = selected.data(GameListItemPath::ProgramIdRole).toULongLong();
    info.title = selected.data(GameListItemPath::TitleRole).toString().trimmed();
    if (info.title.isEmpty()) {
        info.title = QFileInfo(info.path).completeBaseName();
    }
    info.developer = selected.data(GameListItemPath::DeveloperRole).toString().trimmed();
    info.version = selected.data(GameListItemPath::VersionRole).toString();
    info.file_type = column_text(GameListModel::COLUMN_FILE_TYPE);
    info.size = column_text(GameListModel::COLUMN_SIZE);
    info.play_time = column_text(GameListModel::COLUMN_PLAY_TIME);
    info.favorite = UISettings::values.favorite_games.contains(GameListItemPath::Entry(selected));
    info.switch2 = selected.data(GameListItemPath::Switch2Role).toBool();
    if (!with_icon) {
        return info;
    }
    if (QtCommon::GameArt::HasIcon(info.program_id)) {
        info.icon.load(QtCommon::GameArt::IconPath(info.program_id));
    }
    if (info.icon.isNull()) {
        info.icon = selected.data(Qt::DecorationRole).value<QPixmap>();
    }
    return info;
}

void GameList::LoadGameDetailsExtras(u64 program_id, const QString& path) {
    if (program_id == 0) {
        const GameDetailsExtras empty{.program_id = program_id, .path = path};
        details->SetExtras(empty);
        return;
    }

    std::vector<std::string> disabled;
    if (const auto it = Settings::values.disabled_addons.find(program_id);
        it != Settings::values.disabled_addons.end()) {
        disabled = it->second;
    }

    details_pool->start([guard = QPointer<GameList>(this), vfs_ = vfs, &system_ = system,
                         program_id, path, disabled = std::move(disabled)] {
        GameDetailsExtras extras{.program_id = program_id, .path = path};

        FileSys::VirtualFile update_raw;
        std::vector<std::pair<u64, u32>> packed_add_ons;
        const auto file = Core::GetGameFileFromPath(vfs_, path.toStdString());
        const auto loader = file ? Loader::GetLoader(system_, file) : nullptr;
        if (loader) {
            loader->ReadUpdateRaw(update_raw);
            loader->ReadAddOnContent(packed_add_ons);
        }
        const auto content = Loader::AppLoader_NX::ContentForGame(
            system_.GetContentProviderUnion(), loader.get());
        const FileSys::PatchManager patch_manager{program_id, system_.GetFileSystemController(),
                                                  content};
        bool has_enabled_update = false;
        for (const auto& patch : patch_manager.GetPatches(update_raw, packed_add_ons)) {
            GameAddOn add_on;
            add_on.name = QString::fromStdString(patch.name);
            add_on.version = QString::fromStdString(patch.version);
            add_on.is_update = patch.type == FileSys::PatchType::Update;
            const bool external_update = add_on.is_update &&
                                         patch.source == FileSys::PatchSource::External &&
                                         patch.numeric_version != 0;
            add_on.key = external_update
                             ? QStringLiteral("Update@%1").arg(patch.numeric_version)
                             : add_on.name;
            add_on.enabled = std::find(disabled.begin(), disabled.end(),
                                       add_on.key.toStdString()) == disabled.end();
            if (add_on.is_update && add_on.enabled) {
                add_on.enabled = !has_enabled_update;
                has_enabled_update = true;
            }
            extras.add_ons.push_back(std::move(add_on));
        }

        std::error_code ec;
        const auto cache_dir = Common::FS::GetEdenPath(Common::FS::EdenPath::ShaderDir) /
                               fmt::format("{:016x}", program_id);
        for (auto it = std::filesystem::recursive_directory_iterator(cache_dir, ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (it->is_regular_file(ec)) {
                const auto size = it->file_size(ec);
                if (!ec) {
                    extras.pipeline_cache_bytes += size;
                }
            }
        }
        extras.shaders_precompiled = ShaderWarmFilesExist(program_id);
        extras.custom_config = Common::FS::Exists(
            Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir) / "custom" /
            fmt::format("{:016X}.ini", program_id));

        QMetaObject::invokeMethod(qApp, [guard, extras = std::move(extras)] {
            if (guard) {
                guard->details->SetExtras(extras);
            }
        });
    });
}

void GameList::ApplyDisabledAddOns(u64 program_id, const QString& path,
                                   const QStringList& disabled) {
    if (program_id == 0) {
        return;
    }
    std::vector<std::string> list;
    for (const QString& key : disabled) {
        list.push_back(key.toStdString());
    }
    Settings::values.disabled_addons[program_id] = std::move(list);
    Common::FS::RemoveFile(Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) /
                           "game_list" / fmt::format("{:016X}.pv.txt", program_id));
    emit SaveConfig();
    RefreshAddOnsRow(program_id, path);
}

void GameList::RefreshAddOnsRow(u64 program_id, const QString& path) {
    details_pool->start([guard = QPointer<GameList>(this), vfs_ = vfs, &system_ = system,
                         program_id, path] {
        const auto file = Core::GetGameFileFromPath(vfs_, path.toStdString());
        const auto loader = file ? Loader::GetLoader(system_, file) : nullptr;
        if (!loader) {
            return;
        }
        const auto content = Loader::AppLoader_NX::ContentForGame(
            system_.GetContentProviderUnion(), loader.get());
        const FileSys::PatchManager patch_manager{program_id, system_.GetFileSystemController(),
                                                  content};
        GameListPatchInfo info = ReadGameListPatchInfo(*loader, patch_manager);
        QMetaObject::invokeMethod(qApp, [guard, program_id, path, info = std::move(info)] {
            if (!guard) {
                return;
            }
            static const QRegularExpression update_regex{
                QStringLiteral(R"(^Update \(([0-9\.]+)\))")};
            QString tooltip_version = tr("Version: 1.0.0");
            for (const QString& line : info.add_ons.split(QLatin1Char('\n'))) {
                if (const auto match = update_regex.match(line); match.hasMatch()) {
                    tooltip_version = tr("Version: %1").arg(match.captured(1));
                    break;
                }
            }
            const std::function<void(QStandardItem*)> visit = [&](QStandardItem* parent) {
                for (int row = 0; row < parent->rowCount(); ++row) {
                    QStandardItem* child = parent->child(row, 0);
                    if (!child) {
                        continue;
                    }
                    if (child->type() == static_cast<int>(GameListItemType::Game) &&
                        child->data(GameListItemPath::ProgramIdRole).toULongLong() == program_id &&
                        child->data(GameListItemPath::FullPathRole).toString() == path) {
                        child->setData(info.version, GameListItemPath::VersionRole);
                        const QString tooltip = child->data(Qt::ToolTipRole).toString();
                        child->setData(QStringLiteral("%1\n%2").arg(
                                           tooltip.section(QLatin1Char('\n'), 0, 0),
                                           tooltip_version),
                                       Qt::ToolTipRole);
                        if (QStandardItem* add_ons =
                                parent->child(row, GameListModel::COLUMN_ADD_ONS)) {
                            add_ons->setText(info.add_ons);
                        }
                    }
                    visit(child);
                }
            };
            visit(guard->item_model->invisibleRootItem());
        });
    });
}

void GameList::SetHomeBackground(const QString& path) {
    if (!background->SetSource(path)) {
        QmlMessageBox::warning(this, tr("Home Screen"),
                               HomeBackground::IsVideo(path)
                                   ? tr("Video backgrounds need a build with QtMultimedia.")
                                   : tr("\"%1\" could not be loaded as a background.")
                                         .arg(QFileInfo(path).fileName()));
        return;
    }

    UISettings::values.home_background.SetValue(path.toStdString());
    if (!path.isEmpty()) {
        constexpr qsizetype MaxRecentBackgrounds = 8;
        auto& recents = UISettings::values.recent_home_backgrounds;
        recents.removeAll(path);
        recents.prepend(path);
        while (recents.size() > MaxRecentBackgrounds) {
            recents.removeLast();
        }
    }

    customize->SyncFromSettings();
    Touch();
    emit SaveConfig();
}

void GameList::RemoveRecentBackground(const QString& path) {
    UISettings::values.recent_home_backgrounds.removeAll(path);
    customize->SyncFromSettings();
    emit SaveConfig();
}

void GameList::ValidateEntry(const QModelIndex& item) {
    const auto selected = item.sibling(item.row(), 0);

    switch (selected.data(GameListItem::TypeRole).value<GameListItemType>()) {
    case GameListItemType::Game: {
        const QString file_path = selected.data(GameListItemPath::FullPathRole).toString();
        if (file_path.isEmpty())
            return;
        const QFileInfo file_info(file_path);
        if (!file_info.exists())
            return;

        RememberGame(selected);
        if (file_info.isDir()) {
            const QDir dir{file_path};
            const QStringList matching_main = dir.entryList({QStringLiteral("main")}, QDir::Files);
            if (matching_main.size() == 1) {
                emit GameChosen(dir.path() + QDir::separator() + matching_main[0]);
            }
            return;
        }

        const auto title_id = selected.data(GameListItemPath::ProgramIdRole).toULongLong();

        setFilterText({});
        emit GameChosen(file_path, title_id);
        break;
    }
    case GameListItemType::AddDir:
        emit AddDirectory();
        break;
    default:
        break;
    }
}

void GameList::OnPopulatingCompleted(const QStringList& watch_list) {
    emit ShowList(!item_model->IsEmpty());

    auto* watcher = item_model->GetWatcher();
    auto current_watch_list = watcher->directories();

    constexpr qsizetype LIMIT_WATCH_DIRECTORIES = 5000;
    constexpr int SLICE_SIZE = 25;

    QStringList to_remove, to_add;
    const QSet<QString> new_paths(watch_list.cbegin(), watch_list.cend());
    const QSet<QString> old_paths(current_watch_list.cbegin(), current_watch_list.cend());

    const auto slice = [&](const QStringList& list,
                           std::function<void(const QStringList&)> callback) {
        const int len = (std::min)(list.size(), LIMIT_WATCH_DIRECTORIES);
        for (int i = 0; i < len; i += SLICE_SIZE) {
            auto chunk = list.mid(i, SLICE_SIZE);
            if (!chunk.isEmpty()) {
                callback(chunk);
            }
        }
    };

    for (const auto& path : std::as_const(current_watch_list)) {
        if (!new_paths.contains(path)) {
            to_remove.emplaceBack(path);
        }
    }

    slice(to_remove, [watcher](const QStringList& chunk) { watcher->removePaths(chunk); });

    for (const auto& path : std::as_const(watch_list)) {
        if (!old_paths.contains(path)) {
            to_add.emplaceBack(path);
        }
    }

    slice(to_add, [watcher](const QStringList& chunk) { watcher->addPaths(chunk); });

    ApplySort();
    tree_rows->SetPopulating(false);
    flat_rows->SetPopulating(false);
    populating = false;
    emit populatingChanged();

    const bool show_details =
        details_open || (initial_scan && game_list_mode != Settings::GameListMode::CarouselView);
    initial_scan = false;
    if (RevealPendingGame()) {
        pending_details_path.clear();
    } else if (!RestoreSelectedGame(show_details) && details_open && !details_index.isValid()) {
        HideGameDetails();
    }

    emit resultsChanged();
    if (TotalResults() > 0) {
        SetFilterFocus();
    }

    emit PopulatingCompleted();
}

void GameList::RefreshGameDirectory() {
    item_model->RefreshGameDirectory();
}

void GameList::RefreshExternalContent() {
    item_model->RefreshExternalContent();
}

void GameList::UpdateIconSizes() {
    customize->SyncFromSettings();
    Touch();
}

bool GameList::eventFilter(QObject* obj, QEvent* event) {
    if (double_click_timer.isActive() && (event->type() == QEvent::MouseButtonPress ||
                                          event->type() == QEvent::MouseButtonDblClick)) {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        const auto* widget = qobject_cast<QWidget*>(obj);
        if (widget && mouse->button() == Qt::LeftButton) {
            const bool same_click = widget->window() == window() &&
                                    (mouse->globalPosition().toPoint() - clicked_global_pos)
                                            .manhattanLength() <=
                                        QApplication::styleHints()->mouseDoubleClickDistance();
            const QPersistentModelIndex index = clicked_index;
            double_click_timer.stop();
            qApp->removeEventFilter(this);
            clicked_index = QPersistentModelIndex{};
            if (same_click && index.isValid()) {
                ValidateEntry(index);
                return true;
            }
        }
    }
    return QQuickWidget::eventFilter(obj, event);
}

void GameList::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        item_model->RetranslateUI();
        engine()->retranslate();
        details->Retranslate();
        customize->SyncFromSettings();
        Touch();
        emit sortChanged();
        emit controllerHintsChanged();
    } else if (event->type() == QEvent::PaletteChange) {
        theme->Update(palette());
        setClearColor(palette().color(QPalette::Window));
        Touch();
    }
    QQuickWidget::changeEvent(event);
}

void GameList::dragEnterEvent(QDragEnterEvent* event) {
    drag_forwarded = false;
    QQuickWidget::dragEnterEvent(event);
}

void GameList::dragMoveEvent(QDragMoveEvent* event) {
    QQuickWidget::dragMoveEvent(event);
    drag_forwarded = !event->isAccepted() && main_window;
    if (drag_forwarded) {
        QCoreApplication::sendEvent(main_window, event);
    }
}

void GameList::dragLeaveEvent(QDragLeaveEvent* event) {
    drag_forwarded = false;
    QQuickWidget::dragLeaveEvent(event);
}

void GameList::dropEvent(QDropEvent* event) {
    if (drag_forwarded && main_window) {
        drag_forwarded = false;
        QCoreApplication::sendEvent(main_window, event);
        return;
    }
    QQuickWidget::dropEvent(event);
}

GameListPlaceholder::GameListPlaceholder(MainWindow* parent)
    : QQuickWidget{parent}, theme{new SettingsTheme{this}} {
    setObjectName(QStringLiteral("gameListPlaceholder"));
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider{this});
    theme->Update(palette());
    setClearColor(palette().color(QPalette::Window));
    rootContext()->setContextProperty(QStringLiteral("theme"), theme);
    rootContext()->setContextProperty(QStringLiteral("placeholder"), this);
    setSource(QUrl{QStringLiteral("qrc:/qml/GameListPlaceholder.qml")});
}

GameListPlaceholder::~GameListPlaceholder() = default;

void GameListPlaceholder::requestAddDirectory() {
    emit AddDirectory();
}

void GameListPlaceholder::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        engine()->retranslate();
    } else if (event->type() == QEvent::PaletteChange) {
        theme->Update(palette());
        setClearColor(palette().color(QPalette::Window));
    }
    QQuickWidget::changeEvent(event);
}
