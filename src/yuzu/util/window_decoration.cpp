// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/util/window_decoration.h"

#include <QApplication>
#include <QColorDialog>
#include <QCursor>
#include <QDialog>
#include <QDockWidget>
#include <QFileDialog>
#include <QFontDialog>
#include <QLayout>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRegion>
#include <QVariant>
#include <QWidget>
#include <QWindow>

#include "qt_common/config/uisettings.h"
#include "yuzu/util/title_bar.h"

#ifdef _WIN32
#include <dwmapi.h>
#include <windows.h>
#ifdef _MSC_VER
#pragma comment(lib, "Dwmapi.lib")
#endif
#endif

namespace {
constexpr char DecorationProperty[] = "eglantineWindowDecoration";
constexpr char NativeFrameProperty[] = "eglantineNativeFrameHwnd";
constexpr char BackgroundName[] = "windowRoundedBackground";
constexpr int WindowResizeMargin = 5;
constexpr int DwmWindowCornerPreference = 33;
constexpr int DwmWindowBorderColor = 34;
constexpr int DwmRoundCorner = 2;
constexpr int DwmDoNotRoundCorner = 1;
constexpr unsigned long DwmColorDefault = 0xFFFFFFFFUL;
constexpr unsigned long DwmColorNone = 0xFFFFFFFEUL;

bool resize_cursor_active{};

bool CanResizeHorizontally(const QWidget* window) {
    return !window->windowFlags().testFlag(Qt::MSWindowsFixedSizeDialogHint) &&
           window->minimumWidth() != window->maximumWidth();
}

bool CanResizeVertically(const QWidget* window) {
    return !window->windowFlags().testFlag(Qt::MSWindowsFixedSizeDialogHint) &&
           window->minimumHeight() != window->maximumHeight();
}

#ifdef _WIN32
int NativeResizeBorderThickness(HWND hwnd) {
    const UINT dpi = GetDpiForWindow(hwnd);
    return GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) +
           GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}
#endif

int ResizeMarginAt(const QWidget* window) {
    Q_UNUSED(window);
#ifdef _WIN32
    const WId id = window->internalWinId();
    if (id != 0) {
        const HWND hwnd = reinterpret_cast<HWND>(id);
        if (IsWindow(hwnd)) {
            const int physical = NativeResizeBorderThickness(hwnd);
            const qreal scale = window->devicePixelRatioF();
            if (scale > 0.0) {
                return qMax(WindowResizeMargin, qRound(physical / scale));
            }
            return qMax(WindowResizeMargin, physical);
        }
    }
#endif
    return WindowResizeMargin;
}

bool UsesClientSideRoundedCorners() {
    return QGuiApplication::platformName().startsWith(QStringLiteral("wayland"));
}

class RoundedWindowBackground final : public QWidget {
public:
    explicit RoundedWindowBackground(QWidget* window) : QWidget{window}, window{window} {
        setObjectName(QString::fromLatin1(BackgroundName));
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        window->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == window && event->type() == QEvent::Resize) {
            setGeometry(window->rect());
        }
        return QWidget::eventFilter(watched, event);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const bool rounded = !window->isMaximized() && !window->isFullScreen();
        QPainterPath path;
        if (rounded) {
            const qreal radius = TitleBarCornerRadius;
            const QRectF area = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
            path.moveTo(area.topLeft());
            path.lineTo(area.topRight());
            path.lineTo(area.right(), area.bottom() - radius);
            path.arcTo(QRectF(area.right() - 2 * radius, area.bottom() - 2 * radius,
                             2 * radius, 2 * radius),
                       0, -90);
            path.lineTo(area.left() + radius, area.bottom());
            path.arcTo(QRectF(area.left(), area.bottom() - 2 * radius,
                             2 * radius, 2 * radius),
                       270, -90);
            path.closeSubpath();
        } else {
            path.addRect(QRectF(rect()));
        }
        painter.fillPath(path, palette().color(QPalette::Window));
    }

private:
    QWidget* window;
};
}

