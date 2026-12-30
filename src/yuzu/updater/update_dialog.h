// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <vector>
#include <QString>
#include <QStringList>
#include "common/net/net.h"
#include "frontend_common/update_checker.h"
#include "yuzu/util/qml_dialog.h"

class UpdateDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString versionText READ versionText CONSTANT)
    Q_PROPERTY(QString releaseUrl READ releaseUrl CONSTANT)
    Q_PROPERTY(QString notes READ notes CONSTANT)
    Q_PROPERTY(QStringList assetNames READ assetNames CONSTANT)
    Q_PROPERTY(int assetIndex READ assetIndex WRITE setAssetIndex NOTIFY assetIndexChanged)
    Q_PROPERTY(QString acceptText READ acceptText CONSTANT)

public:
    static constexpr int SkipVersion = 2;

    explicit UpdateDialog(const Common::Net::Release& release, UpdateChecker::Channel channel,
                          QWidget* parent = nullptr);
    ~UpdateDialog();

    static QString ChannelName(UpdateChecker::Channel channel);

#if defined(ENABLE_UPDATE_CHECKER) && defined(__linux__)
    static void Restart(QWidget* window, const QString& target);
#endif

#if defined(ENABLE_UPDATE_CHECKER) && defined(_WIN32)
    static bool LaunchInstaller(QWidget* window, const QString& staging);

    static bool ReportPendingBackup();
#endif

    [[nodiscard]] QString versionText() const {
        return version_text;
    }
    [[nodiscard]] QString releaseUrl() const {
        return release_url;
    }
    [[nodiscard]] QString notes() const {
        return notes_text;
    }
    [[nodiscard]] QStringList assetNames() const;
    [[nodiscard]] int assetIndex() const {
        return asset_index;
    }
    void setAssetIndex(int value);
    [[nodiscard]] QString acceptText() const {
        return assets.empty() ? tr("Open Release Page") : tr("Download");
    }

    Q_INVOKABLE void skipVersion();

signals:
    void assetIndexChanged();

private slots:
    void Download();

private:
    bool DownloadTo(const QString& filename);

#if defined(ENABLE_UPDATE_CHECKER) && defined(__linux__)
    void InstallInPlace(const std::filesystem::path& target);
#endif
#if defined(ENABLE_UPDATE_CHECKER) && defined(_WIN32)
    void InstallOnRestart(const std::filesystem::path& exe);
#endif

    QString version_text;
    QString release_url;
    QString notes_text;
    std::vector<Common::Net::Asset> assets;
    int asset_index{};
    Common::Net::Asset m_asset;
};
