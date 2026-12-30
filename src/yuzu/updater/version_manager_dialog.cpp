// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QProcess>
#include <QScreen>
#include <QUrl>
#include <QVariantMap>
#include "common/scm_rev.h"
#include <QtConcurrent/QtConcurrentRun>

#include "yuzu/updater/tester_build_launcher.h"
#include "yuzu/updater/version_manager_dialog.h"
#include "yuzu/util/qml_message_box.h"

namespace fs = std::filesystem;

namespace {

constexpr int CommitCount = 50;
constexpr int DescriptionLines = 3;

QString Q(const std::string& text) {
    return QString::fromStdString(text);
}

QString PathText(const fs::path& path) {
    return Q(TesterBuild::PathToUtf8(path));
}

bool Matches(const TesterBuild::InstallInfo& install, const std::string& sha) {
    return !install.sha.empty() && sha.starts_with(install.sha);
}

struct RowBadges {
    bool latest{};
    bool newest_fetched{};
    bool current{};
    bool running{};
    bool built{};
};

QVariantMap CommitRow(const Common::Net::Commit& commit, const RowBadges& badges) {
    const QString message = Q(commit.message).trimmed();
    const qsizetype newline = message.indexOf(QLatin1Char('\n'));
    const QString subject = newline < 0 ? message : message.left(newline);
    const QString description = newline < 0 ? QString{} : message.mid(newline + 1).trimmed();

    QString meta = Q(commit.sha.substr(0, 10));
    if (commit.time != 0) {
        meta += QStringLiteral("  ·  ") +
                QLocale().toString(
                    QDateTime::fromSecsSinceEpoch(static_cast<qint64>(commit.time)),
                    QLocale::ShortFormat);
    }

    QStringList lines;
    if (!commit.author.empty()) {
        lines << VersionManagerDialog::tr("by %1").arg(Q(commit.author));
    }
    for (const auto& line : description.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        if (lines.size() > DescriptionLines) {
            lines.back() += QStringLiteral(" …");
            break;
        }
        lines << line.trimmed();
    }

    return {
        {QStringLiteral("subject"),
         subject.isEmpty() ? VersionManagerDialog::tr("(no message)") : subject},
        {QStringLiteral("meta"), meta},
        {QStringLiteral("details"), lines.join(QLatin1Char('\n'))},
        {QStringLiteral("toolTip"), message},
        {QStringLiteral("latest"), badges.latest},
        {QStringLiteral("newest"), !badges.latest && badges.newest_fetched},
        {QStringLiteral("current"), badges.current},
        {QStringLiteral("built"), !badges.current && badges.built},
        {QStringLiteral("running"), badges.running},
    };
}

}

AddBranchDialog::AddBranchDialog(QStringList& names, QWidget* parent)
    : QmlDialog(parent), branch_names{names}, loading{names.isEmpty()} {
    setObjectName(QStringLiteral("addBranchDialog"));
    setWindowTitle(tr("Add Branch"));
    if (loading) {
        connect(&watcher, &QFutureWatcher<Common::Net::BranchList>::finished, this, [this] {
            const auto result = watcher.result();
            loading = false;
            for (const auto& name : result.names) {
                branch_names << Q(name);
            }
            branch_names.sort(Qt::CaseInsensitive);
            if (!result.ok) {
                load_error = result.status != 0
                                 ? tr("Could not read the branches (HTTP %1). Please try "
                                      "again later.")
                                       .arg(result.status)
                                 : tr("Could not reach GitHub. Check your internet connection "
                                      "and try again.");
            }
            Fill();
        });
        watcher.setFuture(QtConcurrent::run([] { return Common::Net::GetAllBranches(); }));
    }
    Fill();
    LoadQml(QUrl{QStringLiteral("qrc:/qml/AddBranch.qml")});
    resize(480, 520);
}

AddBranchDialog::~AddBranchDialog() {
    watcher.disconnect();
    watcher.waitForFinished();
}

void AddBranchDialog::setSearchText(const QString& value) {
    if (search_text == value) {
        return;
    }
    search_text = value;
    Fill();
}

QStringList AddBranchDialog::matches() const {
    QStringList labels;
    for (const auto& [label, source] : match_list) {
        labels << label;
    }
    return labels;
}

void AddBranchDialog::setMatchIndex(int value) {
    if (value < -1 || value >= static_cast<int>(match_list.size()) || value == match_index) {
        return;
    }
    match_index = value;
    emit matchIndexChanged();
}

