// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/game/game_rows_model.h"

#include <utility>

#include <QCoreApplication>
#include <QDir>
#include <QPixmap>
#include <QSet>
#include <QTimer>

#include "qt_common/config/uisettings.h"
#include "qt_common/game_list/game_list_p.h"
#include "qt_common/game_list/model.h"
#include "yuzu/game/common.h"

namespace {

GameListItemType TypeOf(const QModelIndex& index) {
    return index.data(GameListItem::TypeRole).value<GameListItemType>();
}

bool IsDirectory(GameListItemType type) {
    return type == GameListItemType::CustomDir || type == GameListItemType::SdmcDir ||
           type == GameListItemType::UserNandDir || type == GameListItemType::SysNandDir;
}

QString FormatProgramId(u64 program_id) {
    return QStringLiteral("%1").arg(program_id, 16, 16, QLatin1Char('0')).toUpper();
}

QStringList NameLines(const QModelIndex& index) {
    const u64 program_id = index.data(GameListItemPath::ProgramIdRole).toULongLong();
    const auto row_text = [&](int id, const QString& shown) -> QString {
        if (id == 2) {
            return program_id != 0 ? FormatProgramId(program_id) : QString{};
        }
        return shown;
    };
    const QStringList display = index.data().toString().split(QLatin1Char('\n'));
    const QString title =
        row_text(UISettings::values.row_1_text_id.GetValue(), display.value(0).trimmed());
    const QString second = display.size() > 1
                               ? row_text(UISettings::values.row_2_text_id.GetValue(),
                                          display.at(1).trimmed())
                               : QString{};
    const QString developer = index.data(GameListItemPath::DeveloperRole).toString().trimmed();
    const QString version = index.data(GameListItemPath::VersionRole).toString().trimmed();
    QStringList meta;
    if (!version.isEmpty()) {
        meta << version;
    }
    if (!second.isEmpty() && second != developer && second != title) {
        meta << second;
    }
    QStringList lines{title};
    if (!developer.isEmpty()) {
        lines << developer;
    }
    if (!meta.isEmpty()) {
        lines << meta.join(QStringLiteral("  ·  "));
    }
    return lines;
}

QStringList DetailLines(const QModelIndex& index) {
    QStringList lines;
    if (UISettings::values.show_play_time) {
        const u64 seconds = index.sibling(index.row(), GameListModel::COLUMN_PLAY_TIME)
                                .data(GameListItemPlayTime::PlayTimeRole)
                                .toULongLong();
        if (seconds == 0) {
            lines << QCoreApplication::translate("GameTree", "Never played");
        } else if (seconds < 60) {
            lines << QCoreApplication::translate("GameTree", "Played < 1m");
        } else if (seconds < 3600) {
            lines << QCoreApplication::translate("GameTree", "Played %1m").arg(seconds / 60);
        } else {
            lines << QCoreApplication::translate("GameTree", "Played %1h %2m")
                         .arg(seconds / 3600)
                         .arg((seconds / 60) % 60);
        }
    }
    if (UISettings::values.show_types) {
        const QString type =
            index.sibling(index.row(), GameListModel::COLUMN_FILE_TYPE).data().toString();
        if (!type.isEmpty()) {
            lines << type;
        }
    }
    if (UISettings::values.show_size) {
        const QString size =
            index.sibling(index.row(), GameListModel::COLUMN_SIZE).data().toString();
        if (!size.isEmpty()) {
            lines << size;
        }
    }
    return lines;
}

QStringList TextLines(const QString& text) {
    QStringList lines;
    for (const QString& line : text.split(QLatin1Char('\n'))) {
        if (!line.trimmed().isEmpty()) {
            lines << line.trimmed();
        }
    }
    return lines;
}

}

GameRowsModel::GameRowsModel(QAbstractItemModel* source_, bool tree_, QObject* parent)
    : QAbstractListModel{parent}, source{source_}, tree{tree_} {
    connect(source, &QAbstractItemModel::rowsAboutToBeRemoved, this, &GameRowsModel::RemoveRows);
    connect(source, &QAbstractItemModel::rowsRemoved, this, &GameRowsModel::ScheduleRebuild);
    connect(source, &QAbstractItemModel::rowsInserted, this, &GameRowsModel::ScheduleRebuild);
    connect(source, &QAbstractItemModel::layoutChanged, this, &GameRowsModel::ScheduleRebuild);
    connect(source, &QAbstractItemModel::modelAboutToBeReset, this, [this] {
        beginResetModel();
        rows.clear();
    });
    connect(source, &QAbstractItemModel::modelReset, this, [this] {
        const int previous_visible = visible;
        const int previous_total = total;
        rows = Compute(visible, total);
        endResetModel();
        Publish(-1, previous_visible, previous_total);
    });
    connect(source, &QAbstractItemModel::dataChanged, this, &GameRowsModel::ForwardDataChanged);
    rows = Compute(visible, total);
}

