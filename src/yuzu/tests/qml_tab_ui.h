// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>

class QmlTabUiTest : public QObject {
    Q_OBJECT

private slots:
    void loadsBeforeQuickWidgetShowEvent();
    void opensDuringPreparation();
};
