// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/util/qml_menu.h"

#include <QAction>
#include <QActionEvent>
#include <QActionGroup>
#include <QApplication>
#include <QQuickWindow>
#include <QFocusEvent>
#include <QEventLoop>
#include <QHash>
#include <QIcon>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QMutex>
#include <QMutexLocker>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QScreen>
#include <QTimer>
#include <QToolTip>
#include <QVariantMap>
#include <QtMath>

#include "yuzu/configuration/settings_theme.h"

namespace {

QMutex icon_mutex;
QHash<QString, QIcon>& IconRegistry() {
    static QHash<QString, QIcon> registry;
    return registry;
}

class MenuIconProvider final : public QQuickImageProvider {
public:
    MenuIconProvider() : QQuickImageProvider{QQuickImageProvider::Pixmap} {}

    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requested) override {
        QIcon icon;
        {
            QMutexLocker lock{&icon_mutex};
            icon = IconRegistry().value(id.section(QLatin1Char('?'), 0, 0));
        }
        const QSize target = requested.isValid() && !requested.isEmpty() ? requested
                                                                          : QSize{16, 16};
        QPixmap pixmap = icon.pixmap(target);
        if (size != nullptr) {
            *size = pixmap.size();
        }
        return pixmap;
    }
};

void InstallEngine(QQuickWidget* view, SettingsTheme* theme, QObject* controller,
                   const QString& controller_name, const QPalette& palette) {
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->setClearColor(Qt::transparent);
    view->setAttribute(Qt::WA_TranslucentBackground);
    QmlMenu::InstallIconProvider(view->engine());
    theme->Update(palette);
    view->rootContext()->setContextProperty(QStringLiteral("theme"), theme);
    view->rootContext()->setContextProperty(controller_name, controller);
}

void PolishTree(QQuickItem* item) {
    if (item == nullptr) {
        return;
    }
    for (QQuickItem* child : item->childItems()) {
        PolishTree(child);
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 3, 0)
    item->ensurePolished();
#endif
}

QRect AvailableGeometry(const QPoint& global_pos) {
    if (QScreen* screen = QGuiApplication::screenAt(global_pos)) {
        return screen->availableGeometry();
    }
    if (QScreen* screen = QGuiApplication::primaryScreen()) {
        return screen->availableGeometry();
    }
    return {};
}

}

namespace QmlMenu {

QString DisplayText(const QString& text) {
    QString result;
    result.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] == QLatin1Char('&')) {
            if (i + 1 < text.size() && text[i + 1] == QLatin1Char('&')) {
                result.append(QLatin1Char('&'));
                ++i;
            }
            continue;
        }
        result.append(text[i]);
    }
    const qsizetype tab = result.indexOf(QLatin1Char('\t'));
    return tab >= 0 ? result.left(tab) : result;
}

QChar Mnemonic(const QString& text) {
    for (qsizetype i = 0; i + 1 < text.size(); ++i) {
        if (text[i] != QLatin1Char('&')) {
            continue;
        }
        if (text[i + 1] == QLatin1Char('&')) {
            ++i;
            continue;
        }
        return text[i + 1].toLower();
    }
    return {};
}

QString IconSource(const QIcon& icon) {
    if (icon.isNull()) {
        return {};
    }
    const QString key = QString::number(icon.cacheKey());
    {
        QMutexLocker lock{&icon_mutex};
        IconRegistry().insert(key, icon);
    }
    return QStringLiteral("image://menuicon/") + key;
}

void InstallIconProvider(QQmlEngine* engine) {
    engine->addImageProvider(QStringLiteral("menuicon"), new MenuIconProvider);
}

