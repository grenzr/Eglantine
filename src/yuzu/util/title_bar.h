// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QPoint>
#include <QQuickWidget>
#include <QString>

class QEvent;
class QWidget;
class SettingsTheme;

inline constexpr int TitleBarCornerRadius = 8;

class TitleBarController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(bool maximized READ maximized NOTIFY changed)
    Q_PROPERTY(bool hasWindowIcon READ hasWindowIcon NOTIFY changed)
    Q_PROPERTY(bool canMinimize READ canMinimize CONSTANT)
    Q_PROPERTY(bool canMaximize READ canMaximize CONSTANT)
    Q_PROPERTY(bool canClose READ canClose CONSTANT)

public:
    explicit TitleBarController(QWidget* window, QObject* parent = nullptr);

    [[nodiscard]] QString title() const;
    [[nodiscard]] bool maximized() const;
    [[nodiscard]] bool hasWindowIcon() const;
    [[nodiscard]] bool canMinimize() const;
    [[nodiscard]] bool canMaximize() const;
    [[nodiscard]] bool canClose() const;

    Q_INVOKABLE void minimize();
    Q_INVOKABLE void toggleMaximize();
    Q_INVOKABLE void close();
    Q_INVOKABLE void startMove();

    void NotifyChanged();

signals:
    void changed();

private:
    QWidget* window_;
};

class TitleBar : public QQuickWidget {
    Q_OBJECT

public:
    explicit TitleBar(QWidget* window, QWidget* parent = nullptr);

    void RefreshTheme();
    [[nodiscard]] bool IsCaptionPoint(const QPoint& position) const;
    [[nodiscard]] TitleBarController* Controller() const {
        return controller_;
    }

protected:
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QWidget* window_;
    SettingsTheme* theme_;
    TitleBarController* controller_;
};
