// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>

#include <QDialog>

#include "yuzu/quick_start.h"

class QCloseEvent;
class QEvent;
class QQuickWidget;
class QuickStartModel;
class SettingsTheme;

class QuickStartDialog final : public QDialog {
    Q_OBJECT

public:
    explicit QuickStartDialog(QWidget* parent, QuickStartSetup setup);
    ~QuickStartDialog() override;

    void RefreshGames();
    [[nodiscard]] QuickStartResult chosenResult() const;

public slots:
    void reject() override;

protected:
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    std::unique_ptr<QuickStartModel> model;
    SettingsTheme* theme;
    QQuickWidget* view{};
};
