// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2015 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <optional>
#include <string>

#include <QPersistentModelIndex>
#include <QPoint>
#include <QQuickWidget>
#include <QStandardItemModel>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVector>

#include "common/common_types.h"
#include "core/core.h"
#include "frontend_common/play_time_manager.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/game_list/model.h"
#include "qt_common/util/game.h"

class ControllerNavigation;
class FlatGameList;
class GameDetailsModel;
class GameRowsModel;
class HomeBackground;
class HomeCustomizeModel;
class MainWindow;
class QMenu;
class QThreadPool;
class SettingsTheme;
struct GameDetailsInfo;
enum class StartGameType;

namespace Core {
class System;
}

namespace FileSys {
class ManualContentProvider;
class VfsFilesystem;
}

enum class GameListOpenTarget {
    SaveData,
    ModData,
};

enum class DumpRomFSTarget {
    Normal,
    SDMC,
};

class GameList : public QQuickWidget {
    Q_OBJECT

    Q_PROPERTY(QObject* treeRows READ TreeRows CONSTANT)
    Q_PROPERTY(QObject* flatRows READ FlatRows CONSTANT)
    Q_PROPERTY(QObject* background READ Background CONSTANT)
    Q_PROPERTY(QObject* details READ Details CONSTANT)
    Q_PROPERTY(QObject* customize READ Customize CONSTANT)
    Q_PROPERTY(int mode READ Mode NOTIFY viewChanged)
    Q_PROPERTY(int appearance READ Appearance NOTIFY appearanceChanged)
    Q_PROPERTY(int iconSize READ IconSize NOTIFY appearanceChanged)
    Q_PROPERTY(int minIconSize READ MinIconSize NOTIFY appearanceChanged)
    Q_PROPERTY(int maxIconSize READ MaxIconSize NOTIFY appearanceChanged)
    Q_PROPERTY(bool fixedIconSize READ FixedIconSize NOTIFY appearanceChanged)
    Q_PROPERTY(bool showNames READ ShowNames NOTIFY appearanceChanged)
    Q_PROPERTY(bool showPath READ ShowPath NOTIFY appearanceChanged)
    Q_PROPERTY(bool borders READ Borders NOTIFY appearanceChanged)
    Q_PROPERTY(bool cartridge READ Cartridge NOTIFY appearanceChanged)
    Q_PROPERTY(bool bannerBackground READ BannerBackground NOTIFY appearanceChanged)
    Q_PROPERTY(bool backgroundActive READ BackgroundActive NOTIFY appearanceChanged)
    Q_PROPERTY(QVariantList columns READ Columns NOTIFY appearanceChanged)
    Q_PROPERTY(QString filterText READ FilterText WRITE setFilterText NOTIFY filterChanged)
    Q_PROPERTY(bool filterVisible READ FilterVisible NOTIFY filterVisibleChanged)
    Q_PROPERTY(int visibleResults READ VisibleResults NOTIFY resultsChanged)
    Q_PROPERTY(int totalResults READ TotalResults NOTIFY resultsChanged)
    Q_PROPERTY(bool populating READ IsPopulating NOTIFY populatingChanged)
    Q_PROPERTY(QString sortLabel READ SortLabel NOTIFY sortChanged)
    Q_PROPERTY(bool sortDescending READ SortDescending NOTIFY sortChanged)
    Q_PROPERTY(bool detailsOpen READ DetailsOpen NOTIFY panelsChanged)
    Q_PROPERTY(bool customizeOpen READ CustomizeOpen NOTIFY panelsChanged)
    Q_PROPERTY(int detailsWidth READ DetailsWidth NOTIFY panelsChanged)
    Q_PROPERTY(int customizeWidth READ CustomizeWidth NOTIFY panelsChanged)
    Q_PROPERTY(QString controllerHints READ ControllerHints NOTIFY controllerHintsChanged)

public:
    explicit GameList(std::shared_ptr<FileSys::VfsFilesystem> vfs_,
                      FileSys::ManualContentProvider* provider_,
                      PlayTime::PlayTimeManager& play_time_manager_, Core::System& system_,
                      MainWindow* parent = nullptr);
    ~GameList() override;

    QString GetLastFilterResultItem() const;
    void ClearFilter();
    void SetFilterFocus();
    void SetFilterVisible(bool visibility);
    bool IsEmpty() const;
    bool IsPopulating() const;

    void PopulateAsync(QVector<UISettings::GameDir>& game_dirs);
    void SetScanEnabled(bool enabled);

    void SaveInterfaceLayout();
    void LoadInterfaceLayout();

    QStandardItemModel* GetModel() const;

    void UnloadController();

    void ResetViewMode();

