// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QDir>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThreadPool>

#include "common/logging.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/file_sys/patch_manager.h"
#include "core/file_sys/registered_cache.h"
#include "core/hle/service/filesystem_types.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/qt_common.h"
#include "qt_common/util/game.h"

#include "qt_common/game_list/game_list_p.h"
#include "qt_common/game_list/model.h"
#include "qt_common/game_list/worker.h"

GameListModel::GameListModel(std::shared_ptr<FileSys::VfsFilesystem> vfs_,
                             FileSys::ManualContentProvider* provider_,
                             const PlayTime::PlayTimeManager& play_time_manager_,
                             Core::System& system_, QObject* parent)
    : QStandardItemModel{parent}, vfs{std::move(vfs_)}, provider{provider_},
      play_time_manager{play_time_manager_}, system{system_} {
    watcher = new QFileSystemWatcher(this);
    external_watcher = new QFileSystemWatcher(this);

    connect(watcher, &QFileSystemWatcher::directoryChanged, this,
            &GameListModel::RefreshGameDirectory);
    connect(external_watcher, &QFileSystemWatcher::directoryChanged, this,
            &GameListModel::RefreshExternalContent);

    ResetExternalWatcher();

    insertColumns(0, COLUMN_COUNT);
    RetranslateUI();

    setSortRole(GameListItemPath::SortRole);
}

GameListModel::~GameListModel() {
    StopWorker();
}

void GameListModel::SetScanEnabled(bool enabled) {
    scan_enabled = enabled;
    if (!enabled) {
        StopWorker();
    }
}

void GameListModel::PopulateAsync(QVector<UISettings::GameDir>& game_dirs) {
    if (!scan_enabled || system.IsPoweredOn()) {
        return;
    }
    emit PopulatingStarted();

    StopWorker();
    removeRows(0, rowCount());

    current_worker = std::make_unique<GameListWorker>(vfs, provider, game_dirs,
                                                      play_time_manager, system);

    connect(current_worker.get(), &GameListWorker::DataAvailable, this, &GameListModel::WorkerEvent,
            Qt::QueuedConnection);

    QThreadPool::globalInstance()->start(current_worker.get());
}

void GameListModel::WorkerEvent() {
    if (current_worker) {
        current_worker->ProcessEvents(this);
    }
}

void GameListModel::AddDirEntry(GameListDir* entry_items) {
    invisibleRootItem()->appendRow(entry_items);
}

void GameListModel::AddEntry(const QList<QStandardItem*>& entry_items, GameListDir* parent) {
    parent->appendRow(entry_items);
}

void GameListModel::DonePopulating(const QStringList& watch_list) {
    emit ShowList(!IsEmpty());

    invisibleRootItem()->appendRow(new GameListAddDir());
    invisibleRootItem()->insertRow(0, new GameListFavorites());

    for (const auto& entry : std::as_const(UISettings::values.favorite_games)) {
        AddFavorite(entry);
    }
    UISettings::values.favorited_ids.removeIf([this](u64 id) {
        const auto entry = AddFavorite({{}, id});
        if (entry.path.isEmpty()) {
            return false;
        }
        if (!UISettings::values.favorite_games.contains(entry)) {
            UISettings::values.favorite_games.append(entry);
        }
        return true;
    });

    emit PopulatingCompleted(watch_list);
}

bool GameListModel::IsEmpty() const {
    for (int i = 0; i < rowCount(); i++) {
        const QStandardItem* child = invisibleRootItem()->child(i);
        const auto type = static_cast<GameListItemType>(child->type());

        if (!child->hasChildren() &&
            (type == GameListItemType::SdmcDir || type == GameListItemType::UserNandDir ||
             type == GameListItemType::SysNandDir)) {
            invisibleRootItem()->removeRow(child->row());
            i--;
        }
    }

    return !invisibleRootItem()->hasChildren();
}

