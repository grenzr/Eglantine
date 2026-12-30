// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <vector>
#include <QFutureWatcher>
#include <QObject>
#include <QString>
#include <QVariantList>
#include "frontend_common/tester_build.h"

class QWidget;

class ExperimentalBuildsPanel : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString folder READ folder NOTIFY changed)
    Q_PROPERTY(bool folderEditable READ folderEditable CONSTANT)
    Q_PROPERTY(QString folderToolTip READ folderToolTip CONSTANT)
    Q_PROPERTY(bool deleteAllEnabled READ deleteAllEnabled CONSTANT)
    Q_PROPERTY(QString deleteAllToolTip READ deleteAllToolTip CONSTANT)
    Q_PROPERTY(QString deleteAllText READ deleteAllText NOTIFY changed)
    Q_PROPERTY(QVariantList builds READ builds NOTIFY changed)
    Q_PROPERTY(int selectedIndex READ selectedIndex WRITE setSelectedIndex NOTIFY changed)
    Q_PROPERTY(bool selectionActionsEnabled READ selectionActionsEnabled NOTIFY changed)
    Q_PROPERTY(QString launchToolTip READ launchToolTip NOTIFY changed)
    Q_PROPERTY(QString deleteToolTip READ deleteToolTip NOTIFY changed)

public:
    explicit ExperimentalBuildsPanel(QWidget* owner);
    ~ExperimentalBuildsPanel() override;

    [[nodiscard]] QString folder() const {
        return m_folder;
    }
    [[nodiscard]] bool folderEditable() const;
    [[nodiscard]] QString folderToolTip() const;
    [[nodiscard]] bool deleteAllEnabled() const;
    [[nodiscard]] QString deleteAllToolTip() const;
    [[nodiscard]] QString deleteAllText() const {
        return m_delete_text;
    }
    [[nodiscard]] QVariantList builds() const {
        return m_rows;
    }
    [[nodiscard]] int selectedIndex() const {
        return m_selected;
    }
    void setSelectedIndex(int index);
    [[nodiscard]] bool selectionActionsEnabled() const;
    [[nodiscard]] QString launchToolTip() const;
    [[nodiscard]] QString deleteToolTip() const;

    Q_INVOKABLE void browse();
    Q_INVOKABLE void changeFolder(const QString& folder);
    Q_INVOKABLE void openVersionManager();
    Q_INVOKABLE void deleteBuilds();
    Q_INVOKABLE void launchSelected();
    Q_INVOKABLE void deleteSelected();

signals:
    void OpenVersionManagerRequested();
    void LaunchRequested(const QString& install_dir);
    void changed();

private:
    void Refresh();
    const TesterBuild::InstallInfo* SelectedInstall() const;
    [[nodiscard]] QString SelectionReason() const;
    void ResetFolderText(const QString& text);

    QWidget* m_owner;
    QString m_folder;
    QString m_delete_text;
    int m_selected{-1};
    QFutureWatcher<quint64> m_size_watcher;
    std::vector<TesterBuild::InstallInfo> m_installs;
    QVariantList m_rows;
};
