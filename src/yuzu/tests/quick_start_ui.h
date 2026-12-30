// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>

class QuickStartUiTest : public QObject {
    Q_OBJECT

private slots:
    void dialogLoadsQmlWizard();
    void controllerIconsAndAccessibility();
    void wizardAppliesSettingsAndNavigates();
    void unchangedControllerIsNotApplied();
    void importShowsBusyAndErrorStates();
    void cancelRestoresThemePreview();
    void gamesRefreshShowsScanningAndResults();
    void configReloadReplacesListValues();
    void themePreviewsApplyAcrossThemes();
    void paletteContrastMeetsWcagAA();
};
