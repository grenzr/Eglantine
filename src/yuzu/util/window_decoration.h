// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QSet>

class QWidget;
class QEvent;

namespace WindowChrome {
bool HandleResizeEvent(QWidget* window, QEvent* event);
bool CanDecorate(QWidget* window);
bool IsDecorated(const QWidget* window);
void AttachRoundedBackground(QWidget* window);
void PrepareWindow(QWidget* window);
void MarkDecorated(QWidget* window);
void ApplyNativeFrame(QWidget* window);
void ApplyRoundedCorners(QWidget* window);
}

class WindowDecoration : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT

public:
    explicit WindowDecoration(QObject* parent = nullptr);
    ~WindowDecoration() override;
    static void Install();

    bool nativeEventFilter(const QByteArray& event_type, void* message,
                           qintptr* result) override;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    bool CanDecorate(QWidget* window) const;
    void Decorate(QWidget* window);
    void UpdateTitleBarGeometry(QWidget* window);

    QSet<const QWidget*> decorating_;
};