    void ShowCustomizePanel(bool show);
    void ApplyThemeBackgroundColor(const QColor& color);
    void ShowGameDetails(const QModelIndex& index);
    void HideGameDetails();
    void ShowGameDetailsForPath(const QString& path);
    QString FindGamePathByProgramId(u64 program_id) const;

    [[nodiscard]] QObject* TreeRows() const;
    [[nodiscard]] QObject* FlatRows() const;
    [[nodiscard]] QObject* Background() const;
    [[nodiscard]] QObject* Details() const;
    [[nodiscard]] QObject* Customize() const;
    [[nodiscard]] int Mode() const;
    [[nodiscard]] int Appearance() const {
        return appearance;
    }
    [[nodiscard]] int IconSize() const;
    [[nodiscard]] int MinIconSize() const;
    [[nodiscard]] int MaxIconSize() const;
    [[nodiscard]] bool FixedIconSize() const;
    [[nodiscard]] bool ShowNames() const;
    [[nodiscard]] bool ShowPath() const;
    [[nodiscard]] bool Borders() const;
    [[nodiscard]] bool Cartridge() const;
    [[nodiscard]] bool BannerBackground() const;
    [[nodiscard]] bool BackgroundActive() const;
    [[nodiscard]] QVariantList Columns() const;
    [[nodiscard]] QString FilterText() const {
        return filter_text;
    }
    void setFilterText(const QString& text);
    [[nodiscard]] bool FilterVisible() const {
        return filter_visible;
    }
    [[nodiscard]] int VisibleResults() const;
    [[nodiscard]] int TotalResults() const;
    [[nodiscard]] QString SortLabel() const;
    [[nodiscard]] bool SortDescending() const;
    [[nodiscard]] bool DetailsOpen() const {
        return details_open;
    }
    [[nodiscard]] bool CustomizeOpen() const {
        return customize_open;
    }
    [[nodiscard]] int DetailsWidth() const;
    [[nodiscard]] int CustomizeWidth() const;
    [[nodiscard]] QString ControllerHints() const;

    Q_INVOKABLE void activate(int row);
    Q_INVOKABLE void clicked(int row, qreal x, qreal y);
    Q_INVOKABLE void pressedEmpty();
    Q_INVOKABLE void contextMenu(int row, qreal x, qreal y);
    Q_INVOKABLE bool handleKey(int key, int row);
    Q_INVOKABLE void setCurrentRow(int row);
    Q_INVOKABLE void searchAccepted();
    Q_INVOKABLE void requestMode(int mode);
    Q_INVOKABLE void requestIconSize(int size);
    Q_INVOKABLE void setFixedIconSize(bool fixed);
    Q_INVOKABLE void toggleShowNames();
    Q_INVOKABLE void sortMenu(qreal x, qreal y);
    Q_INVOKABLE void toggleCustomize();
    Q_INVOKABLE void closeDetails();
    Q_INVOKABLE void closeCustomize();
    Q_INVOKABLE void panelWidthChosen(bool details_panel, int width);
    Q_INVOKABLE void revealInFileManager(const QString& path);

public slots:
    void SetNupConversionRunning(bool running);
    void SetNxToolRunning(bool running);
    void RefreshGameDirectory();
    void RefreshExternalContent();
    void UpdateIconSizes();
    void OnPopulate();

signals:
    void BootGame(const QString& game_path, StartGameType type);
    void GameChosen(const QString& game_path, const u64 title_id = 0);
    void OpenFolderRequested(u64 program_id, GameListOpenTarget target,
                             const std::string& game_path);
    void OpenTransferableShaderCacheRequested(u64 program_id);
    void PrepareShaderWarmRequested(u64 program_id, const std::string& game_path);
    void DeleteShaderWarmRequested(u64 program_id);
    void RemoveInstalledEntryRequested(u64 program_id, QtCommon::Game::InstalledEntryType type);
    void RemoveFileRequested(u64 program_id, QtCommon::Game::GameListRemoveTarget target,
                             const std::string& game_path);
    void RemovePlayTimeRequested(u64 program_id);
    void SetPlayTimeRequested(u64 program_id);
    void DumpRomFSRequested(u64 program_id, const std::string& game_path, DumpRomFSTarget target);
    void DumpExeFSRequested(u64 program_id, const std::string& game_path);
    void VerifyIntegrityRequested(const std::string& game_path);
    void ConvertToNupRequested(const std::string& game_path);
    void ExtractNupRequested(const std::string& game_path);
    void ExtractMusicRequested(const std::string& game_path);
    void EditNupMetadataRequested(const std::string& game_path);
    void ConvertToNxRequested(const std::string& game_path);
    void ExtractNxRequested(const std::string& game_path);
    void AddToNxRequested(const std::string& game_path);
    void RemoveFromNxRequested(const std::string& game_path);
    void EditNxMetadataRequested(const std::string& game_path);
    void CopyTIDRequested(u64 program_id);
    void CreateShortcut(u64 program_id, const std::string& game_path,
                        const QtCommon::Game::ShortcutTarget target);
    void OpenPerGameGeneralRequested(const std::string& file);
    void ResetRecommendedSettingsPromptRequested(u64 program_id);
    void OpenDirectory(const QString& directory);
    void AddDirectory();
    void ShowList(bool show);
    void PopulatingStarted();
    void PopulatingCompleted();
    void SaveConfig();
    void GameListModeRequested(Settings::GameListMode mode);
    void GameIconSizeRequested(u32 size);
    void ShowGameNameToggleRequested();

