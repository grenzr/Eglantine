// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>

class HardwareWarningUiTest : public QObject {
    Q_OBJECT

private slots:
    void evaluatesProvisionalHardwareThresholds();
    void dialogWarnsAndContinues();
    void dialogCancelRejectsLaunch();
    void dialogCanSkipFutureWarnings();
    void configSavePersistsSkipHardwareWarning();
};