namespace WindowChrome {

static Qt::Edges ResizeEdgesAt(const QWidget* window, const QPoint& position, int margin) {
    if (window == nullptr || window->isMaximized() || window->isFullScreen()) {
        return {};
    }
    const QRect area = window->rect();
    if (!area.contains(position)) {
        return {};
    }
    const bool horizontal = CanResizeHorizontally(window);
    const bool vertical = CanResizeVertically(window);
    Qt::Edges edges;
    if (horizontal && position.x() - area.left() < margin) {
        edges |= Qt::LeftEdge;
    }
    if (horizontal && area.right() - position.x() < margin) {
        edges |= Qt::RightEdge;
    }
    if (vertical && position.y() - area.top() < margin) {
        edges |= Qt::TopEdge;
    }
    if (vertical && area.bottom() - position.y() < margin) {
        edges |= Qt::BottomEdge;
    }
    return edges;
}

#ifdef _WIN32
static LRESULT NativeHitTestForEdges(Qt::Edges edges) {
    const bool left = edges.testFlag(Qt::LeftEdge);
    const bool right = edges.testFlag(Qt::RightEdge);
    const bool top = edges.testFlag(Qt::TopEdge);
    const bool bottom = edges.testFlag(Qt::BottomEdge);
    if (left && top) {
        return HTTOPLEFT;
    }
    if (right && top) {
        return HTTOPRIGHT;
    }
    if (left && bottom) {
        return HTBOTTOMLEFT;
    }
    if (right && bottom) {
        return HTBOTTOMRIGHT;
    }
    if (left) {
        return HTLEFT;
    }
    if (right) {
        return HTRIGHT;
    }
    if (top) {
        return HTTOP;
    }
    return HTBOTTOM;
}
#endif

static Qt::CursorShape CursorShapeForEdges(Qt::Edges edges) {
    const bool left = edges.testFlag(Qt::LeftEdge);
    const bool right = edges.testFlag(Qt::RightEdge);
    const bool top = edges.testFlag(Qt::TopEdge);
    const bool bottom = edges.testFlag(Qt::BottomEdge);
    if ((left && top) || (right && bottom)) {
        return Qt::SizeFDiagCursor;
    }
    if ((right && top) || (left && bottom)) {
        return Qt::SizeBDiagCursor;
    }
    if (left || right) {
        return Qt::SizeHorCursor;
    }
    if (top || bottom) {
        return Qt::SizeVerCursor;
    }
    return Qt::ArrowCursor;
}

static void ClearResizeCursor();

static void UpdateResizeCursor(Qt::CursorShape shape) {
    if (shape == Qt::ArrowCursor) {
        ClearResizeCursor();
        return;
    }
    if (!resize_cursor_active) {
        QGuiApplication::setOverrideCursor(shape);
        resize_cursor_active = true;
    } else if (auto* cursor = QGuiApplication::overrideCursor(); cursor && cursor->shape() != shape) {
        QGuiApplication::changeOverrideCursor(shape);
    }
}

static void ClearResizeCursor() {
    if (!resize_cursor_active) {
        return;
    }
    QGuiApplication::restoreOverrideCursor();
    resize_cursor_active = false;
}

bool HandleResizeEvent(QWidget* window, QEvent* event) {
    switch (event->type()) {
    case QEvent::MouseMove: {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->buttons() == Qt::NoButton) {
            UpdateResizeCursor(CursorShapeForEdges(
                ResizeEdgesAt(window, window->mapFromGlobal(mouse->globalPosition().toPoint()),
                              ResizeMarginAt(window))));
        }
        return false;
    }
    case QEvent::MouseButtonPress: {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton) {
            const Qt::Edges edges = ResizeEdgesAt(
                window, window->mapFromGlobal(mouse->globalPosition().toPoint()),
                ResizeMarginAt(window));
            if (edges != Qt::Edges{} && window->windowHandle() &&
                window->windowHandle()->startSystemResize(edges)) {
                ClearResizeCursor();
                return true;
            }
        }
        return false;
    }
    case QEvent::Leave:
    case QEvent::WindowDeactivate:
        ClearResizeCursor();
        return false;
    default:
        return false;
    }
}

void AttachRoundedBackground(QWidget* window) {
    if (window == nullptr) {
        return;
    }
    auto* background = new RoundedWindowBackground(window);
    background->setGeometry(window->rect());
    background->lower();
}

void PrepareWindow(QWidget* window) {
    if (window != nullptr && UsesClientSideRoundedCorners() &&
        UISettings::values.custom_window_decoration.GetValue()) {
        window->setAttribute(Qt::WA_TranslucentBackground, true);
    }
}

void MarkDecorated(QWidget* window) {
    if (window == nullptr) {
        return;
    }
    window->setProperty(DecorationProperty, true);
    PrepareWindow(window);
}

