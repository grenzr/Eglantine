// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QUrl>
#include <QVariantMap>
#include "common/scm_rev.h"
#include "yuzu/updater/child_environment.h"
#include "tester_build_dialog.h"
#include "tester_build_launcher.h"
#include "tester_build_runner.h"

namespace {
constexpr int MaxLogLines = 5000;
constexpr int FailureTailLines = 10;
constexpr int LogTrimSlack = 500;
constexpr int CallerPollMilliseconds = 200;
constexpr int CallerPolls = 60'000 / CallerPollMilliseconds;
constexpr std::string_view MainRepository = "Eglantine-Community/Eglantine";

std::unique_ptr<QSettings> BuilderSettings() {
    const auto root = TesterLauncher::Root();
    if (root.empty()) {
        return nullptr;
    }
    return std::make_unique<QSettings>(
        QString::fromStdString(TesterBuild::PathToUtf8(root / "builder.ini")),
        QSettings::IniFormat);
}

constexpr auto AutoLaunchKey = "auto_launch";

int StageIndex(int stage) {
    switch (stage) {
    case TesterBuildRunner::Downloading:
    case TesterBuildRunner::Fetching:
        return 1;
    case TesterBuildRunner::Building:
        return 2;
    case TesterBuildRunner::Installing:
        return 3;
    default:
        return 0;
    }
}

}

TesterBuildDialog::TesterBuildDialog(TesterBuildRunner& runner, qint64 caller_pid, QWidget* parent)
    : QmlDialog(parent), m_runner(runner),
      m_caller(caller_pid > 0 ? std::make_unique<TesterLauncher::CallerProcess>(caller_pid)
                              : nullptr) {
    setObjectName(QStringLiteral("testerBuildDialog"));
    setWindowTitle(tr("Experimental build"));
    m_title = tr("Experimental build");
    const QString repository = QString::fromUtf8(Common::g_build_auto_update_repo);
    if (repository != QLatin1String(MainRepository.data(), MainRepository.size())) {
        m_subtitle = tr("From %1").arg(repository);
    }
    m_remaining = tr("Working...");
    m_step = tr("Starting...");
    m_step_timer.start();
    if (const auto settings = BuilderSettings()) {
        m_auto_launch = settings->value(QLatin1String(AutoLaunchKey), false).toBool();
    }

    connect(&m_runner, &TesterBuildRunner::StageChanged, this, [this](int stage) {
        m_stage = stage;
        UpdateTitle();
    });
    connect(&m_runner, &TesterBuildRunner::SourceResolved, this, [this](const QString& name) {
        m_name = name;
        UpdateTitle();
    });
    connect(&m_runner, &TesterBuildRunner::CommitResolved, this,
            [this](const QString& sha, const QString& subject) {
                QString text = sha.left(10);
                if (!subject.isEmpty()) {
                    text += QStringLiteral("  ·  ") + subject;
                }
                m_subtitle = text;
                m_subtitle_tip = sha;
                emit stateChanged();
            });
    connect(&m_runner, &TesterBuildRunner::StepStarted, this, [this](const QString& label) {
        m_step = label;
        m_remaining = tr("Working...");
        m_step_timer.restart();
        emit stateChanged();
    });
    connect(&m_runner, &TesterBuildRunner::LogLine, this,
            [this](const QString& line) { m_pending << line; });
    connect(&m_runner, &TesterBuildRunner::Progress, this, [this](int done, int total) {
        m_progress_max = total;
        m_progress_value = done;
        if (total == 0) {
            m_remaining = tr("Working...");
        } else {
            const QString percent = QStringLiteral("%1%").arg(done * 100 / std::max(total, 1));
            const QString left =
                TesterBuildRunner::RemainingText(done, total, m_step_timer.elapsed() / 1000);
            m_remaining =
                left.isEmpty() ? percent : QStringLiteral("%1  ·  %2").arg(percent, left);
        }
        emit stateChanged();
    });
    connect(&m_runner, &TesterBuildRunner::ConsentNeeded, this, &TesterBuildDialog::OnConsent);
    connect(&m_runner, &TesterBuildRunner::Finished, this, &TesterBuildDialog::OnFinished);

    m_caller_wait.setInterval(CallerPollMilliseconds);
    connect(&m_caller_wait, &QTimer::timeout, this, [this] {
        if (!m_caller->Running()) {
            m_caller_wait.stop();
            LaunchBuiltEmulator();
        } else if (++m_caller_polls >= CallerPolls) {
            m_caller_wait.stop();
            m_message = tr("Eglantine is still open. Close it, then press Launch.");
            m_start_enabled = true;
            m_cancel_enabled = true;
            emit stateChanged();
        }
    });

    m_flush.setInterval(150);
    connect(&m_flush, &QTimer::timeout, this, &TesterBuildDialog::FlushLog);
    m_flush.start();

    LoadQml(QUrl{QStringLiteral("qrc:/qml/TesterBuild.qml")});
}

