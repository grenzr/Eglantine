// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>
#include <QFutureWatcher>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include "common/net/net.h"
#include "frontend_common/tester_build.h"
#include "yuzu/util/qml_dialog.h"

class AddBranchDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY matchesChanged)
    Q_PROPERTY(QStringList matches READ matches NOTIFY matchesChanged)
    Q_PROPERTY(int matchIndex READ matchIndex WRITE setMatchIndex NOTIFY matchIndexChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY matchesChanged)

public:
    AddBranchDialog(QStringList& branch_names, QWidget* parent);
    ~AddBranchDialog() override;

    [[nodiscard]] std::optional<TesterBuild::Source> Selected() const;

    [[nodiscard]] QString searchText() const {
        return search_text;
    }
    void setSearchText(const QString& value);
    [[nodiscard]] QStringList matches() const;
    [[nodiscard]] int matchIndex() const {
        return match_index;
    }
    void setMatchIndex(int value);
    [[nodiscard]] QString statusText() const {
        return status_text;
    }

    Q_INVOKABLE void confirm();

signals:
    void matchesChanged();
    void matchIndexChanged();

private:
    void Fill();

    QStringList& branch_names;
    QString search_text;
    std::vector<std::pair<QString, TesterBuild::Source>> match_list;
    int match_index{-1};
    QString status_text;
    QString load_error;
    bool loading{};
    QFutureWatcher<Common::Net::BranchList> watcher;
};

class VersionManagerDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QVariantList branches READ branches NOTIFY branchesChanged)
    Q_PROPERTY(int branchIndex READ branchIndex WRITE setBranchIndex NOTIFY branchIndexChanged)
    Q_PROPERTY(QVariantList commits READ commits NOTIFY commitsChanged)
    Q_PROPERTY(int commitIndex READ commitIndex WRITE setCommitIndex NOTIFY commitIndexChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap buttons READ buttons NOTIFY buttonsChanged)

public:
    explicit VersionManagerDialog(QWidget* parent = nullptr);
    ~VersionManagerDialog() override;

    [[nodiscard]] bool available() const {
        return is_available;
    }
    [[nodiscard]] QVariantList branches() const {
        return branch_rows;
    }
    [[nodiscard]] int branchIndex() const {
        return m_branch_index;
    }
    void setBranchIndex(int value);
    [[nodiscard]] QVariantList commits() const {
        return commit_rows;
    }
    [[nodiscard]] int commitIndex() const {
        return m_commit_index;
    }
    void setCommitIndex(int value);
    [[nodiscard]] QString statusText() const {
        return status_text;
    }
    [[nodiscard]] QVariantMap buttons() const {
        return button_state;
    }

    Q_INVOKABLE void addBranch();
    Q_INVOKABLE void removeBranch(int index);
    Q_INVOKABLE void build();
    Q_INVOKABLE void deleteInstance();
    Q_INVOKABLE void launch();

signals:
    void branchesChanged();
    void branchIndexChanged();
    void commitsChanged();
    void commitIndexChanged();
    void statusChanged();
    void buttonsChanged();

private:
    struct CommitList {
        std::string key;
        std::vector<Common::Net::Commit> commits;
        bool local{};
        int status{};
    };

    struct Branch {
        std::optional<TesterBuild::Source> source;
        std::vector<TesterBuild::InstallInfo> installs;
        bool release{};

        std::string Key() const;
    };

    void Reload();
    void FillBranches(const std::string& keep);
    bool IsStarting(const TesterBuild::InstallInfo& install) const;
    bool ReleaseIsRunning() const;
    void LaunchRelease();
    void OnBranchSelected();
    void ShowCommits(const CommitList& list);
    void ClearCommits();
    void SetStatus(const QString& text);
    void UpdateButtons();

    void SelectSource(const TesterBuild::Source& source);
    void SaveSources();

    const Branch* SelectedBranch() const;
    std::optional<Common::Net::Commit> SelectedCommit() const;
    const TesterBuild::InstallInfo* SelectedInstall() const;
    bool IsRunning(const TesterBuild::InstallInfo& install) const;
    bool SaveState();

    TesterBuild::Layout m_layout;
    TesterBuild::State m_state;
    std::vector<Branch> m_branches;
    QString m_release_exe;
    std::vector<TesterBuild::Source> m_saved;
    QStringList m_branch_names;
    std::map<std::string, CommitList> m_cache;
    std::vector<Common::Net::Commit> m_shown;
    bool m_first_is_latest{};
    int m_branch_index{-1};
    int m_commit_index{-1};

    bool is_available{};
    QVariantList branch_rows;
    QVariantList commit_rows;
    QString status_text;
    QVariantMap button_state;
    QFutureWatcher<CommitList> m_watcher;
};
