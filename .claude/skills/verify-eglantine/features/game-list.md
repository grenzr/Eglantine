# Game list

## Sub-features

- Switch between **Tree View**, **Grid View**, and **Carousel View**.
- Configure game directories and optional deep scanning.
- Filter and search games from the search field.
- Show or hide game names on grid and carousel views.
- Change game icon size, favorites, and home-screen background options.
- Open a game's context menu for properties, folders, saves, and removal
  actions.

## How to get to it (user POV)

Start Eglantine with at least one configured game directory. Use **View > Game
List Mode > Tree View**, **Grid View**, or **Carousel View**. The game list
loads entries from the directories in the configuration file. Right-click a
game for **Properties** or open **Emulation > Configure Current Game...**.

## Driving it with qt-ui-tests

The main window menu actions are named `action_Tree_View`, `action_Grid_View`,
and `action_Carousel_View` in `src/yuzu/main_window.lisp`. Their handlers are
`MainWindow::SetTreeView`, `SetGridView`, and `SetCarouselView`, which call
`MainWindow::SetGameListMode` and update
`UISettings::values.game_list_mode`.

`GameList` is a `QQuickWidget` that loads `qrc:/qml/GameLibrary.qml`. Its
parts are QML items, not widgets: look them up with
`gameList->rootObject()->findChild<QQuickItem*>(name)`, not with
`QWidget::findChild`. Object names: `gameLibraryRoot`, `gameTree`, `gameGrid`,
`gameCarousel`, `carouselPrevious`, `carouselNext`, grid cards `GameCard`, the
search box `gameListSearch`, the sort button `gameListSort`, the customize
button `customizeHome`, the side panels `gameDetailsPanel` and
`homeCustomizePanel`, the details buttons `gameDetailsPlay`,
`gameDetailsClose` and the technical toggle `gameTechnicalDetails`, the
customize close button `customizeClose`, color swatches `colorSwatch` and the
background drop zone `backgroundDropZone`. The carousel's accessible names are
`Games`, `Previous game` and `Next game`. The empty-library placeholder is a
separate `QQuickWidget` named `gameListPlaceholder` loading
`GameListPlaceholder.qml`.

The rows the views draw come from `GameRowsModel`
(`src/yuzu/game/game_rows_model.h`), exposed to QML as `library.treeRows` and
`library.flatRows`. Context menu entries and the tree columns are Lisp tables
in `src/yuzu/game/game_list.lisp`; menus open through `QmlMenu::Exec`.

`game-library-ui-tests` (`src/yuzu/tests/game_library_ui.cpp`) drives
`GameRowsModel` over a synthetic `QStandardItemModel` and loads the populated
tree, grid, carousel and placeholder QML. The rendered view test checks
keyboard activation, accessible names and selection, focus outlines, and card
colors against black and white backgrounds for each registered preset. Set
`EGLANTINE_UI_EVIDENCE_DIR` to save captures. It needs no `MainWindow`, worker
or game files; native screen readers and arbitrary desktop palettes still need
separate checks.

Game directory data is stored in `qt-config.ini` under the `[Paths]` group as
`gamedirs` entries with `path`, `deep_scan`, and `expanded` keys. The game list
mode and icon sizes are stored under the `[UIGameList]` group, for example
`game_list_mode`, `grid_icon_size`, `carousel_icon_size`,
`carousel_side_count`, `carousel_banner_background`, `cache_game_list`,
`favorites_expanded`, `game_list_sort_column` and
`game_list_sort_descending`.

A full journey through menu actions still needs the smallest `MainWindow` or
`GameList` fixture with temporary game directories and an isolated
`$XDG_CONFIG_HOME/eglantine/qt-config.ini`. Trigger the menu action with
`QAction::trigger()`, assert `GameList::mode` and
`UISettings::values.game_list_mode`, and grab the window. Keep game data
synthetic and small.

## Gotchas

- Starting the full Qt app writes game-list cache files and `qt-config.ini`;
  always set `HOME`, `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, and `XDG_CACHE_HOME`
  to temporary directories and use a bounded launch.
- The game list populates asynchronously through a worker. Wait for
  `GameList::PopulatingCompleted` or a visible item instead of sleeping.
- An empty game directory list is valid, but it does not prove game-specific
  actions. Use a tiny synthetic fixture or a temporary directory with a minimal
  recognizable game file when the journey needs entries.
- `MainWindow` constructs the Qt Vulkan device list and frontend services; the
  offscreen platform may log warnings that are not test failures.
- Do not point verification at the user's real game folders or library cache.