TesterBuildDialog::~TesterBuildDialog() = default;

void TesterBuildDialog::UpdateTitle() {
    QString title;
    if (m_name.isEmpty()) {
        title = tr("Experimental build");
    } else {
        switch (m_result) {
        case TesterBuildRunner::Success:
        case TesterBuildRunner::UpToDate:
            title = tr("%1 is ready");
            break;
        case TesterBuildRunner::Failed:
            title = tr("Building %1 failed");
            break;
        case TesterBuildRunner::Canceled:
            title = tr("Building %1 canceled");
            break;
        default:
            switch (m_stage) {
            case TesterBuildRunner::Downloading:
                title = tr("Downloading %1");
                break;
            case TesterBuildRunner::Fetching:
                title = tr("Fetching %1");
                break;
            case TesterBuildRunner::Building:
                title = tr("Building %1");
                break;
            case TesterBuildRunner::Installing:
                title = tr("Installing %1");
                break;
            default:
                title = tr("Preparing to build %1");
                break;
            }
        }
        title = title.arg(m_name);
    }
    setWindowTitle(title);
    m_title = title;
    emit stateChanged();
}

QVariantList TesterBuildDialog::stages() const {
    const bool done = m_result == TesterBuildRunner::Success ||
                      m_result == TesterBuildRunner::UpToDate;
    const bool stopped = m_result == TesterBuildRunner::Failed ||
                         m_result == TesterBuildRunner::Canceled;
    const int current = StageIndex(m_stage);
    const std::array<QString, 4> names{tr("Prepare"), tr("Get source"), tr("Build"),
                                       tr("Install")};
    QVariantList list;
    for (int i = 0; i < static_cast<int>(names.size()); ++i) {
        QString state;
        if (done || i < current) {
            state = QStringLiteral("done");
        } else if (i == current && stopped) {
            state = QStringLiteral("failed");
        } else if (i == current) {
            state = QStringLiteral("current");
        } else {
            state = QStringLiteral("pending");
        }
        list.append(QVariantMap{{QStringLiteral("text"), names[static_cast<std::size_t>(i)]},
                                {QStringLiteral("state"), state}});
    }
    return list;
}

bool TesterBuildDialog::failed() const {
    return m_result == TesterBuildRunner::Failed;
}

void TesterBuildDialog::setAutoLaunch(bool value) {
    if (m_auto_launch == value) {
        return;
    }
    m_auto_launch = value;
    if (const auto settings = BuilderSettings()) {
        settings->setValue(QLatin1String(AutoLaunchKey), value);
    }
    emit stateChanged();
}

void TesterBuildDialog::respond(bool accepted) {
    m_consent_visible = false;
    emit stateChanged();
    m_runner.Respond(accepted);
}

void TesterBuildDialog::copyCommand() {
    QApplication::clipboard()->setText(m_consent_command);
}

void TesterBuildDialog::copyLog() {
    QApplication::clipboard()->setText(m_log_lines.join(QLatin1Char('\n')));
}

void TesterBuildDialog::openLogs() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_runner.LogDirectory()));
}

void TesterBuildDialog::fitHeight(int height) {
    resize(width(), std::max(height, minimumHeight()));
}