void AddBranchDialog::confirm() {
    if (match_index >= 0) {
        accept();
    }
}

std::optional<TesterBuild::Source> AddBranchDialog::Selected() const {
    if (match_index < 0 || match_index >= static_cast<int>(match_list.size())) {
        return std::nullopt;
    }
    return match_list[static_cast<std::size_t>(match_index)].second;
}

void AddBranchDialog::Fill() {
    constexpr int MaxShown = 500;
    match_list.clear();
    const QString text = search_text.trimmed();

    std::optional<TesterBuild::Source> typed;
    if (!text.isEmpty()) {
        typed = TesterBuild::ParseSource(text.toStdString(), Common::g_build_auto_update_repo);
    }
    if (typed && typed->kind == TesterBuild::Source::Kind::PullRequest) {
        match_list.emplace_back(tr("Pull request #%1").arg(typed->pr), *typed);
    }

    const auto tokens = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    int found = 0;
    for (const auto& name : branch_names) {
        if (!std::ranges::all_of(tokens, [&](const QString& token) {
                return name.contains(token, Qt::CaseInsensitive);
            })) {
            continue;
        }
        if (++found <= MaxShown) {
            match_list.emplace_back(
                name, TesterBuild::Source{TesterBuild::Source::Kind::Branch, name.toStdString(), 0});
        }
    }

    if (loading) {
        status_text = tr("Reading the branches...");
    } else if (!load_error.isEmpty()) {
        status_text = load_error;
    } else if (found > MaxShown) {
        status_text = tr("%1 branches match; showing the first %2. Type more to narrow it.")
                          .arg(found)
                          .arg(MaxShown);
    } else {
        status_text = tr("%n branch(es) match.", nullptr, found);
    }
    match_index = match_list.empty() ? -1 : 0;
    emit matchesChanged();
    emit matchIndexChanged();
}

VersionManagerDialog::VersionManagerDialog(QWidget* parent) : QmlDialog(parent) {
    setObjectName(QStringLiteral("versionManagerDialog"));
    setWindowTitle(tr("Version Manager"));

    connect(&m_watcher, &QFutureWatcher<CommitList>::finished, this, [this] {
        auto list = m_watcher.result();
        const auto key = list.key;
        m_cache[key] = std::move(list);
        if (const auto* branch = SelectedBranch();
            branch && branch->source && branch->source->ToString() == key) {
            ShowCommits(m_cache[key]);
        }
    });

    const auto root = TesterLauncher::Root();
    is_available = !root.empty();
    if (!is_available) {
        SetStatus(tr("Experimental builds are not available: no folder to keep them in."));
        UpdateButtons();
    } else {
        m_layout = TesterBuild::MakeLayout(root);
        m_saved = TesterBuild::LoadSavedSources(TesterBuild::SavedSourcesPath(m_layout));
        Reload();
    }

    LoadQml(QUrl{QStringLiteral("qrc:/qml/VersionManager.qml")});
    QSize size{920, 620};
    if (const QScreen* screen = parent ? parent->screen() : this->screen()) {
        size = size.boundedTo(screen->availableGeometry().size() * 0.85);
    }
    resize(size);
}

VersionManagerDialog::~VersionManagerDialog() {
    m_watcher.waitForFinished();
}

std::string VersionManagerDialog::Branch::Key() const {
    if (release) {
        return "release";
    }
    return source ? source->ToString() : "unknown";
}

bool VersionManagerDialog::IsStarting(const TesterBuild::InstallInfo& install) const {
    return m_state.start_tester && !m_state.current_install.empty() &&
           TesterBuild::PathFromUtf8(m_state.current_install) == install.dir;
}

bool VersionManagerDialog::ReleaseIsRunning() const {
    return !TesterLauncher::IsTesterBuild();
}

