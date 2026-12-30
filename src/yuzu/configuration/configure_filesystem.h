// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>
#include <QStringList>

#include "yuzu/configuration/qml_tab.h"

class ConfigureFilesystem : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QString nandPath READ nandPath WRITE setNandPath NOTIFY nandPathChanged)
    Q_PROPERTY(QString sdmcPath READ sdmcPath WRITE setSdmcPath NOTIFY sdmcPathChanged)
    Q_PROPERTY(QString savePath READ savePath WRITE setSavePath NOTIFY savePathChanged)
    Q_PROPERTY(QString gamecardPath READ gamecardPath WRITE setGamecardPath
                   NOTIFY gamecardPathChanged)
    Q_PROPERTY(QString dumpPath READ dumpPath WRITE setDumpPath NOTIFY dumpPathChanged)
    Q_PROPERTY(QString loadPath READ loadPath WRITE setLoadPath NOTIFY loadPathChanged)
    Q_PROPERTY(QStringList externalDirectories READ externalDirectories
                   NOTIFY externalDirectoriesChanged)
    Q_PROPERTY(bool gamecardInserted READ gamecardInserted WRITE setGamecardInserted
                   NOTIFY gamecardInsertedChanged)
    Q_PROPERTY(bool gamecardCurrentGame READ gamecardCurrentGame WRITE setGamecardCurrentGame
                   NOTIFY gamecardCurrentGameChanged)
    Q_PROPERTY(bool dumpNso READ dumpNso WRITE setDumpNso NOTIFY dumpNsoChanged)
    Q_PROPERTY(bool dumpExefs READ dumpExefs WRITE setDumpExefs NOTIFY dumpExefsChanged)

public:
    explicit ConfigureFilesystem(QWidget* parent = nullptr);
    ~ConfigureFilesystem() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QString nandPath() const {
        return nand_path_;
    }
    void setNandPath(const QString& path);
    [[nodiscard]] QString sdmcPath() const {
        return sdmc_path_;
    }
    void setSdmcPath(const QString& path);
    [[nodiscard]] QString savePath() const {
        return save_path_;
    }
    void setSavePath(const QString& path);
    [[nodiscard]] QString gamecardPath() const {
        return gamecard_path_;
    }
    void setGamecardPath(const QString& path);
    [[nodiscard]] QString dumpPath() const {
        return dump_path_;
    }
    void setDumpPath(const QString& path);
    [[nodiscard]] QString loadPath() const {
        return load_path_;
    }
    void setLoadPath(const QString& path);
    [[nodiscard]] QStringList externalDirectories() const {
        return external_directories_;
    }
    [[nodiscard]] bool gamecardInserted() const {
        return gamecard_inserted_;
    }
    void setGamecardInserted(bool inserted);
    [[nodiscard]] bool gamecardCurrentGame() const {
        return gamecard_current_game_;
    }
    void setGamecardCurrentGame(bool current);
    [[nodiscard]] bool dumpNso() const {
        return dump_nso_;
    }
    void setDumpNso(bool dump);
    [[nodiscard]] bool dumpExefs() const {
        return dump_exefs_;
    }
    void setDumpExefs(bool dump);

    Q_INVOKABLE void browseNand();
    Q_INVOKABLE void browseSdmc();
    Q_INVOKABLE void browseSaveData();
    Q_INVOKABLE void browseGamecard();
    Q_INVOKABLE void browseDump();
    Q_INVOKABLE void browseLoad();
    Q_INVOKABLE void addExternalContentDirectory();
    Q_INVOKABLE void removeExternalContentDirectory(int index);

signals:
    void ExternalContentDirsChanged();
    void nandPathChanged();
    void sdmcPathChanged();
    void savePathChanged();
    void gamecardPathChanged();
    void dumpPathChanged();
    void loadPathChanged();
    void externalDirectoriesChanged();
    void gamecardInsertedChanged();
    void gamecardCurrentGameChanged();
    void dumpNsoChanged();
    void dumpExefsChanged();

private:
    enum class DirectoryTarget {
        NAND,
        SD,
        Save,
        Gamecard,
        Dump,
        Load,
    };

    void RegisterSearchItems();
    void UpdateExternalContentList();
    void SetDirectory(DirectoryTarget target);
    void SetSaveDirectory();
    void PromptSaveMigration(const QString& from_path, const QString& to_path);

    QString nand_path_;
    QString sdmc_path_;
    QString save_path_;
    QString gamecard_path_;
    QString dump_path_;
    QString load_path_;
    QStringList external_directories_;
    bool gamecard_inserted_{};
    bool gamecard_current_game_{};
    bool dump_nso_{};
    bool dump_exefs_{};
};