QVariantList Entries(const QList<QAction*>& actions) {
    QVariantList entries;
    for (QAction* action : actions) {
        if (!action->isVisible()) {
            continue;
        }
        if (action->isSeparator()) {
            entries.push_back(QVariantMap{
                {QStringLiteral("separator"), true},
                {QStringLiteral("text"), QString{}},
                {QStringLiteral("mnemonic"), QString{}},
                {QStringLiteral("shortcut"), QString{}},
                {QStringLiteral("enabled"), false},
                {QStringLiteral("checkable"), false},
                {QStringLiteral("checked"), false},
                {QStringLiteral("radio"), false},
                {QStringLiteral("hasSubmenu"), false},
                {QStringLiteral("icon"), QString{}},
                {QStringLiteral("toolTip"), QString{}},
            });
            continue;
        }
        const QActionGroup* group = action->actionGroup();
        const QString shortcut = action->shortcut().toString(QKeySequence::NativeText);
        entries.push_back(QVariantMap{
            {QStringLiteral("separator"), false},
            {QStringLiteral("text"), DisplayText(action->text())},
            {QStringLiteral("mnemonic"), QString{Mnemonic(action->text())}},
            {QStringLiteral("shortcut"), shortcut},
            {QStringLiteral("enabled"), action->isEnabled()},
            {QStringLiteral("checkable"), action->isCheckable()},
            {QStringLiteral("checked"), action->isChecked()},
            {QStringLiteral("radio"), group != nullptr && group->isExclusive()},
            {QStringLiteral("hasSubmenu"), action->menu<QMenu*>() != nullptr},
            {QStringLiteral("icon"),
             action->isIconVisibleInMenu() ? IconSource(action->icon()) : QString{}},
            {QStringLiteral("toolTip"), action->toolTip() != DisplayText(action->text())
                                            ? action->toolTip()
                                            : QString{}},
        });
    }
    return entries;
}

QAction* Exec(QMenu* menu, const QPoint& global_pos, QWidget* parent) {
    if (menu == nullptr || menu->actions().isEmpty()) {
        return nullptr;
    }
    QWidget* host = parent != nullptr ? parent : menu->parentWidget();
    if (host == nullptr) {
        host = QApplication::activeWindow();
    }
    QmlMenuPopup popup{menu, host};
    QEventLoop loop;
    QPointer<QAction> chosen;
    QObject::connect(&popup, &QmlMenuPopup::triggered, &loop,
                     [&chosen](QAction* action) { chosen = action; });
    QObject::connect(&popup, &QmlMenuPopup::closed, &loop, &QEventLoop::quit);
    popup.PopupAt(global_pos);
    if (popup.isVisible()) {
        loop.exec();
    }
    popup.FirePending();
    return chosen.data();
}

}

QmlMenuPopup::QmlMenuPopup(QMenu* menu, QWidget* parent, QmlMenuPopup* parent_popup)
    : QQuickWidget{parent}, menu_{menu}, parent_popup_{parent_popup},
      theme_{new SettingsTheme{this}} {
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setObjectName(QStringLiteral("qmlMenuPopup"));
    setMouseTracking(true);
    InstallEngine(this, theme_, this, QStringLiteral("popup"),
                  parent != nullptr ? parent->palette() : qApp->palette());
    setSource(QUrl{QStringLiteral("qrc:/qml/MenuPopup.qml")});
    child_timer_.setSingleShot(true);
    child_timer_.setInterval(180);
    connect(&child_timer_, &QTimer::timeout, this, &QmlMenuPopup::ApplyPendingChild);
}

QmlMenuPopup::~QmlMenuPopup() {
    CloseChild();
}

bool QmlMenuPopup::showToolTips() const {
    return menu_ && menu_->toolTipsVisible();
}

void QmlMenuPopup::setCurrentIndex(int index) {
    if (index == current_index_) {
        return;
    }
    current_index_ = index;
    emit currentIndexChanged();
}

QAction* QmlMenuPopup::ActionAt(int index) const {
    if (index < 0 || index >= actions_.size()) {
        return nullptr;
    }
    return actions_[index].data();
}

void QmlMenuPopup::Rebuild() {
    actions_.clear();
    QList<QAction*> visible;
    if (menu_) {
        for (QAction* action : menu_->actions()) {
            if (action->isVisible()) {
                visible.push_back(action);
                actions_.push_back(action);
            }
        }
    }
    entries_ = QmlMenu::Entries(visible);
    current_index_ = -1;
    emit entriesChanged();
    emit currentIndexChanged();
}