void VersionManagerDialog::Reload() {
    const auto* selected = SelectedBranch();
    const std::string keep = selected ? selected->Key() : std::string{};

    m_state = TesterBuild::LoadState(TesterLauncher::StateFile());
    const auto installs = TesterBuild::ListInstalls(m_layout, m_state);
    m_release_exe = !m_state.release_exe.empty() ? Q(m_state.release_exe)
                    : ReleaseIsRunning()         ? TesterLauncher::SelfExe()
                                                 : QString{};

    m_branches.clear();
    const auto branch_of = [this](const std::optional<TesterBuild::Source>& source) -> Branch& {
        for (auto& branch : m_branches) {
            if (branch.source == source) {
                return branch;
            }
        }
        return m_branches.emplace_back(Branch{source, {}});
    };
    for (const auto& install : installs) {
        if (!m_state.current_install.empty() &&
            TesterBuild::PathFromUtf8(m_state.current_install) == install.dir) {
            branch_of(install.source).installs.push_back(install);
        }
    }
    if (m_state.source) {
        branch_of(m_state.source);
    }
    for (const auto& install : installs) {
        auto& branch = branch_of(install.source);
        if (std::ranges::none_of(branch.installs, [&](const auto& known) {
                return known.dir == install.dir;
            })) {
            branch.installs.push_back(install);
        }
    }
    for (const auto& source : m_saved) {
        branch_of(source);
    }
    std::ranges::stable_partition(m_branches, [](const Branch& branch) {
        return branch.source.has_value();
    });
    if (!m_release_exe.isEmpty()) {
        m_branches.insert(m_branches.begin(), Branch{.release = true});
    }
    FillBranches(keep);
}

void VersionManagerDialog::FillBranches(const std::string& keep) {
    branch_rows.clear();
    for (const auto& branch : m_branches) {
        if (branch.release) {
            branch_rows.append(QVariantMap{
                {QStringLiteral("text"), tr("Release")},
                {QStringLiteral("bold"), !m_state.start_tester},
                {QStringLiteral("toolTip"), m_state.start_tester
                                                ? tr("The release build.")
                                                : tr("The release build; Eglantine starts with it.")},
                {QStringLiteral("removable"), false},
            });
            continue;
        }
        QString text = branch.source ? Q(branch.source->DisplayName()) : tr("Unknown source");
        if (!branch.installs.empty()) {
            text += QStringLiteral("  (%1)").arg(branch.installs.size());
        }
        QStringList tips;
        if (branch.source && branch.source == m_state.source) {
            tips << tr("Followed for updates.");
        }
        const bool removable =
            branch.source && std::ranges::find(m_saved, *branch.source) != m_saved.end();
        if (removable) {
            tips << tr("Added by hand; right-click to remove it from the list.");
        }
        const bool starting =
            std::ranges::any_of(branch.installs, [this](const auto& i) { return IsStarting(i); });
        if (starting) {
            tips << tr("Holds the build Eglantine starts with.");
        }
        tips << tr("%n build(s) installed.", nullptr, static_cast<int>(branch.installs.size()));
        branch_rows.append(QVariantMap{
            {QStringLiteral("text"), text},
            {QStringLiteral("bold"), starting},
            {QStringLiteral("toolTip"), tips.join(QLatin1Char('\n'))},
            {QStringLiteral("removable"), removable},
        });
    }
    emit branchesChanged();

    if (m_branches.empty()) {
        m_branch_index = -1;
        emit branchIndexChanged();
        ClearCommits();
        SetStatus(tr("No experimental builds yet. Add a branch or pull request with "
                     "Add Branch... and build it."));
        UpdateButtons();
        return;
    }

    int row = 0;
    for (size_t i = 0; i < m_branches.size(); ++i) {
        const auto& branch = m_branches[i];
        const bool match =
            !keep.empty() ? branch.Key() == keep
                          : (branch.release ? !m_state.start_tester
                                            : std::ranges::any_of(branch.installs,
                                                                  [this](const auto& install) {
                                                                      return IsStarting(install);
                                                                  }));
        if (match) {
            row = static_cast<int>(i);
            break;
        }
    }
    m_branch_index = row;
    emit branchIndexChanged();
    OnBranchSelected();
}

void VersionManagerDialog::setBranchIndex(int value) {
    if (value < 0 || value >= static_cast<int>(m_branches.size()) || value == m_branch_index) {
        return;
    }
    m_branch_index = value;
    emit branchIndexChanged();
    OnBranchSelected();
}

void VersionManagerDialog::setCommitIndex(int value) {
    if (value < -1 || value >= static_cast<int>(m_shown.size()) || value == m_commit_index) {
        return;
    }
    m_commit_index = value;
    emit commitIndexChanged();
    UpdateButtons();
}

void VersionManagerDialog::ClearCommits() {
    m_shown.clear();
    commit_rows.clear();
    m_commit_index = -1;
    emit commitsChanged();
    emit commitIndexChanged();
}