void ApplyNativeFrame(QWidget* window) {
#ifdef _WIN32
    if (window == nullptr || !window->property(DecorationProperty).toBool() ||
        window->isFullScreen()) {
        return;
    }
    const WId id = window->internalWinId();
    if (id == 0) {
        return;
    }
    const HWND hwnd = reinterpret_cast<HWND>(id);
    if (!IsWindow(hwnd)) {
        return;
    }
    RECT client{};
    if (!GetClientRect(hwnd, &client) || client.right <= client.left ||
        client.bottom <= client.top) {
        return;
    }
    POINT client_origin{client.left, client.top};
    ClientToScreen(hwnd, &client_origin);
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    LONG_PTR new_style = style | WS_CAPTION;
    if (CanResizeHorizontally(window) || CanResizeVertically(window)) {
        new_style |= WS_THICKFRAME;
    } else {
        new_style &= ~WS_THICKFRAME;
    }
    const Qt::WindowFlags flags = window->windowFlags();
    if (flags.testFlag(Qt::WindowMinimizeButtonHint)) {
        new_style |= WS_MINIMIZEBOX;
    }
    if (flags.testFlag(Qt::WindowMaximizeButtonHint)) {
        new_style |= WS_MAXIMIZEBOX;
    }
    if (flags.testFlag(Qt::WindowSystemMenuHint)) {
        new_style |= WS_SYSMENU;
    }
    const bool style_changed = new_style != style;
    const qulonglong applied = window->property(NativeFrameProperty).toULongLong();
    if (!style_changed && applied == static_cast<qulonglong>(id)) {
        return;
    }
    if (style_changed) {
        SetWindowLongPtrW(hwnd, GWL_STYLE, new_style);
    }
    window->setProperty(NativeFrameProperty, static_cast<qulonglong>(id));
    SetWindowPos(hwnd, nullptr, client_origin.x, client_origin.y,
                 client.right - client.left, client.bottom - client.top,
                 SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
#else
    Q_UNUSED(window);
#endif
}

void ApplyRoundedCorners(QWidget* window) {
    if (window == nullptr) {
        return;
    }
#ifdef _WIN32
    const WId id = window->internalWinId();
    if (id == 0) {
        return;
    }
    const HWND hwnd = reinterpret_cast<HWND>(id);
    if (!IsWindow(hwnd)) {
        return;
    }
    const bool square = window->isMaximized() || window->isFullScreen();
    const bool decorated = window->property(DecorationProperty).toBool();
    const int preference =
        square ? DwmDoNotRoundCorner : (decorated ? DwmRoundCorner : 0);
    DwmSetWindowAttribute(hwnd, DwmWindowCornerPreference, &preference, sizeof(preference));
    const DWORD border = square ? DwmColorNone : DwmColorDefault;
    DwmSetWindowAttribute(hwnd, DwmWindowBorderColor, &border, sizeof(border));
#else
    if (UsesClientSideRoundedCorners()) {
        window->setAttribute(Qt::WA_TranslucentBackground, true);
        window->update();
        return;
    }
    if (window->isMaximized() || window->isFullScreen()) {
        window->clearMask();
        return;
    }
    QPainterPath path;
    path.addRoundedRect(QRectF(window->rect()), TitleBarCornerRadius, TitleBarCornerRadius);
    window->setMask(QRegion(path.toFillPolygon().toPolygon()));
#endif
}

}

namespace {
int active_decorations{};
constexpr char DecorationActiveProperty[] = "eglantineWindowDecorationActive";
}

WindowDecoration::WindowDecoration(QObject* parent) : QObject{parent} {
    ++active_decorations;
    if (qApp != nullptr) {
        qApp->setProperty(DecorationActiveProperty, true);
    }
    qApp->installEventFilter(this);
#ifdef _WIN32
    qApp->installNativeEventFilter(this);
#endif
}

WindowDecoration::~WindowDecoration() {
    --active_decorations;
    if (active_decorations == 0 && qApp != nullptr) {
        qApp->setProperty(DecorationActiveProperty, false);
    }
#ifdef _WIN32
    if (qApp != nullptr) {
        qApp->removeNativeEventFilter(this);
    }
#endif
}

void WindowDecoration::Install() {
    new WindowDecoration(qApp);
}