    void viewChanged();
    void appearanceChanged();
    void filterChanged();
    void filterVisibleChanged();
    void resultsChanged();
    void populatingChanged();
    void sortChanged();
    void panelsChanged();
    void controllerHintsChanged();
    void currentRowRequested(int row);
    void filterFocusRequested();
    void viewFocusRequested();
    void bannerRefreshRequested();

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void OnPopulatingCompleted(const QStringList& watch_list);
    void SetupCustomization();
    void SetupGameDetails();
    void ApplyBackground(int kind);
    void ApplySort();
    void Touch();
    void ApplyFilter();
    void SyncCurrentRow();

    [[nodiscard]] GameRowsModel* ActiveRows() const;
    [[nodiscard]] QModelIndex SourceAt(int row) const;
    [[nodiscard]] int RowFor(const QModelIndex& source) const;

    void ValidateEntry(const QModelIndex& item);
    void ToggleFavorite(const UISettings::GameEntry& entry);
    void RememberGame(const QModelIndex& index);
    bool RestoreSelectedGame(bool show_details);

    void PopupContextMenu(const QPersistentModelIndex& selected, const QPoint& global_pos);
    void FillMenu(QMenu& menu, const char* name, const QPersistentModelIndex& selected);
    void RunCommand(int command, const QPersistentModelIndex& selected);
    void MoveDirectory(const QPersistentModelIndex& selected, int delta);
    void ExecMenu(QMenu& menu, const QPoint& global_pos);
    void ExpandParent(const QModelIndex& index);

    void OnItemClicked(const QModelIndex& index);
    void UpdateGameIcon(u64 program_id);
    QModelIndex FindGame(const QString& path, std::optional<u64> program_id = {}) const;
    bool RevealPendingGame();
    void SetHomeBackground(const QString& path);
    void RemoveRecentBackground(const QString& path);
    void LoadGameDetailsExtras(u64 program_id, const QString& path);
    GameDetailsInfo MakeDetailsInfo(const QModelIndex& selected, bool with_icon = true) const;
    void ApplyDisabledAddOns(u64 program_id, const QString& path, const QStringList& disabled);
    void RefreshAddOnsRow(u64 program_id, const QString& path);

    std::shared_ptr<FileSys::VfsFilesystem> vfs;
    FileSys::ManualContentProvider* provider;
    MainWindow* main_window;
    SettingsTheme* theme;
    GameListModel* item_model;
    FlatGameList* flat_model;
    GameRowsModel* tree_rows;
    GameRowsModel* flat_rows;
    HomeBackground* background;
    GameDetailsModel* details;
    HomeCustomizeModel* customize;
    ControllerNavigation* controller_navigation;
    QThreadPool* details_pool;
    const PlayTime::PlayTimeManager& play_time_manager;
    Core::System& system;

    QTimer details_timer;
    QTimer double_click_timer;
    QPersistentModelIndex details_index;
    QPersistentModelIndex current_index;
    QPersistentModelIndex clicked_index;
    QPoint clicked_global_pos;
    QString pending_details_path;
    QString filter_text;
    Settings::GameListMode game_list_mode;
    int appearance = 0;
    bool details_open = false;
    bool initial_scan = true;
    bool customize_open = false;
    bool filter_visible = true;
    bool controller_used = false;
    bool populating = false;
    bool drag_forwarded = false;
    bool nup_conversion_running = false;
    bool nx_tool_running = false;
};

class GameListPlaceholder : public QQuickWidget {
    Q_OBJECT

public:
    explicit GameListPlaceholder(MainWindow* parent = nullptr);
    ~GameListPlaceholder() override;

    Q_INVOKABLE void requestAddDirectory();

signals:
    void AddDirectory();

protected:
    void changeEvent(QEvent* event) override;

private:
    SettingsTheme* theme;
};