GameRowsModel::~GameRowsModel() = default;

int GameRowsModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QHash<int, QByteArray> GameRowsModel::roleNames() const {
    return {
        {KindRole, "kind"},
        {TitleRole, "title"},
        {LinesRole, "lines"},
        {DetailsRole, "details"},
        {AddOnsRole, "addOns"},
        {PathRole, "path"},
        {NativePathRole, "nativePath"},
        {ProgramIdRole, "programId"},
        {FavoriteRole, "favorite"},
        {Switch2Role, "switch2"},
        {IconRole, "icon"},
        {IconKeyRole, "iconKey"},
        {ToolTipRole, "toolTip"},
        {ExpandedRole, "expanded"},
        {ChildCountRole, "childCount"},
        {HasChildrenRole, "hasChildren"},
        {PlayTimeRole, "playTime"},
        {SectionTypeRole, "sectionType"},
        {SectionIconRole, "sectionIconName"},
    };
}

QVariant GameRowsModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) {
        return {};
    }
    const QModelIndex key = rows[static_cast<size_t>(index.row())];
    if (!key.isValid()) {
        return {};
    }
    const GameListItemType type = TypeOf(key);
    const bool game = type == GameListItemType::Game;
    const u64 program_id = game ? key.data(GameListItemPath::ProgramIdRole).toULongLong() : 0;
    switch (role) {
    case KindRole:
        return game ? Game : type == GameListItemType::AddDir ? AddDirectory : Section;
    case Qt::DisplayRole:
    case TitleRole:
        if (!game) {
            return key.data().toString();
        }
        return tree ? NameLines(key).value(0)
                    : key.data().toString().section(QLatin1Char('\n'), 0, 0);
    case LinesRole:
        return game && tree ? NameLines(key).mid(1) : QStringList{};
    case DetailsRole:
        return game ? DetailLines(key) : QStringList{};
    case AddOnsRole:
        return game ? TextLines(key.sibling(key.row(), GameListModel::COLUMN_ADD_ONS)
                                    .data()
                                    .toString())
                    : QStringList{};
    case PathRole:
        return game ? key.data(GameListItemPath::FullPathRole).toString() : QString{};
    case NativePathRole:
        return game ? QDir::toNativeSeparators(key.data(GameListItemPath::FullPathRole).toString())
                    : QString{};
    case ProgramIdRole:
        return program_id != 0 ? FormatProgramId(program_id) : QString{};
    case FavoriteRole:
        return game && UISettings::values.favorite_games.contains(GameListItemPath::Entry(key));
    case Switch2Role:
        return game && key.data(GameListItemPath::Switch2Role).toBool();
    case IconRole:
        return key.data(Qt::DecorationRole);
    case IconKeyRole:
        return QString::number(key.data(Qt::DecorationRole).value<QPixmap>().cacheKey());
    case ToolTipRole:
    case Qt::ToolTipRole:
        return key.data(Qt::ToolTipRole).toString();
    case ExpandedRole:
        return !game && Expanded(key);
    case ChildCountRole:
        return game || type == GameListItemType::AddDir ? 0 : MatchingChildren(key);
    case HasChildrenRole:
        return !game && source->rowCount(key) > 0;
    case PlayTimeRole:
        return game ? key.sibling(key.row(), GameListModel::COLUMN_PLAY_TIME)
                          .data()
                          .toString()
                          .trimmed()
                    : QString{};
    case SectionTypeRole:
        return static_cast<int>(type);
    case SectionIconRole:
        return key.data(GameListItem::ThemeIconRole).toString();
    default:
        return {};
    }
}

bool GameRowsModel::Expanded(const QModelIndex& section) const {
    const GameListItemType type = TypeOf(section);
    if (type == GameListItemType::Favorites) {
        return UISettings::values.favorites_expanded.GetValue();
    }
    if (!IsDirectory(type)) {
        return false;
    }
    const QVariant dir_role = section.data(GameListDir::GameDirRole);
    const int dir_index = dir_role.toInt();
    return dir_role.isValid() && dir_index >= 0 &&
           dir_index < UISettings::values.game_dirs.size() &&
           UISettings::values.game_dirs[dir_index].expanded;
}

