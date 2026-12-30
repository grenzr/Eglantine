// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <QElapsedTimer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include "yuzu/util/qml_dialog.h"

class TesterBuildRunner;

namespace TesterLauncher {
class CallerProcess;
}

class TesterBuildDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString titleText READ titleText NOTIFY stateChanged)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY stateChanged)
    Q_PROPERTY(QString subtitleToolTip READ subtitleToolTip NOTIFY stateChanged)
    Q_PROPERTY(QVariantList stages READ stages NOTIFY stateChanged)
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(int progressValue READ progressValue NOTIFY stateChanged)
    Q_PROPERTY(int progressMaximum READ progressMaximum NOTIFY stateChanged)
    Q_PROPERTY(QString remainingText READ remainingText NOTIFY stateChanged)
    Q_PROPERTY(QString stepText READ stepText NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QString failureTail READ failureTail NOTIFY stateChanged)
    Q_PROPERTY(bool consentVisible READ consentVisible NOTIFY stateChanged)
    Q_PROPERTY(QString consentText READ consentText NOTIFY stateChanged)
    Q_PROPERTY(QString consentItems READ consentItems NOTIFY stateChanged)
    Q_PROPERTY(QString consentCommand READ consentCommand NOTIFY stateChanged)
    Q_PROPERTY(QString acceptLabel READ acceptLabel NOTIFY stateChanged)
    Q_PROPERTY(QString declineLabel READ declineLabel NOTIFY stateChanged)
    Q_PROPERTY(bool autoLaunch READ autoLaunch WRITE setAutoLaunch NOTIFY stateChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY stateChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)
    Q_PROPERTY(bool startEnabled READ startEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool cancelEnabled READ cancelEnabled NOTIFY stateChanged)

public:
    explicit TesterBuildDialog(TesterBuildRunner& runner, qint64 caller_pid = 0,
                               QWidget* parent = nullptr);
    ~TesterBuildDialog() override;

    int ExitCode() const {
        return m_exit_code;
    }

    void reject() override;

    [[nodiscard]] QString titleText() const {
        return m_title;
    }
    [[nodiscard]] QString subtitle() const {
        return m_subtitle;
    }
    [[nodiscard]] QString subtitleToolTip() const {
        return m_subtitle_tip;
    }
    [[nodiscard]] QVariantList stages() const;
    [[nodiscard]] bool running() const {
        return m_running;
    }
    [[nodiscard]] int progressValue() const {
        return m_progress_value;
    }
    [[nodiscard]] int progressMaximum() const {
        return m_progress_max;
    }
    [[nodiscard]] QString remainingText() const {
        return m_remaining;
    }
    [[nodiscard]] QString stepText() const {
        return m_step;
    }
    [[nodiscard]] QString message() const {
        return m_message;
    }
    [[nodiscard]] QString failureTail() const {
        return m_failure_tail;
    }
    [[nodiscard]] bool consentVisible() const {
        return m_consent_visible;
    }
    [[nodiscard]] QString consentText() const {
        return m_consent_text;
    }
    [[nodiscard]] QString consentItems() const {
        return m_consent_items;
    }
    [[nodiscard]] QString consentCommand() const {
        return m_consent_command;
    }
    [[nodiscard]] QString acceptLabel() const {
        return m_accept_label;
    }
    [[nodiscard]] QString declineLabel() const {
        return m_decline_label;
    }
    [[nodiscard]] bool autoLaunch() const {
        return m_auto_launch;
    }
    void setAutoLaunch(bool value);
    [[nodiscard]] bool failed() const;
    [[nodiscard]] bool ready() const {
        return m_ready;
    }
    [[nodiscard]] bool startEnabled() const {
        return m_start_enabled;
    }
    [[nodiscard]] bool cancelEnabled() const {
        return m_cancel_enabled;
    }

    Q_INVOKABLE void respond(bool accepted);
    Q_INVOKABLE void copyCommand();
    Q_INVOKABLE void copyLog();
    Q_INVOKABLE void openLogs();
    Q_INVOKABLE void tryAgain();
    Q_INVOKABLE void startBuilt();
    Q_INVOKABLE void fitHeight(int height);

signals:
    void stateChanged();
    void logAppended(const QString& text);
    void logReplaced(const QString& text);

private:
    void OnFinished(int result, const QString& message);
    void OnConsent(const QStringList& items, const QString& text, const QString& command,
                   const QString& accept_label, const QString& decline_label);
    void FlushLog();
    void UpdateTitle();
    void LaunchBuiltEmulator();

    TesterBuildRunner& m_runner;
    std::unique_ptr<TesterLauncher::CallerProcess> m_caller;

    QString m_title;
    QString m_subtitle;
    QString m_subtitle_tip;
    int m_progress_value{};
    int m_progress_max{};
    QString m_remaining;
    QString m_step;
    QString m_message;
    QString m_failure_tail;
    bool m_consent_visible{};
    QString m_consent_text;
    QString m_consent_items;
    QString m_consent_command;
    QString m_accept_label;
    QString m_decline_label;
    bool m_auto_launch{};
    bool m_ready{};
    bool m_start_enabled{true};
    bool m_cancel_enabled{true};
    QElapsedTimer m_step_timer;
    QStringList m_log_lines;

    QTimer m_caller_wait;
    int m_caller_polls{};

    QString m_name;
    int m_stage{-1};
    int m_result{-1};

    QStringList m_pending;
    QTimer m_flush;
    bool m_running{true};
    int m_exit_code{1};
};