void QmlMenuPopup::FitToContent() {
    if (QQuickItem* root = rootObject()) {
        PolishTree(root);
        resize(qMax(1, qCeil(root->implicitWidth())), qMax(1, qCeil(root->implicitHeight())));
    }
}

void QmlMenuPopup::Place(const QPoint& global_pos, const QRect& avoid) {
    const QRect screen = AvailableGeometry(global_pos);
    QPoint pos = global_pos;
    if (!screen.isNull()) {
        if (pos.x() + width() > screen.right()) {
            pos.setX(avoid.isNull() ? screen.right() - width() : avoid.left() - width());
        }
        if (pos.y() + height() > screen.bottom()) {
            pos.setY(qMax(screen.top(), screen.bottom() - height()));
        }
        pos.setX(qMax(screen.left(), pos.x()));
    }
    move(pos);
}

void QmlMenuPopup::PopupAt(const QPoint& global_pos, bool keyboard) {
    if (!menu_) {
        return;
    }
    emit menu_->aboutToShow();
    Rebuild();
    FitToContent();
    Place(global_pos, {});
    show();
    activateWindow();
    setFocus(Qt::PopupFocusReason);
    if (keyboard) {
        moveCurrent(1);
    }
}

void QmlMenuPopup::PopupBeside(const QRect& global_anchor, bool keyboard) {
    if (!menu_) {
        return;
    }
    emit menu_->aboutToShow();
    Rebuild();
    FitToContent();
    Place(global_anchor.topRight(), global_anchor);
    show();
    setFocus(Qt::PopupFocusReason);
    if (keyboard) {
        moveCurrent(1);
    }
}

QmlMenuPopup* QmlMenuPopup::Root() {
    QmlMenuPopup* popup = this;
    while (popup->parent_popup_ != nullptr) {
        popup = popup->parent_popup_;
    }
    return popup;
}

void QmlMenuPopup::activate(int index) {
    QAction* action = ActionAt(index);
    if (action == nullptr || action->isSeparator() || !action->isEnabled()) {
        return;
    }
    if (action->menu<QMenu*>() != nullptr) {
        return;
    }
    QmlMenuPopup* root = Root();
    root->pending_ = action;
    root->pending_chain_.clear();
    for (QmlMenuPopup* popup = this; popup != nullptr; popup = popup->parent_popup_) {
        root->pending_chain_.push_back(popup->menu_);
    }
    emit root->triggered(action);
    closeAll();
}

static bool QtNotifies(const QMenu* leaf, const QMenu* ancestor) {
    for (QWidget* widget = leaf != nullptr ? leaf->parentWidget() : nullptr;
         qobject_cast<QMenu*>(widget) != nullptr; widget = widget->parentWidget()) {
        if (widget == ancestor) {
            return true;
        }
    }
    return false;
}

void QmlMenuPopup::FirePending() {
    const QPointer<QAction> action = pending_;
    const QList<QPointer<QMenu>> chain = pending_chain_;
    pending_.clear();
    pending_chain_.clear();
    if (!action) {
        return;
    }
    action->activate(QAction::Trigger);
    for (qsizetype i = 1; i < chain.size(); ++i) {
        if (chain[i] && action && !QtNotifies(chain.front(), chain[i])) {
            emit chain[i]->triggered(action);
        }
    }
}

void QmlMenuPopup::hoverEntry(int index, qreal item_y, qreal item_height) {
    setCurrentIndex(index);
    QAction* action = ActionAt(index);
    const bool has_submenu =
        action != nullptr && action->menu<QMenu*>() != nullptr && action->isEnabled();
    if (child_ && child_index_ != index) {
        pending_child_index_ = index;
        pending_child_y_ = item_y;
        pending_child_height_ = item_height;
        child_timer_.start();
    } else if (has_submenu) {
        child_timer_.stop();
        pending_child_index_ = -1;
        openSubmenu(index, item_y, item_height, false);
    } else {
        child_timer_.stop();
        pending_child_index_ = -1;
        if (child_) {
            CloseChild();
        }
    }
    if (action != nullptr && showToolTips() && !action->toolTip().isEmpty() &&
        action->toolTip() != QmlMenu::DisplayText(action->text())) {
        QToolTip::showText(QCursor::pos(), action->toolTip(), this);
    } else {
        QToolTip::hideText();
    }
    if (action != nullptr) {
        emit action->hovered();
        if (menu_) {
            emit menu_->hovered(action);
        }
    }
}