int GameRowsModel::MatchingChildren(const QModelIndex& section) const {
    int matches = 0;
    const int children = source->rowCount(section);
    for (int child = 0; child < children; ++child) {
        if (Yuzu::FilterMatches(filter, source->index(child, 0, section))) {
            ++matches;
        }
    }
    return matches;
}

std::vector<QPersistentModelIndex> GameRowsModel::Compute(int& visible_out,
                                                          int& total_out) const {
    std::vector<QPersistentModelIndex> next;
    visible_out = 0;
    total_out = 0;
    if (populating) {
        return next;
    }
    const int top_rows = source->rowCount();
    if (!tree) {
        next.reserve(static_cast<size_t>(top_rows));
        for (int row = 0; row < top_rows; ++row) {
            const QModelIndex item = source->index(row, 0);
            ++total_out;
            if (Yuzu::FilterMatches(filter, item)) {
                next.emplace_back(item);
                ++visible_out;
            }
        }
        return next;
    }
    for (int row = 0; row < top_rows; ++row) {
        const QModelIndex top = source->index(row, 0);
        const GameListItemType type = TypeOf(top);
        if (type == GameListItemType::AddDir || type == GameListItemType::Game) {
            next.emplace_back(top);
            continue;
        }
        const bool favorites = type == GameListItemType::Favorites;
        if (favorites && (source->rowCount(top) == 0 || !filter.isEmpty())) {
            continue;
        }
        std::vector<QModelIndex> matches;
        const int children = source->rowCount(top);
        for (int child = 0; child < children; ++child) {
            const QModelIndex item = source->index(child, 0, top);
            if (Yuzu::FilterMatches(filter, item)) {
                matches.push_back(item);
            }
        }
        if (!favorites) {
            total_out += children;
            visible_out += static_cast<int>(matches.size());
            if (!filter.isEmpty() && matches.empty()) {
                continue;
            }
        }
        next.emplace_back(top);
        if (Expanded(top)) {
            for (const QModelIndex& item : matches) {
                next.emplace_back(item);
            }
        }
    }
    return next;
}

void GameRowsModel::SetFilter(const QString& filter_) {
    if (filter == filter_) {
        return;
    }
    filter = filter_;
    Rebuild();
}

void GameRowsModel::SetPopulating(bool active) {
    populating = active;
    if (!active) {
        Rebuild();
    }
}

void GameRowsModel::ScheduleRebuild() {
    if (populating || rebuild_queued) {
        return;
    }
    rebuild_queued = true;
    QTimer::singleShot(0, this, [this] {
        if (rebuild_queued) {
            Rebuild();
        }
    });
}

void GameRowsModel::Rebuild() {
    rebuild_queued = false;
    if (populating) {
        return;
    }
    const int previous_count = count();
    const int previous_visible = visible;
    const int previous_total = total;
    std::vector<QPersistentModelIndex> next = Compute(visible, total);
    QSet<QPersistentModelIndex> wanted;
    wanted.reserve(static_cast<qsizetype>(next.size()));
    for (const QPersistentModelIndex& key : next) {
        wanted.insert(key);
    }

    bool ordered = true;
    size_t cursor = 0;
    for (const QPersistentModelIndex& key : rows) {
        if (!wanted.contains(key)) {
            continue;
        }
        while (cursor < next.size() && next[cursor] != key) {
            ++cursor;
        }
        if (cursor == next.size()) {
            ordered = false;
            break;
        }
        ++cursor;
    }

    if (!ordered) {
        beginResetModel();
        rows = std::move(next);
        endResetModel();
        Publish(previous_count, previous_visible, previous_total);
        return;
    }

    for (int row = count() - 1; row >= 0;) {
        if (wanted.contains(rows[static_cast<size_t>(row)])) {
            --row;
            continue;
        }
        const int last = row;
        while (row >= 0 && !wanted.contains(rows[static_cast<size_t>(row)])) {
            --row;
        }
        const int first = row + 1;
        beginRemoveRows({}, first, last);
        rows.erase(rows.begin() + first, rows.begin() + last + 1);
        endRemoveRows();
    }

    size_t position = 0;
    while (position < next.size()) {
        if (position < rows.size() && rows[position] == next[position]) {
            ++position;
            continue;
        }
        size_t end = position;
        while (end < next.size() && (position >= rows.size() || next[end] != rows[position])) {
            ++end;
        }
        beginInsertRows({}, static_cast<int>(position), static_cast<int>(end) - 1);
        rows.insert(rows.begin() + static_cast<std::ptrdiff_t>(position),
                    next.begin() + static_cast<std::ptrdiff_t>(position),
                    next.begin() + static_cast<std::ptrdiff_t>(end));
        endInsertRows();
        position = end;
    }

    if (!rows.empty() && tree) {
        emit dataChanged(index(0), index(count() - 1));
    }
    Publish(previous_count, previous_visible, previous_total);
}