void TesterBuildDialog::reject() {
    if (m_running) {
        m_cancel_enabled = false;
        m_step = tr("Canceling...");
        emit stateChanged();
        m_runner.Cancel();
        return;
    }
    QDialog::reject();
}

void TesterBuildDialog::FlushLog() {
    if (m_pending.isEmpty()) {
        return;
    }
    m_log_lines.append(m_pending);
    const QString chunk = m_pending.join(QLatin1Char('\n'));
    m_pending.clear();
    if (m_log_lines.size() > MaxLogLines + LogTrimSlack) {
        m_log_lines.remove(0, m_log_lines.size() - MaxLogLines);
        emit logReplaced(m_log_lines.join(QLatin1Char('\n')));
        return;
    }
    emit logAppended(chunk);
}

void TesterBuildDialog::OnConsent(const QStringList& items, const QString& text,
                                  const QString& command, const QString& accept_label,
                                  const QString& decline_label) {
    m_consent_text = text;
    m_consent_items = items.join(QLatin1Char('\n'));
    m_consent_command = command;
    m_accept_label = accept_label;
    m_decline_label = decline_label;
    m_consent_visible = true;
    m_remaining.clear();
    m_progress_max = 1;
    m_progress_value = 0;
    emit stateChanged();
    if (accept_label.isEmpty()) {
        m_runner.Respond(false);
    }
}

void TesterBuildDialog::OnFinished(int result, const QString& message) {
    m_running = false;
    m_flush.stop();
    FlushLog();
    m_exit_code = TesterBuildRunner::ExitCode(static_cast<TesterBuildRunner::Result>(result));
    m_result = result;
    m_ready = !m_runner.InstalledExePath().isEmpty() &&
              (result == TesterBuildRunner::Success || result == TesterBuildRunner::UpToDate);
    m_consent_visible = false;
    m_message = message;
    m_cancel_enabled = true;
    if (result == TesterBuildRunner::Failed) {
        const qsizetype first = std::max<qsizetype>(0, m_log_lines.size() - FailureTailLines);
        m_failure_tail = m_log_lines.mid(first).join(QLatin1Char('\n'));
    }
    UpdateTitle();

    if (m_ready && m_auto_launch) {
        startBuilt();
    }
}

void TesterBuildDialog::tryAgain() {
    QStringList args = QCoreApplication::arguments().mid(1);
    if (const auto at = args.indexOf(QStringLiteral("--caller"));
        at >= 0 && (!m_caller || !m_caller->Running())) {
        args.remove(at, std::min<qsizetype>(2, args.size() - at));
    }
    if (!TesterLauncher::StartDetached(TesterLauncher::SelfExe(), args)) {
        m_message = tr("Could not start the builder again.");
        emit stateChanged();
        return;
    }
    QDialog::reject();
}

void TesterBuildDialog::startBuilt() {
    if (!m_caller || !m_caller->Running()) {
        LaunchBuiltEmulator();
        return;
    }
    m_message = tr("Closing the running Eglantine...");
    m_start_enabled = false;
    m_cancel_enabled = false;
    emit stateChanged();
    m_caller_polls = 0;
    m_caller->RequestClose();
    m_caller_wait.start();
}

void TesterBuildDialog::LaunchBuiltEmulator() {
    const QString exe = m_runner.InstalledExePath();
    {
        auto state = TesterBuild::LoadState(TesterLauncher::StateFile());
        state.start_tester = true;
        std::error_code ec;
        TesterBuild::SaveState(TesterLauncher::StateFile(), state, ec);
    }
    QProcess process;
    process.setProgram(exe);
#ifdef _WIN32
    process.setWorkingDirectory(QFileInfo{exe}.absolutePath());
#else
    process.setWorkingDirectory(QDir::currentPath());
    process.setProcessEnvironment(UpdateInstaller::ChildEnvironment());
#endif
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    if (!process.startDetached()) {
        m_message = tr("Could not start %1.").arg(exe);
        m_start_enabled = true;
        m_cancel_enabled = true;
        emit stateChanged();
        return;
    }
    accept();
}
