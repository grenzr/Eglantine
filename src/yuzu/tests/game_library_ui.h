// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QVariantList>

class GameRowsModel;

class LibraryTestModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* flatRows READ flatRows CONSTANT)
    Q_PROPERTY(QObject* treeRows READ treeRows CONSTANT)
    Q_PROPERTY(int mode READ mode CONSTANT)
    Q_PROPERTY(int minIconSize READ minIconSize NOTIFY appearanceChanged)
    Q_PROPERTY(int maxIconSize READ maxIconSize NOTIFY appearanceChanged)
    Q_PROPERTY(QString filterText READ filterText CONSTANT)
    Q_PROPERTY(QString sortLabel READ sortLabel CONSTANT)
    Q_PROPERTY(QString controllerHints READ filterText CONSTANT)
    Q_PROPERTY(bool customizeOpen READ customizeOpen CONSTANT)
    Q_PROPERTY(bool sortDescending READ sortDescending CONSTANT)
    Q_PROPERTY(int iconSize READ iconSize NOTIFY appearanceChanged)
    Q_PROPERTY(bool fixedIconSize READ fixedIconSize NOTIFY appearanceChanged)
    Q_PROPERTY(int appearance READ appearance CONSTANT)
    Q_PROPERTY(bool showNames READ showNames CONSTANT)
    Q_PROPERTY(bool showPath READ showPath CONSTANT)
    Q_PROPERTY(bool borders READ borders CONSTANT)
    Q_PROPERTY(bool cartridge READ cartridge CONSTANT)
    Q_PROPERTY(bool populating READ populating CONSTANT)
    Q_PROPERTY(QVariantList columns READ columns CONSTANT)

public:
    LibraryTestModel(GameRowsModel* flat, GameRowsModel* tree);
    QObject* flatRows() const;
    QObject* treeRows() const;
    int mode() const { return 0; }
    int minIconSize() const { return fixed_size ? 64 : 5; }
    int maxIconSize() const { return fixed_size ? 256 : 20; }
    QString filterText() const { return {}; }
    QString sortLabel() const { return QStringLiteral("Sort"); }
    bool customizeOpen() const { return false; }
    bool sortDescending() const { return false; }
    int iconSize() const { return fixed_size ? 96 : 16; }
    bool fixedIconSize() const { return fixed_size; }
    Q_INVOKABLE void setFixedIconSize(bool fixed);
    Q_INVOKABLE qreal opacityAt(int) const { return 1.0; }
    int appearance() const { return 0; }
    bool showNames() const { return true; }
    bool showPath() const { return true; }
    bool borders() const { return false; }
    bool cartridge() const { return false; }
    bool populating() const { return false; }
    QVariantList columns() const { return {}; }
    Q_INVOKABLE void setCurrentRow(int row) { current = row; }
    Q_INVOKABLE bool handleKey(int key, int row);
    Q_INVOKABLE void activate(int row) { activated = row; }
    Q_INVOKABLE void clicked(int, qreal, qreal) {}
    Q_INVOKABLE void pressedEmpty() {}
    Q_INVOKABLE void contextMenu(int, qreal, qreal) {}
    Q_INVOKABLE void closeDetails() {}
    Q_INVOKABLE void revealInFileManager(const QString&) {}
    int current{-1};
    int activated{-1};

signals:
    void appearanceChanged();

private:
    bool fixed_size = false;
    GameRowsModel* flat_;
    GameRowsModel* tree_;
};

class GameLibraryUiTest : public QObject {
    Q_OBJECT

public:
    Q_INVOKABLE void requestAddDirectory();

private slots:
    void init();
    void librarySettingsIgnoreUnrelatedChanges();
    void treeRowsFollowExpansion();
    void treeRowsFilterAndCount();
    void flatRowsFilter();
    void favoritesDistinguishCopies();
    void publishSortedScanOnce();
    void placeholderLoadsAndRequestsDirectory();
    void fixedIconSizeLabelToggles();
    void renderedLibraryViews_data();
    void renderedLibraryViews();

private:
    int add_directory_requests = 0;
};