void GameRowsModel::Publish(int previous_count, int previous_visible, int previous_total) {
    if (previous_count != count()) {
        emit countChanged();
    }
    if (previous_visible != visible || previous_total != total) {
        emit resultsChanged();
    }
}

void GameRowsModel::Refresh() {
    if (!rows.empty()) {
        emit dataChanged(index(0), index(count() - 1));
    }
}

void GameRowsModel::RemoveRows(const QModelIndex& parent, int first, int last) {
    const auto removed = [&](const QModelIndex& key) {
        if (!key.isValid()) {
            return true;
        }
        if (key.parent() == parent && key.row() >= first && key.row() <= last) {
            return true;
        }
        const QModelIndex owner = key.parent();
        return !parent.isValid() && owner.isValid() && !owner.parent().isValid() &&
               owner.row() >= first && owner.row() <= last;
    };
    const int previous_count = count();
    for (int row = count() - 1; row >= 0;) {
        if (!removed(rows[static_cast<size_t>(row)])) {
            --row;
            continue;
        }
        const int end = row;
        while (row >= 0 && removed(rows[static_cast<size_t>(row)])) {
            --row;
        }
        beginRemoveRows({}, row + 1, end);
        rows.erase(rows.begin() + row + 1, rows.begin() + end + 1);
        endRemoveRows();
    }
    if (previous_count != count()) {
        emit countChanged();
    }
}

void GameRowsModel::ForwardDataChanged(const QModelIndex& top_left,
                                       const QModelIndex& bottom_right, const QList<int>& roles) {
    for (int source_row = top_left.row(); source_row <= bottom_right.row(); ++source_row) {
        const int row = RowOf(top_left.sibling(source_row, 0));
        if (row >= 0) {
            emit dataChanged(index(row), index(row));
        }
    }
    if (roles.isEmpty() || roles.contains(Qt::DisplayRole)) {
        const QModelIndex owner = top_left.parent();
        const int owner_row = owner.isValid() ? RowOf(owner.siblingAtColumn(0)) : -1;
        if (owner_row >= 0) {
            emit dataChanged(index(owner_row), index(owner_row));
        }
    }
}

QModelIndex GameRowsModel::SourceIndex(int row) const {
    if (row < 0 || row >= count()) {
        return {};
    }
    return rows[static_cast<size_t>(row)];
}

int GameRowsModel::RowOf(const QModelIndex& source_index) const {
    if (!source_index.isValid()) {
        return -1;
    }
    const QModelIndex key = source_index.siblingAtColumn(0);
    for (size_t row = 0; row < rows.size(); ++row) {
        if (rows[row] == key) {
            return static_cast<int>(row);
        }
    }
    return -1;
}

void GameRowsModel::toggleExpanded(int row) {
    const QModelIndex key = SourceIndex(row);
    if (!key.isValid() || source->rowCount(key) == 0) {
        return;
    }
    const GameListItemType type = TypeOf(key);
    if (type == GameListItemType::Favorites) {
        UISettings::values.favorites_expanded = !UISettings::values.favorites_expanded.GetValue();
    } else if (IsDirectory(type)) {
        const int dir_index = key.data(GameListDir::GameDirRole).toInt();
        if (dir_index < 0 || dir_index >= UISettings::values.game_dirs.size()) {
            return;
        }
        auto& dir = UISettings::values.game_dirs[dir_index];
        dir.expanded = !dir.expanded;
    } else {
        return;
    }
    Rebuild();
}

bool GameRowsModel::isGame(int row) const {
    const QModelIndex key = SourceIndex(row);
    return key.isValid() && TypeOf(key) == GameListItemType::Game;
}

QString GameRowsModel::playTime(int row) const {
    return data(index(row), PlayTimeRole).toString();
}