bool WindowDecoration::nativeEventFilter(const QByteArray& event_type, void* message,
                                         qintptr* result) {
#ifdef _WIN32
    if (event_type != "windows_generic_MSG" || message == nullptr || result == nullptr) {
        return false;
    }
    auto* msg = static_cast<MSG*>(message);
    if (msg->hwnd == nullptr) {
        return false;
    }
    QWidget* window = QWidget::find(reinterpret_cast<WId>(msg->hwnd));
    if (window == nullptr || !window->property(DecorationProperty).toBool()) {
        return false;
    }
    switch (msg->message) {
    case WM_NCCALCSIZE: {
        if (msg->wParam == 0) {
            return false;
        }
        if (IsZoomed(msg->hwnd) && !window->isFullScreen()) {
            auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam);
            if (params != nullptr) {
                const int border = NativeResizeBorderThickness(msg->hwnd);
                params->rgrc[0].left += border;
                params->rgrc[0].top += border;
                params->rgrc[0].right -= border;
                params->rgrc[0].bottom -= border;
            }
        }
        *result = 0;
        return true;
    }
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(msg->lParam);
        const HMONITOR monitor = MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO monitor_info{};
        monitor_info.cbSize = sizeof(monitor_info);
        if (!GetMonitorInfoW(monitor, &monitor_info)) {
            return false;
        }
        info->ptMaxPosition.x = monitor_info.rcWork.left - monitor_info.rcMonitor.left;
        info->ptMaxPosition.y = monitor_info.rcWork.top - monitor_info.rcMonitor.top;
        info->ptMaxSize.x = monitor_info.rcWork.right - monitor_info.rcWork.left;
        info->ptMaxSize.y = monitor_info.rcWork.bottom - monitor_info.rcWork.top;
        return false;
    }
    case WM_NCHITTEST: {
        if (window->isFullScreen()) {
            *result = HTCLIENT;
            return true;
        }
        const QPoint local_pos = window->mapFromGlobal(QCursor::pos());
        const Qt::Edges edges =
            WindowChrome::ResizeEdgesAt(window, local_pos, ResizeMarginAt(window));
        if (edges != Qt::Edges{}) {
            *result = WindowChrome::NativeHitTestForEdges(edges);
            return true;
        }
        if (auto* title_bar = window->findChild<TitleBar*>(QStringLiteral("titleBar"))) {
            if (title_bar->isVisible()) {
                const QPoint title_origin = title_bar->mapTo(window, QPoint{});
                const QRect title_rect{title_origin, title_bar->size()};
                if (title_rect.contains(local_pos) &&
                    title_bar->IsCaptionPoint(local_pos - title_origin)) {
                    *result = HTCAPTION;
                    return true;
                }
            }
        }
        *result = HTCLIENT;
        return true;
    }
    default:
        return false;
    }
#else
    Q_UNUSED(event_type);
    Q_UNUSED(message);
    Q_UNUSED(result);
    return false;
#endif
}

bool WindowChrome::CanDecorate(QWidget* window) {
    if (window == nullptr || !UISettings::values.custom_window_decoration.GetValue()) {
        return false;
    }
    if (!window->isWindow() || window->property(DecorationProperty).toBool()) {
        return false;
    }
    if (window->testAttribute(Qt::WA_DontShowOnScreen)) {
        return false;
    }
    if (window->property("eglantineSkipWindowDecoration").toBool()) {
        return false;
    }
    const Qt::WindowFlags flags = window->windowFlags();
    if (flags.testFlag(Qt::FramelessWindowHint) || flags.testFlag(Qt::BypassWindowManagerHint) ||
        flags.testFlag(Qt::Popup) || flags.testFlag(Qt::ToolTip) ||
        flags.testFlag(Qt::SplashScreen)) {
        return false;
    }
    const Qt::WindowType type = window->windowType();
    if (type == Qt::Popup || type == Qt::ToolTip || type == Qt::SplashScreen ||
        type == Qt::SubWindow) {
        return false;
    }
    if (window->isFullScreen() || window->layout() == nullptr) {
        return false;
    }
    if (qobject_cast<QMainWindow*>(window) || qobject_cast<QDockWidget*>(window) ||
        qobject_cast<QFileDialog*>(window) || qobject_cast<QColorDialog*>(window) ||
        qobject_cast<QFontDialog*>(window)) {
        return false;
    }
    return true;
}

bool WindowChrome::IsDecorated(const QWidget* window) {
    return window != nullptr && window->property(DecorationProperty).toBool();
}

bool WindowDecoration::CanDecorate(QWidget* window) const {
    return WindowChrome::CanDecorate(window);
}