void VersionManagerDialog::SetStatus(const QString& text) {
    status_text = text;
    emit statusChanged();
}

void VersionManagerDialog::OnBranchSelected() {
    const auto* branch = SelectedBranch();
    if (!branch) {
        return;
    }
    if (branch->release) {
        CommitList list;
        const QString what =
            ReleaseIsRunning() ? Q(Common::BuildDisplayName()) : m_release_exe;
        list.commits.push_back({.message = QString{tr("Release build") + QLatin1Char('\n') + what}
                                               .toStdString()});
        ShowCommits(list);
        return;
    }
    if (!branch->source) {
        CommitList list;
        for (const auto& install : branch->installs) {
            list.commits.push_back({.sha = install.sha,
                                    .message = tr("Build of an unknown branch").toStdString(),
                                    .time = static_cast<u64>(install.built_at)});
        }
        list.local = true;
        ShowCommits(list);
        return;
    }

    const auto key = branch->source->ToString();
    if (const auto it = m_cache.find(key); it != m_cache.end()) {
        ShowCommits(it->second);
        return;
    }

    ClearCommits();
    SetStatus(tr("Reading the commits of %1...").arg(Q(branch->source->DisplayName())));
    UpdateButtons();

    std::string local_ref;
    if (branch->source == m_state.source) {
        local_ref = "refs/tester/head";
    } else if (!branch->installs.empty()) {
        local_ref = branch->installs.front().sha;
    }
    m_watcher.setFuture(QtConcurrent::run(
        [source = *branch->source, layout = m_layout, local_ref, key]() -> CommitList {
            CommitList list{.key = key};
            const auto remote = source.kind == TesterBuild::Source::Kind::Branch
                                    ? Common::Net::GetBranchCommits(source.branch, CommitCount)
                                    : Common::Net::GetPullRequestCommits(source.pr);
            if (remote.ok && !remote.commits.empty()) {
                list.commits = remote.commits;
                return list;
            }
            list.local = true;
            list.status = remote.status;

            std::error_code ec;
            const auto git = TesterBuild::FindProgram(
                "git", qEnvironmentVariable("PATH").toStdString());
            if (git.empty() || local_ref.empty() || !fs::exists(layout.src / ".git", ec)) {
                return list;
            }
            const auto step = TesterBuild::LogStep(layout, git, local_ref, CommitCount);
            QProcess process;
            QStringList args;
            for (const auto& arg : step.args) {
                args << Q(arg);
            }
            process.start(PathText(step.program), args);
            if (process.waitForFinished(15000) && process.exitStatus() == QProcess::NormalExit &&
                process.exitCode() == 0) {
                list.commits = TesterBuild::ParseLog(process.readAllStandardOutput().toStdString());
            }
            return list;
        }));
}

void VersionManagerDialog::ShowCommits(const CommitList& list) {
    const auto* branch = SelectedBranch();
    if (!branch) {
        return;
    }

    m_shown = list.commits;
    for (const auto& install : branch->installs) {
        if (std::ranges::none_of(m_shown, [&](const auto& c) { return Matches(install, c.sha); })) {
            m_shown.push_back({.sha = install.sha,
                               .message = tr("(older than the commits listed)").toStdString(),
                               .time = static_cast<u64>(install.built_at)});
        }
    }
    m_first_is_latest = !list.local && !list.commits.empty() && branch->source.has_value();

    int current_row = -1;
    commit_rows.clear();
    for (size_t i = 0; i < m_shown.size(); ++i) {
        const auto& commit = m_shown[i];
        RowBadges badges;
        badges.latest = m_first_is_latest && i == 0;
        badges.newest_fetched = list.local && branch->source && !list.commits.empty() && i == 0;
        for (const auto& install : branch->installs) {
            if (!Matches(install, commit.sha)) {
                continue;
            }
            badges.built = true;
            badges.current = IsStarting(install);
            badges.running = IsRunning(install);
        }
        if (branch->release) {
            badges.current = !m_state.start_tester;
            badges.running = ReleaseIsRunning();
        }
        if (badges.current) {
            current_row = static_cast<int>(i);
        }
        commit_rows.append(CommitRow(commit, badges));
    }
    m_commit_index = m_shown.empty() ? -1 : 0;
    emit commitsChanged();
    emit commitIndexChanged();

    QStringList status;
    if (list.local && branch->source) {
        status << (list.status != 0
                       ? tr("GitHub could not be asked (HTTP %1); showing the commits of the last "
                            "fetch, so newer ones may be missing.")
                             .arg(list.status)
                       : tr("GitHub could not be reached; showing the commits of the last fetch, "
                            "so newer ones may be missing."));
    }
    if (m_shown.empty()) {
        status << tr("No commits to show.");
    } else if (m_first_is_latest && branch->source) {
        status << tr("The newest commit of %1 is %2 (selected).")
                      .arg(Q(branch->source->DisplayName()), Q(m_shown.front().sha.substr(0, 10)));
    }
    if (current_row >= 0) {
        status << tr("The highlighted build is the one Eglantine starts with.");
    }
    SetStatus(status.join(QLatin1Char(' ')));
    UpdateButtons();
}

