// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>

class SoftwareKeyboardUiTest : public QObject {
    Q_OBJECT

private slots:
    void tableHasEveryLayoutAndKey();
    void normalTypingAndSubmit();
    void shiftIsOneShotUntilCapsLock();
    void disabledKeysAreSkipped();
    void numberPadOptionalKeys();
    void inlineEditsReportReplies();
    void qmlLoadsAndDrawsKeys();
};
