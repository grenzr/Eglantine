// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <QFutureWatcher>
#include <QObject>
#include <QString>
#include "common/settings_enums.h"
#include "frontend_common/update_checker.h"

class QWidget;

class UpdateSettingsPanel : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool checking READ checking NOTIFY changed)

public:
    struct Choice {
        Settings::UpdateChannel channel;
        Settings::UpdateVariant variant;
    };

    explicit UpdateSettingsPanel(std::function<Choice()> choice, QWidget* owner);
    ~UpdateSettingsPanel() override;

    [[nodiscard]] QString status() const {
        return m_status;
    }
    [[nodiscard]] bool checking() const {
        return m_checking;
    }

    Q_INVOKABLE void checkForUpdates();

signals:
    void changed();

private:
    void OnChecked();
    void SetStatus(const QString& status);

    std::function<Choice()> m_choice;
    QWidget* m_owner;
    QString m_status;
    bool m_checking{};

    QFutureWatcher<UpdateChecker::CheckResult> m_check_watcher;
    Settings::UpdateChannel m_checked_channel{Settings::UpdateChannel::Stable};
};