void QmlMenuPopup::openSubmenu(int index, qreal item_y, qreal item_height, bool keyboard) {
    QAction* action = ActionAt(index);
    QMenu* submenu = action != nullptr ? action->menu<QMenu*>() : nullptr;
    if (submenu == nullptr || !action->isEnabled()) {
        return;
    }
    child_timer_.stop();
    pending_child_index_ = -1;
    if (child_ && child_index_ == index) {
        if (keyboard) {
            child_->setFocus(Qt::PopupFocusReason);
            child_->moveCurrent(1);
        }
        return;
    }
    CloseChild();
    setCurrentIndex(index);
    child_ = new QmlMenuPopup(submenu, this, this);
    child_index_ = index;
    const QPoint top_left = mapToGlobal(QPoint{0, qRound(item_y)});
    child_->PopupBeside(QRect{top_left, QSize{width(), qRound(item_height)}}, keyboard);
}

void QmlMenuPopup::CloseChild() {
    child_timer_.stop();
    pending_child_index_ = -1;
    if (child_) {
        QmlMenuPopup* child = child_;
        child_.clear();
        child_index_ = -1;
        child->close();
        child->deleteLater();
    }
}

void QmlMenuPopup::CancelPendingChild() {
    if (!child_timer_.isActive()) {
        return;
    }
    child_timer_.stop();
    pending_child_index_ = -1;
    if (child_ && child_index_ >= 0) {
        setCurrentIndex(child_index_);
    }
}

void QmlMenuPopup::ApplyPendingChild() {
    const int index = pending_child_index_;
    const qreal item_y = pending_child_y_;
    const qreal item_height = pending_child_height_;
    pending_child_index_ = -1;
    if (index < 0) {
        return;
    }
    QAction* action = ActionAt(index);
    if (action != nullptr && action->menu<QMenu*>() != nullptr && action->isEnabled()) {
        openSubmenu(index, item_y, item_height, false);
    } else {
        CloseChild();
    }
}

void QmlMenuPopup::moveCurrent(int step) {
    const int count = static_cast<int>(entries_.size());
    if (count == 0) {
        return;
    }
    int index = current_index_;
    for (int i = 0; i < count; ++i) {
        index = (index + step + count) % count;
        if (index < 0) {
            index = 0;
        }
        const QVariantMap entry = entries_[index].toMap();
        if (!entry.value(QStringLiteral("separator")).toBool() &&
            entry.value(QStringLiteral("enabled")).toBool()) {
            setCurrentIndex(index);
            return;
        }
    }
}

void QmlMenuPopup::closeLevel() {
    if (parent_popup_ != nullptr) {
        QmlMenuPopup* parent = parent_popup_;
        parent->CloseChild();
        parent->setFocus(Qt::PopupFocusReason);
        return;
    }
    closeAll();
}

void QmlMenuPopup::closeAll() {
    QmlMenuPopup* root = Root();
    root->closing_ = true;
    root->close();
}

void QmlMenuPopup::stepLeft() {
    if (parent_popup_ != nullptr) {
        closeLevel();
        return;
    }
    if (step_menu_bar) {
        step_menu_bar(-1);
    }
}

void QmlMenuPopup::stepRight(qreal item_y, qreal item_height) {
    QAction* action = ActionAt(current_index_);
    if (action != nullptr && action->menu<QMenu*>() != nullptr) {
        openSubmenu(current_index_, item_y, item_height, true);
        return;
    }
    QmlMenuPopup* root = Root();
    if (root->step_menu_bar) {
        root->step_menu_bar(1);
    }
}