void WindowDecoration::Decorate(QWidget* window) {
    WindowChrome::MarkDecorated(window);
#ifndef _WIN32
    window->setWindowFlag(Qt::FramelessWindowHint, true);
#endif
    WindowChrome::AttachRoundedBackground(window);
    auto* title_bar = new TitleBar(window, window);
    const int bar_height = title_bar->height();

    QMargins margins = window->layout()->contentsMargins();
    margins.setTop(margins.top() + bar_height);
    margins.setLeft(margins.left() + TitleBarCornerRadius);
    margins.setRight(margins.right() + TitleBarCornerRadius);
    margins.setBottom(margins.bottom() + TitleBarCornerRadius);
    window->layout()->setContentsMargins(margins);

    if (window->height() > 0 && window->minimumHeight() == window->maximumHeight()) {
        window->setMinimumHeight(window->minimumHeight() + bar_height + TitleBarCornerRadius);
        window->setMaximumHeight(window->maximumHeight() + bar_height + TitleBarCornerRadius);
    }
    if (window->width() > 0 && window->minimumWidth() == window->maximumWidth()) {
        window->setMinimumWidth(window->minimumWidth() + 2 * TitleBarCornerRadius);
        window->setMaximumWidth(window->maximumWidth() + 2 * TitleBarCornerRadius);
    }

    UpdateTitleBarGeometry(window);
    WindowChrome::ApplyNativeFrame(window);
    WindowChrome::ApplyRoundedCorners(window);
}

void WindowDecoration::UpdateTitleBarGeometry(QWidget* window) {
    const auto title_bars = window->findChildren<TitleBar*>(QString(), Qt::FindDirectChildrenOnly);
    if (title_bars.isEmpty()) {
        return;
    }
    TitleBar* title_bar = title_bars.first();
    title_bar->setGeometry(0, 0, window->width(), title_bar->height());
    title_bar->raise();
}

bool WindowDecoration::eventFilter(QObject* watched, QEvent* event) {
    auto* widget = qobject_cast<QWidget*>(watched);
    QWidget* window = widget != nullptr ? widget->window() : nullptr;
    if (window != nullptr && decorating_.contains(window)) {
        return QObject::eventFilter(watched, event);
    }
    const bool decorated = window != nullptr && window->property(DecorationProperty).toBool();
    if (decorated && (QApplication::activeModalWidget() == nullptr ||
                      QApplication::activeModalWidget() == window) &&
        WindowChrome::HandleResizeEvent(window, event)) {
        return true;
    }
    switch (event->type()) {
    case QEvent::ChildAdded:
        if (widget != nullptr && widget->isWindow() &&
            !widget->testAttribute(Qt::WA_DontShowOnScreen) &&
            !widget->property("eglantineSkipWindowDecoration").toBool() &&
            (widget->windowType() == Qt::Window || widget->windowType() == Qt::Dialog) &&
            !widget->windowFlags().testFlag(Qt::FramelessWindowHint) &&
            !widget->windowFlags().testFlag(Qt::BypassWindowManagerHint)) {
            WindowChrome::PrepareWindow(widget);
        }
        break;
    case QEvent::Polish:
        if (widget != nullptr) {
            if (decorated) {
                if (widget->isWindow()) {
                    WindowChrome::ApplyNativeFrame(window);
                    WindowChrome::ApplyRoundedCorners(window);
                }
            } else if (CanDecorate(widget)) {
                decorating_.insert(widget);
                Decorate(widget);
                decorating_.remove(widget);
            }
        }
        break;
    case QEvent::Show:
        if (decorated && widget != nullptr && widget->isWindow()) {
            WindowChrome::ApplyNativeFrame(window);
            WindowChrome::ApplyRoundedCorners(window);
        }
        break;
    case QEvent::Resize:
        if (widget != nullptr && !widget->isVisible() && CanDecorate(widget)) {
            widget->setAttribute(Qt::WA_PendingResizeEvent);
            return true;
        }
        if (widget != nullptr && widget->property(DecorationProperty).toBool()) {
            UpdateTitleBarGeometry(widget);
        }
        if (decorated && widget != nullptr && widget == window) {
            WindowChrome::ApplyRoundedCorners(window);
        }
        break;
    case QEvent::WindowStateChange:
        if (decorated && widget != nullptr && widget == window) {
            WindowChrome::ApplyNativeFrame(window);
            WindowChrome::ApplyRoundedCorners(window);
        }
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}