void VersionManagerDialog::addBranch() {
    if (!is_available) {
        return;
    }
    AddBranchDialog dialog{m_branch_names, this};
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const auto selected = dialog.Selected();
    if (!selected) {
        return;
    }
    const auto source = TesterBuild::ParseSource(selected->ToString(), {});
    if (!source) {
        return;
    }
    const bool listed = std::ranges::any_of(
        m_branches, [&](const Branch& branch) { return branch.source == source; });
    if (!listed) {
        m_saved.push_back(*source);
        SaveSources();
        Reload();
    }
    SelectSource(*source);
}

void VersionManagerDialog::removeBranch(int row) {
    if (row < 0 || row >= static_cast<int>(m_branches.size()) || !m_branches[row].source) {
        return;
    }
    const auto source = *m_branches[row].source;
    const auto it = std::ranges::find(m_saved, source);
    if (it == m_saved.end()) {
        return;
    }
    m_saved.erase(it);
    m_cache.erase(source.ToString());
    SaveSources();
    Reload();
}

void VersionManagerDialog::SelectSource(const TesterBuild::Source& source) {
    for (size_t i = 0; i < m_branches.size(); ++i) {
        if (m_branches[i].source == source) {
            setBranchIndex(static_cast<int>(i));
            return;
        }
    }
}

void VersionManagerDialog::SaveSources() {
    std::error_code ec;
    if (!TesterBuild::SaveSavedSources(TesterBuild::SavedSourcesPath(m_layout), m_saved, ec)) {
        QmlMessageBox::warning(this, tr("Version Manager"),
                               tr("Could not save the branch list: %1").arg(Q(ec.message())));
    }
}

void VersionManagerDialog::UpdateButtons() {
    const auto* branch = SelectedBranch();
    const auto commit = SelectedCommit();
    QVariantMap state;
    state[QStringLiteral("addEnabled")] = is_available;
    if (branch && branch->release) {
        const bool running = ReleaseIsRunning();
        state[QStringLiteral("buildEnabled")] = false;
        state[QStringLiteral("buildText")] = tr("Build");
        state[QStringLiteral("buildToolTip")] = QString{};
        state[QStringLiteral("deleteEnabled")] = false;
        state[QStringLiteral("deleteToolTip")] = QString{};
        state[QStringLiteral("launchEnabled")] = !running;
        state[QStringLiteral("launchToolTip")] =
            running ? tr("This build is running.")
                    : tr("Switch back to the release build and restart Eglantine with it.");
        button_state = state;
        emit buttonsChanged();
        return;
    }
    const auto* install = SelectedInstall();
    const bool running = install && IsRunning(*install);

    state[QStringLiteral("buildEnabled")] =
        branch && branch->source && commit && TesterBuild::ParseRevParse(commit->sha).has_value();
    state[QStringLiteral("buildText")] = install ? tr("Rebuild") : tr("Build");
    state[QStringLiteral("buildToolTip")] =
        tr("Build this commit and switch to it. Eglantine closes once the build starts.");
    state[QStringLiteral("deleteEnabled")] = install && !running;
    state[QStringLiteral("deleteToolTip")] = running ? tr("This build is running.") : QString{};
    state[QStringLiteral("launchEnabled")] = install && !running;
    state[QStringLiteral("launchToolTip")] =
        running ? tr("This build is running.")
                : tr("Switch to this build and restart Eglantine with it.");
    button_state = state;
    emit buttonsChanged();
}

const VersionManagerDialog::Branch* VersionManagerDialog::SelectedBranch() const {
    const int row = m_branch_index;
    return row >= 0 && row < static_cast<int>(m_branches.size()) ? &m_branches[row] : nullptr;
}

