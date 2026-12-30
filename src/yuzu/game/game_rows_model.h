// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <vector>

#include <QAbstractListModel>
#include <QHash>
#include <QPersistentModelIndex>
#include <QString>

class GameRowsModel : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool tree READ IsTree CONSTANT)

public:
    enum Kind { Game = 0, Section = 1, AddDirectory = 2 };
    Q_ENUM(Kind)

    enum Role {
        KindRole = Qt::UserRole + 200,
        TitleRole,
        LinesRole,
        DetailsRole,
        AddOnsRole,
        PathRole,
        NativePathRole,
        ProgramIdRole,
        FavoriteRole,
        Switch2Role,
        IconRole,
        IconKeyRole,
        ToolTipRole,
        ExpandedRole,
        ChildCountRole,
        HasChildrenRole,
        PlayTimeRole,
        SectionTypeRole,
        SectionIconRole,
    };

    GameRowsModel(QAbstractItemModel* source, bool tree, QObject* parent = nullptr);
    ~GameRowsModel() override;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int count() const {
        return static_cast<int>(rows.size());
    }
    [[nodiscard]] bool IsTree() const {
        return tree;
    }
    [[nodiscard]] int Visible() const {
        return visible;
    }
    [[nodiscard]] int Total() const {
        return total;
    }
    [[nodiscard]] const QString& Filter() const {
        return filter;
    }

    void SetFilter(const QString& filter);
    void SetPopulating(bool active);
    void Rebuild();
    void Refresh();

    [[nodiscard]] QModelIndex SourceIndex(int row) const;
    [[nodiscard]] int RowOf(const QModelIndex& source_index) const;

    Q_INVOKABLE void toggleExpanded(int row);
    Q_INVOKABLE bool isGame(int row) const;
    Q_INVOKABLE QString playTime(int row) const;

signals:
    void countChanged();
    void resultsChanged();

private:
    [[nodiscard]] std::vector<QPersistentModelIndex> Compute(int& visible_out,
                                                             int& total_out) const;
    [[nodiscard]] bool Expanded(const QModelIndex& section) const;
    [[nodiscard]] int MatchingChildren(const QModelIndex& section) const;
    void ScheduleRebuild();
    void RemoveRows(const QModelIndex& parent, int first, int last);
    void ForwardDataChanged(const QModelIndex& top_left, const QModelIndex& bottom_right,
                            const QList<int>& roles);
    void Publish(int previous_count, int previous_visible, int previous_total);

    QAbstractItemModel* source;
    std::vector<QPersistentModelIndex> rows;
    QString filter;
    int visible = 0;
    int total = 0;
    bool tree;
    bool populating = false;
    bool rebuild_queued = false;
};