void GameListModel::ToggleFavorite(const UISettings::GameEntry& entry) {
    if (entry.path.isEmpty()) {
        return;
    }
    const bool removed = UISettings::values.favorite_games.removeOne(entry);
    if (!removed) {
        UISettings::values.favorite_games.append(entry);
    }
    const auto* first_row = item(0);
    if (first_row && first_row->data(GameListItem::TypeRole).value<GameListItemType>() ==
                         GameListItemType::Favorites) {
        if (removed) {
            RemoveFavorite(entry);
        } else {
            AddFavorite(entry);
        }
    }
    emit SaveConfig();
}

UISettings::GameEntry GameListModel::AddFavorite(const UISettings::GameEntry& entry) {
    auto* favorites_row = item(0);

    for (int i = 1; i < rowCount() - 1; i++) {
        const auto* folder = item(i);
        for (int j = 0; j < folder->rowCount(); j++) {
            const auto* game = folder->child(j);
            const auto candidate = GameListItemPath::Entry(game->index());
            if (candidate.path.isEmpty() || candidate.program_id != entry.program_id ||
                (!entry.path.isEmpty() && candidate.path != entry.path)) {
                continue;
            }
            if (entry.path.isEmpty() && UISettings::values.favorite_games.contains(candidate)) {
                return candidate;
            }
            QList<QStandardItem*> list;
            for (int k = 0; k < COLUMN_COUNT; k++) {
                list.append(folder->child(j, k)->clone());
            }
            list[0]->setData(game->data(GameListItem::SortRole), GameListItem::SortRole);
            list[0]->setText(game->data(Qt::DisplayRole).toString());

            favorites_row->appendRow(list);
            return candidate;
        }
    }
    return {};
}

void GameListModel::RemoveFavorite(const UISettings::GameEntry& entry) {
    auto* favorites_row = item(0);
    for (int i = 0; i < favorites_row->rowCount(); i++) {
        if (GameListItemPath::Entry(favorites_row->child(i)->index()) == entry) {
            favorites_row->removeRow(i);
            return;
        }
    }
}

void GameListModel::StopWorker() {
    if (!current_worker) {
        return;
    }

    current_worker->disconnect();
    current_worker->Stop();
    current_worker.release()->deleteLater();
}

void GameListModel::Repopulate() {
    if (!scan_enabled || QtCommon::system->IsPoweredOn()) {
        LOG_INFO(Frontend, "Emulation is running, deferring game list reload.");
        return;
    }

    StopWorker();
    QtCommon::system->GetFileSystemController().CreateFactories(*QtCommon::vfs);
    PopulateAsync(UISettings::values.game_dirs);
}

void GameListModel::RefreshGameDirectory() {
    ResetExternalWatcher();
    if (!UISettings::values.game_dirs.empty() && current_worker != nullptr) {
        LOG_INFO(Frontend, "Change detected in the games directory. Reloading game list.");
        Repopulate();
    }
}

void GameListModel::RefreshExternalContent() {
    if (!UISettings::values.game_dirs.empty() && current_worker != nullptr) {
        LOG_INFO(Frontend, "External content directory changed. Clearing metadata cache.");
        QtCommon::Game::ResetMetadata(false);
        Repopulate();
    }
}

void GameListModel::ResetExternalWatcher() {
    auto watch_dirs = external_watcher->directories();
    if (!watch_dirs.isEmpty()) {
        external_watcher->removePaths(watch_dirs);
    }

    for (const std::string& dir : Settings::values.external_content_dirs) {
        external_watcher->addPath(QString::fromStdString(dir));
    }
}

void GameListModel::RetranslateUI() {
    setHeaderData(COLUMN_NAME, Qt::Horizontal, tr("Name"));
    setHeaderData(COLUMN_ADD_ONS, Qt::Horizontal, tr("Add-ons"));
    setHeaderData(COLUMN_FILE_TYPE, Qt::Horizontal, tr("File type"));
    setHeaderData(COLUMN_SIZE, Qt::Horizontal, tr("Size"));
    setHeaderData(COLUMN_PLAY_TIME, Qt::Horizontal, tr("Play time"));
    setHeaderData(COLUMN_PATH, Qt::Horizontal, tr("Path"));
}

QFileSystemWatcher* GameListModel::GetWatcher() const {
    return watcher;
}