std::optional<Common::Net::Commit> VersionManagerDialog::SelectedCommit() const {
    const int row = m_commit_index;
    if (row < 0 || row >= static_cast<int>(m_shown.size())) {
        return std::nullopt;
    }
    return m_shown[row];
}

const TesterBuild::InstallInfo* VersionManagerDialog::SelectedInstall() const {
    const auto* branch = SelectedBranch();
    const auto commit = SelectedCommit();
    if (!branch || !commit) {
        return nullptr;
    }
    for (const auto& install : branch->installs) {
        if (Matches(install, commit->sha)) {
            return &install;
        }
    }
    return nullptr;
}

bool VersionManagerDialog::IsRunning(const TesterBuild::InstallInfo& install) const {
    return TesterLauncher::IsRunningInstall(install);
}

bool VersionManagerDialog::SaveState() {
    std::error_code ec;
    if (TesterBuild::SaveState(TesterLauncher::StateFile(), m_state, ec)) {
        return true;
    }
    QmlMessageBox::warning(
        this, tr("Version Manager"),
        tr("Could not save the experimental build state: %1").arg(Q(ec.message())));
    return false;
}

void VersionManagerDialog::build() {
    const auto* branch = SelectedBranch();
    const auto commit = SelectedCommit();
    if (!branch || !branch->source || !commit) {
        return;
    }
    const bool newest = m_first_is_latest && m_commit_index == 0;
    const auto exe = TesterLauncher::BuilderExe(m_state);
    if (!TesterLauncher::StartBuilder(exe, SelectedInstall() != nullptr,
                                      Q(branch->source->ToString()), true,
                                      newest ? QString{} : Q(commit->sha))) {
        QmlMessageBox::warning(this, tr("Version Manager"), tr("Could not start %1.").arg(exe));
        return;
    }
    accept();
}

void VersionManagerDialog::deleteInstance() {
    const auto* install = SelectedInstall();
    if (!install || IsRunning(*install)) {
        return;
    }
    const auto* branch = SelectedBranch();
    const QString name = branch && branch->source ? Q(branch->source->DisplayName())
                                                  : tr("an unknown branch");
    if (QmlMessageBox::question(
            this, tr("Delete Instance"),
            tr("Delete the build of %1 at %2?\n\n%3")
                .arg(name, Q(install->sha.substr(0, 10)), PathText(install->dir)),
            QmlMessageBox::Yes | QmlMessageBox::No, QmlMessageBox::No) != QmlMessageBox::Yes) {
        return;
    }
    std::error_code ec;
    const auto info = *install;
    if (!TesterBuild::RemoveInstall(m_state, info, ec)) {
        QmlMessageBox::warning(
            this, tr("Delete Instance"),
            tr("Could not delete %1: %2").arg(PathText(info.dir), Q(ec.message())));
        Reload();
        return;
    }
    SaveState();
    Reload();
}

void VersionManagerDialog::LaunchRelease() {
    if (ReleaseIsRunning() || m_release_exe.isEmpty()) {
        return;
    }
    if (QmlMessageBox::question(
            this, tr("Launch"), tr("Eglantine closes and starts again as the release build."),
            QmlMessageBox::Ok | QmlMessageBox::Cancel, QmlMessageBox::Ok) != QmlMessageBox::Ok) {
        return;
    }
    QWidget* const main_window = parentWidget() ? parentWidget()->window() : nullptr;
    accept();
    if (main_window && !main_window->close()) {
        return;
    }
    if (!TesterLauncher::StartDetached(m_release_exe, {QStringLiteral("--release")})) {
        QmlMessageBox::warning(nullptr, tr("Launch"), tr("Could not start %1.").arg(m_release_exe));
    }
}

void VersionManagerDialog::launch() {
    if (const auto* branch = SelectedBranch(); branch && branch->release) {
        LaunchRelease();
        return;
    }
    const auto* install = SelectedInstall();
    if (!install || IsRunning(*install)) {
        return;
    }
    const auto info = *install;
    if (QmlMessageBox::question(this, tr("Launch"), TesterLauncher::LaunchQuestion(info),
                                QmlMessageBox::Ok | QmlMessageBox::Cancel,
                                QmlMessageBox::Ok) != QmlMessageBox::Ok) {
        return;
    }
    QWidget* const main_window = parentWidget() ? parentWidget()->window() : nullptr;
    accept();
    TesterLauncher::SwitchAndLaunch(info, main_window);
}