bool QmlMenuPopup::activateMnemonic(const QString& key) {
    if (key.isEmpty()) {
        return false;
    }
    const QString wanted = key.left(1).toLower();
    for (int i = 0; i < entries_.size(); ++i) {
        const QVariantMap entry = entries_[i].toMap();
        if (entry.value(QStringLiteral("mnemonic")).toString() == wanted &&
            entry.value(QStringLiteral("enabled")).toBool()) {
            setCurrentIndex(i);
            QAction* action = ActionAt(i);
            if (action != nullptr && action->menu<QMenu*>() != nullptr) {
                if (QQuickItem* root = rootObject()) {
                    QMetaObject::invokeMethod(root, "openCurrent");
                }
            } else {
                activate(i);
            }
            return true;
        }
    }
    return false;
}

void QmlMenuPopup::enterEvent(QEnterEvent* event) {
    if (parent_popup_ != nullptr) {
        parent_popup_->CancelPendingChild();
    }
    QQuickWidget::enterEvent(event);
}

void QmlMenuPopup::hideEvent(QHideEvent* event) {
    CloseChild();
    QToolTip::hideText();
    if (menu_) {
        emit menu_->aboutToHide();
    }
    QQuickWidget::hideEvent(event);
    emit closed();
}

void QmlMenuPopup::keyPressEvent(QKeyEvent* event) {
    if (quickWindow()->activeFocusItem() == nullptr) {
        QFocusEvent focus{QEvent::FocusIn, Qt::PopupFocusReason};
        QQuickWidget::focusInEvent(&focus);
    }
    QQuickWidget::keyPressEvent(event);
}

void QmlMenuPopup::mouseMoveEvent(QMouseEvent* event) {
    const QPoint global = event->globalPosition().toPoint();
    if (!rect().contains(event->position().toPoint())) {
        for (QmlMenuPopup* popup = parent_popup_; popup != nullptr;
             popup = popup->parent_popup_) {
            if (popup->geometry().contains(global)) {
                QMouseEvent forwarded{QEvent::MouseMove, popup->mapFromGlobal(global), global,
                                      event->button(), event->buttons(), event->modifiers()};
                QCoreApplication::sendEvent(popup, &forwarded);
                return;
            }
        }
        QmlMenuPopup* root = Root();
        if (root->outside_move) {
            root->outside_move(global);
        }
    } else if (parent_popup_ != nullptr) {
        parent_popup_->CancelPendingChild();
    }
    QQuickWidget::mouseMoveEvent(event);
}

void QmlMenuPopup::mousePressEvent(QMouseEvent* event) {
    if (rect().contains(event->position().toPoint())) {
        if (parent_popup_ != nullptr) {
            parent_popup_->CancelPendingChild();
        }
        QQuickWidget::mousePressEvent(event);
        return;
    }
    const QPoint global = event->globalPosition().toPoint();
    for (QmlMenuPopup* popup = parent_popup_; popup != nullptr; popup = popup->parent_popup_) {
        if (popup->geometry().contains(global)) {
            popup->CloseChild();
            popup->setFocus(Qt::PopupFocusReason);
            QMouseEvent forwarded{event->type(), popup->mapFromGlobal(event->globalPosition()),
                                  event->globalPosition(), event->button(), event->buttons(),
                                  event->modifiers(), event->pointingDevice()};
            forwarded.setTimestamp(event->timestamp());
            QCoreApplication::sendEvent(popup, &forwarded);
            return;
        }
    }
    QmlMenuPopup* root = Root();
    const auto press = root->outside_press;
    closeAll();
    if (press) {
        press(global);
    }
}

QmlMenuBar::QmlMenuBar(QWidget* parent) : QQuickWidget{parent}, theme_{new SettingsTheme{this}} {
    setObjectName(QStringLiteral("menubar"));
#ifdef Q_OS_MACOS
    native_ = true;
#endif
    InstallEngine(this, theme_, this, QStringLiteral("menuBar"),
                  parent != nullptr ? parent->palette() : qApp->palette());
    setSource(QUrl{QStringLiteral("qrc:/qml/MenuBar.qml")});
    if (QQuickItem* root = rootObject()) {
        setFixedHeight(qCeil(root->implicitHeight()));
    }
    qApp->installEventFilter(this);
}

