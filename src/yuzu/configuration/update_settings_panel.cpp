// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QWidget>
#include <QtConcurrent>
#include "common/scm_rev.h"
#include "yuzu/configuration/update_settings_panel.h"
#include "yuzu/updater/update_dialog.h"

UpdateSettingsPanel::UpdateSettingsPanel(std::function<Choice()> choice, QWidget* owner)
    : QObject(owner), m_choice{std::move(choice)}, m_owner{owner} {
    connect(&m_check_watcher, &QFutureWatcher<UpdateChecker::CheckResult>::finished, this,
            &UpdateSettingsPanel::OnChecked);
}

UpdateSettingsPanel::~UpdateSettingsPanel() {
    m_check_watcher.waitForFinished();
}

void UpdateSettingsPanel::SetStatus(const QString& status) {
    m_status = status;
    emit changed();
}

void UpdateSettingsPanel::checkForUpdates() {
    if (m_checking) {
        return;
    }
    const auto choice = m_choice();
    m_checked_channel = choice.channel;
    m_checking = true;
    SetStatus(tr("Checking..."));
    m_check_watcher.setFuture(QtConcurrent::run(
        [channel = UpdateChecker::ChannelOfSetting(choice.channel),
         platform = UpdateChecker::DownloadPlatform(choice.variant)] {
            return UpdateChecker::Check(channel, platform);
        }));
}

void UpdateSettingsPanel::OnChecked() {
    m_checking = false;
    const auto result = m_check_watcher.result();
    const auto channel = UpdateChecker::ChannelOfSetting(m_checked_channel);
    switch (result.failure) {
    case UpdateChecker::Failure::None:
        break;
    case UpdateChecker::Failure::NotReleaseBuild:
        SetStatus(tr("This build is not a release or nightly build, so it cannot update "
                     "itself."));
        return;
    case UpdateChecker::Failure::RateLimited:
        SetStatus(tr("GitHub is limiting requests from your network right now. Please "
                     "try again later."));
        return;
    case UpdateChecker::Failure::Http:
        SetStatus(
            tr("GitHub answered with HTTP error %1. Please try again later.").arg(result.status));
        return;
    default:
        SetStatus(tr("Could not reach GitHub. Check your internet connection and try again."));
        return;
    }
    if (!result.update) {
        SetStatus(tr("You are running the newest %1 build (%2).")
                      .arg(UpdateDialog::ChannelName(channel),
                           QString::fromStdString(Common::BuildDisplayName())));
        return;
    }
    SetStatus(tr("%1 is available.").arg(QString::fromStdString(result.update->title)));
    UpdateDialog dialog(*result.update, channel, m_owner);
    dialog.exec();
}
