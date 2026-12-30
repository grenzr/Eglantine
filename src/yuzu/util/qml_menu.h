// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>

#include <QList>
#include <QMenu>
#include <QPointer>
#include <QQuickWidget>
#include <QSet>
#include <QTimer>
#include <QVariantList>

class QAction;
class QIcon;
class QQmlEngine;
class QMenuBar;
class SettingsTheme;

namespace QmlMenu {

[[nodiscard]] QString DisplayText(const QString& text);
[[nodiscard]] QChar Mnemonic(const QString& text);
[[nodiscard]] QVariantList Entries(const QList<QAction*>& actions);
[[nodiscard]] QString IconSource(const QIcon& icon);
void InstallIconProvider(QQmlEngine* engine);

QAction* Exec(QMenu* menu, const QPoint& global_pos, QWidget* parent = nullptr);

}

class QmlMenuPopup : public QQuickWidget {
    Q_OBJECT

    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(bool showToolTips READ showToolTips NOTIFY entriesChanged)

public:
    explicit QmlMenuPopup(QMenu* menu, QWidget* parent, QmlMenuPopup* parent_popup = nullptr);
    ~QmlMenuPopup() override;

    void PopupAt(const QPoint& global_pos, bool keyboard = false);
    void PopupBeside(const QRect& global_anchor, bool keyboard = false);

    [[nodiscard]] QMenu* Menu() const {
        return menu_;
    }
    [[nodiscard]] QVariantList entries() const {
        return entries_;
    }
    [[nodiscard]] int currentIndex() const {
        return current_index_;
    }
    [[nodiscard]] bool showToolTips() const;
    void setCurrentIndex(int index);

    Q_INVOKABLE void activate(int index);
    Q_INVOKABLE void hoverEntry(int index, qreal item_y, qreal item_height);
    Q_INVOKABLE void openSubmenu(int index, qreal item_y, qreal item_height, bool keyboard);
    Q_INVOKABLE void moveCurrent(int step);
    Q_INVOKABLE void closeLevel();
    Q_INVOKABLE void closeAll();
    Q_INVOKABLE void stepLeft();
    Q_INVOKABLE void stepRight(qreal item_y, qreal item_height);
    Q_INVOKABLE bool activateMnemonic(const QString& key);

    void FirePending();

    std::function<void(const QPoint&)> outside_move;
    std::function<bool(const QPoint&)> outside_press;
    std::function<void(int)> step_menu_bar;

signals:
    void entriesChanged();
    void currentIndexChanged();
    void triggered(QAction* action);
    void closed();

protected:
    void enterEvent(QEnterEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    void Rebuild();
    void FitToContent();
    void Place(const QPoint& global_pos, const QRect& avoid);
    void CloseChild();
    void CancelPendingChild();
    void ApplyPendingChild();
    [[nodiscard]] QmlMenuPopup* Root();
    [[nodiscard]] QAction* ActionAt(int index) const;

    QPointer<QMenu> menu_;
    QmlMenuPopup* parent_popup_;
    QPointer<QmlMenuPopup> child_;
    QList<QPointer<QAction>> actions_;
    QVariantList entries_;
    SettingsTheme* theme_;
    QPointer<QAction> pending_;
    QList<QPointer<QMenu>> pending_chain_;
    QTimer child_timer_;
    qreal pending_child_y_{};
    qreal pending_child_height_{};
    int pending_child_index_{-1};
    int current_index_{-1};
    int child_index_{-1};
    bool closing_{};
};

class QmlMenuBar : public QQuickWidget {
    Q_OBJECT

    Q_PROPERTY(QVariantList menus READ menus NOTIFY menusChanged)
    Q_PROPERTY(int openIndex READ openIndex NOTIFY openIndexChanged)

public:
    explicit QmlMenuBar(QWidget* parent);
    ~QmlMenuBar() override;

    QMenu* addMenu(QMenu* menu);
    void addAction(QAction* action);
    void removeAction(QAction* action);
    void setNativeMenuBar(bool native);
    [[nodiscard]] bool isNativeMenuBar() const {
        return native_;
    }
    [[nodiscard]] QList<QAction*> actions() const;
    void setVisible(bool visible) override;

    [[nodiscard]] QVariantList menus() const;
    [[nodiscard]] int openIndex() const {
        return open_index_;
    }

    Q_INVOKABLE void openMenu(int index, bool keyboard = false);
    Q_INVOKABLE void hoverMenu(int index);
    Q_INVOKABLE void setItemGeometry(int index, qreal x, qreal width);

signals:
    void menusChanged();
    void openIndexChanged();
    void hovered(QAction* action);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void Track(QAction* action);
    void ExposeShortcuts(QMenu* menu);
    void SyncNativeBar();
    [[nodiscard]] int ItemAt(const QPoint& global_pos) const;
    void Step(int direction);
    [[nodiscard]] int VisibleIndex(int index, int direction) const;

    QList<QPointer<QAction>> actions_;
    QSet<QObject*> tracked_menus_;
    QList<QRect> item_geometry_;
    QPointer<QmlMenuPopup> popup_;
    QPointer<QMenuBar> native_bar_;
    SettingsTheme* theme_;
    int open_index_{-1};
    bool native_{};
};