QmlMenuBar::~QmlMenuBar() {
    qApp->removeEventFilter(this);
    if (popup_) {
        popup_->outside_move = {};
        popup_->outside_press = {};
        popup_->step_menu_bar = {};
        delete popup_.data();
    }
    delete native_bar_.data();
}

QMenu* QmlMenuBar::addMenu(QMenu* menu) {
    Track(menu->menuAction());
    ExposeShortcuts(menu);
    return menu;
}

void QmlMenuBar::addAction(QAction* action) {
    Track(action);
    if (QWidget* top = window()) {
        top->addAction(action);
    }
}

void QmlMenuBar::removeAction(QAction* action) {
    actions_.removeAll(action);
    disconnect(action, nullptr, this, nullptr);
    item_geometry_.resize(actions_.size());
    SyncNativeBar();
    emit menusChanged();
}

QList<QAction*> QmlMenuBar::actions() const {
    QList<QAction*> list;
    for (const QPointer<QAction>& action : actions_) {
        if (action) {
            list.push_back(action.data());
        }
    }
    return list;
}

void QmlMenuBar::Track(QAction* action) {
    actions_.push_back(action);
    item_geometry_.resize(actions_.size());
    connect(action, &QAction::changed, this, &QmlMenuBar::menusChanged);
    connect(action, &QObject::destroyed, this, [this] {
        actions_.removeAll(nullptr);
        item_geometry_.resize(actions_.size());
        emit menusChanged();
    });
    SyncNativeBar();
    emit menusChanged();
}

void QmlMenuBar::ExposeShortcuts(QMenu* menu) {
    if (menu == nullptr) {
        return;
    }
    if (!tracked_menus_.contains(menu)) {
        tracked_menus_.insert(menu);
        connect(menu, &QObject::destroyed, this,
                [this](QObject* object) { tracked_menus_.remove(object); });
    }
    QWidget* top = window();
    for (QAction* action : menu->actions()) {
        if (QMenu* submenu = action->menu<QMenu*>()) {
            ExposeShortcuts(submenu);
        } else if (top != nullptr && !action->isSeparator()) {
            top->addAction(action);
        }
    }
}

void QmlMenuBar::setNativeMenuBar(bool native) {
    native_ = native;
    SyncNativeBar();
    setVisible(isVisibleTo(parentWidget()) || native_);
}

void QmlMenuBar::SyncNativeBar() {
#ifdef Q_OS_MACOS
    if (!native_) {
        delete native_bar_.data();
        return;
    }
    if (!native_bar_) {
        native_bar_ = new QMenuBar(nullptr);
    }
    native_bar_->clear();
    for (const QPointer<QAction>& action : actions_) {
        if (action) {
            native_bar_->addAction(action.data());
        }
    }
#endif
}

void QmlMenuBar::setVisible(bool visible) {
    QQuickWidget::setVisible(visible && !native_);
}

QVariantList QmlMenuBar::menus() const {
    QVariantList list;
    for (const QPointer<QAction>& action : actions_) {
        if (!action) {
            continue;
        }
        list.push_back(QVariantMap{
            {QStringLiteral("text"), QmlMenu::DisplayText(action->text())},
            {QStringLiteral("enabled"), action->isEnabled()},
            {QStringLiteral("visible"), action->isVisible()},
        });
    }
    return list;
}

void QmlMenuBar::setItemGeometry(int index, qreal x, qreal width) {
    if (index < 0 || index >= item_geometry_.size()) {
        return;
    }
    item_geometry_[index] = QRect{qRound(x), 0, qRound(width), height()};
}

int QmlMenuBar::ItemAt(const QPoint& global_pos) const {
    const QPoint local = mapFromGlobal(global_pos);
    for (int i = 0; i < item_geometry_.size(); ++i) {
        if (item_geometry_[i].contains(local) && actions_[i] && actions_[i]->isVisible()) {
            return i;
        }
    }
    return -1;
}

