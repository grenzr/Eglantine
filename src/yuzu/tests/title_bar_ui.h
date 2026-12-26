// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>

class TitleBarUiTest : public QObject {
    Q_OBJECT

private slots:
    void titleFollowsWindowTitle();
    void windowButtonsAreAccessible();
    void maximizeButtonReflectsWindowState();
    void closeButtonClosesWindow();
    void titleBarRendersInEveryTheme();
    void titleBarThemeFollowsPaletteChange();
    void dialogGetsCustomDecoration();
    void fixedSizeDialogGrowsForTitleBar();
    void framelessAndSkippedWindowsKeepNativeDecoration();
    void decoratedDialogClosesFromTitleBar();
    void roundedCornersFollowTheme();
    void resizeBeforeShowKeepsNativeWindow();
    void titleBarButtonsAreNotCaption();
    void modalDialogResizesFromEdge();
};