void QmlMenuBar::openMenu(int index, bool keyboard) {
    if (index < 0 || index >= actions_.size() || !actions_[index]) {
        return;
    }
    QAction* action = actions_[index];
    if (!action->isEnabled() || !action->isVisible()) {
        return;
    }
    if (popup_) {
        QmlMenuPopup* old = popup_;
        popup_.clear();
        old->outside_press = {};
        old->closeAll();
    }
    QMenu* menu = action->menu<QMenu*>();
    if (menu == nullptr) {
        action->activate(QAction::Trigger);
        return;
    }
    auto* popup = new QmlMenuPopup(menu, this);
    popup_ = popup;
    popup->outside_move = [this](const QPoint& global) {
        const int item = ItemAt(global);
        if (item >= 0 && item != open_index_) {
            QTimer::singleShot(0, this, [this, item] { openMenu(item); });
        }
    };
    popup->outside_press = [this](const QPoint& global) {
        const int item = ItemAt(global);
        if (item >= 0 && item != open_index_) {
            QTimer::singleShot(0, this, [this, item] { openMenu(item); });
            return true;
        }
        return false;
    };
    popup->step_menu_bar = [this](int direction) { Step(direction); };
    connect(popup, &QmlMenuPopup::closed, this, [this, popup] {
        if (popup_ == popup) {
            popup_.clear();
            open_index_ = -1;
            emit openIndexChanged();
        }
        QTimer::singleShot(0, popup, [popup] {
            popup->FirePending();
            popup->deleteLater();
        });
    });
    open_index_ = index;
    emit openIndexChanged();
    const QRect item = item_geometry_.value(index);
    popup->PopupAt(mapToGlobal(QPoint{item.x(), height()}), keyboard);
}

void QmlMenuBar::hoverMenu(int index) {
    if (index >= 0 && index < actions_.size() && actions_[index]) {
        emit hovered(actions_[index]);
    }
    if (popup_ && index != open_index_) {
        openMenu(index);
    }
}

int QmlMenuBar::VisibleIndex(int index, int direction) const {
    const int count = static_cast<int>(actions_.size());
    for (int i = 0; i < count; ++i) {
        index = (index + direction + count) % count;
        if (actions_[index] && actions_[index]->isVisible() && actions_[index]->isEnabled()) {
            return index;
        }
    }
    return -1;
}

void QmlMenuBar::Step(int direction) {
    const int next = VisibleIndex(open_index_, direction);
    if (next >= 0) {
        QTimer::singleShot(0, this, [this, next] { openMenu(next, true); });
    }
}

bool QmlMenuBar::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::ActionAdded) {
        if (tracked_menus_.contains(watched)) {
            auto* added = static_cast<QActionEvent*>(event)->action();
            if (QMenu* submenu = added->menu<QMenu*>()) {
                ExposeShortcuts(submenu);
            } else if (QWidget* top = window(); top != nullptr && !added->isSeparator()) {
                top->addAction(added);
            }
        }
        return QQuickWidget::eventFilter(watched, event);
    }
    if (event->type() != QEvent::KeyPress || native_ || popup_ || !isVisible()) {
        return QQuickWidget::eventFilter(watched, event);
    }
    auto* key_event = static_cast<QKeyEvent*>(event);
    if (key_event->modifiers() != Qt::AltModifier || key_event->text().isEmpty() ||
        QApplication::activeWindow() != window() || QApplication::activePopupWidget() != nullptr ||
        QApplication::activeModalWidget() != nullptr) {
        return QQuickWidget::eventFilter(watched, event);
    }
    const QString wanted = key_event->text().left(1).toLower();
    for (int i = 0; i < actions_.size(); ++i) {
        if (actions_[i] && actions_[i]->isVisible() && actions_[i]->isEnabled() &&
            QString{QmlMenu::Mnemonic(actions_[i]->text())} == wanted) {
            openMenu(i, true);
            return true;
        }
    }
    return QQuickWidget::eventFilter(watched, event);
}

void QmlMenuBar::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        emit menusChanged();
    } else if (event->type() == QEvent::PaletteChange) {
        theme_->Update(palette());
    }
    QQuickWidget::changeEvent(event);
}
