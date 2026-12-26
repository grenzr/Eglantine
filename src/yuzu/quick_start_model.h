// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

#include "yuzu/quick_start.h"

class QWidget;

class QuickStartModel : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QVariantList steps READ steps CONSTANT)
    Q_PROPERTY(QVariantList themes READ themes CONSTANT)
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
    Q_PROPERTY(QVariantList graphicsPaths READ graphicsPaths CONSTANT)
    Q_PROPERTY(QVariantList consoleModes READ consoleModes CONSTANT)
    Q_PROPERTY(QVariantList emulators READ emulators NOTIFY emulatorsChanged)
    Q_PROPERTY(QVariantList gameFolders READ gameFolders NOTIFY gameFoldersChanged)
    Q_PROPERTY(QVariantList games READ games NOTIFY gamesChanged)
    Q_PROPERTY(QVariantList controllers READ controllers NOTIFY controllersChanged)
    Q_PROPERTY(QString gamesSummary READ gamesSummary NOTIFY gamesChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY gamesChanged)
    Q_PROPERTY(bool keysPresent READ keysPresent NOTIFY contentChanged)
    Q_PROPERTY(QString firmwareVersion READ firmwareVersion NOTIFY contentChanged)
    Q_PROPERTY(QString profileName READ profileName CONSTANT)
    Q_PROPERTY(QString activeController READ activeController CONSTANT)
    Q_PROPERTY(QString baseTheme READ baseTheme CONSTANT)
    Q_PROPERTY(QString language READ language CONSTANT)
    Q_PROPERTY(int graphicsPath READ graphicsPath CONSTANT)
    Q_PROPERTY(int consoleMode READ consoleMode CONSTANT)
    Q_PROPERTY(QString importHint READ importHint NOTIFY importStateChanged)
    Q_PROPERTY(bool importing READ importing NOTIFY importStateChanged)
    Q_PROPERTY(bool importDone READ importDone NOTIFY importStateChanged)
    Q_PROPERTY(bool clearShadersEnabled READ clearShadersEnabled NOTIFY importStateChanged)
    Q_PROPERTY(QString importStatus READ importStatus NOTIFY importStateChanged)

public:
    QuickStartModel(QuickStartSetup setup, QWidget* window, QObject* parent = nullptr);
    ~QuickStartModel() override;

    [[nodiscard]] QString version() const;
    [[nodiscard]] QVariantList steps() const;
    [[nodiscard]] QVariantList themes() const;
    [[nodiscard]] QVariantList languages() const;
    [[nodiscard]] QVariantList graphicsPaths() const;
    [[nodiscard]] QVariantList consoleModes() const;
    [[nodiscard]] QVariantList emulators() const;
    [[nodiscard]] QVariantList gameFolders() const;
    [[nodiscard]] QVariantList games() const;
    [[nodiscard]] QVariantList controllers() const;
    [[nodiscard]] QString gamesSummary() const;
    [[nodiscard]] bool scanning() const;
    [[nodiscard]] bool keysPresent() const;
    [[nodiscard]] QString firmwareVersion() const;
    [[nodiscard]] QString profileName() const;
    [[nodiscard]] QString activeController() const;
    [[nodiscard]] QString baseTheme() const;
    [[nodiscard]] QString language() const;
    [[nodiscard]] int graphicsPath() const;
    [[nodiscard]] int consoleMode() const;
    [[nodiscard]] QString importHint() const;
    [[nodiscard]] bool importing() const;
    [[nodiscard]] bool importDone() const;
    [[nodiscard]] bool clearShadersEnabled() const;
    [[nodiscard]] QString importStatus() const;

    [[nodiscard]] QuickStartResult result() const {
        return result_;
    }

    Q_INVOKABLE void refreshGames();
    Q_INVOKABLE void refreshControllers();
    Q_INVOKABLE void refreshContent();
    Q_INVOKABLE void setFolderDeepScan(const QString& path, bool deep_scan);
    Q_INVOKABLE void addGameFolder();
    Q_INVOKABLE void setImportStrategy(int strategy);
    Q_INVOKABLE void startImport(int emulator_index, int strategy, bool clear_shaders);
    Q_INVOKABLE void installKeys();
    Q_INVOKABLE void installFirmwareFolder();
    Q_INVOKABLE void installFirmwareZip();
    Q_INVOKABLE void previewTheme(const QString& theme_id);
    Q_INVOKABLE void finish(const QString& theme, const QString& language, int graphics_path,
                            int console_mode, const QString& profile_name,
                            const QString& controller_id);
    Q_INVOKABLE void skip();

signals:
    void emulatorsChanged();
    void gameFoldersChanged();
    void gamesChanged();
    void controllersChanged();
    void contentChanged();
    void importStateChanged();
    void finished();
    void skipped();

private:
    QuickStartSetup setup;
    QWidget* window;
    QVariantList emulators_;
    QVariantList game_folders_;
    QVariantList games_;
    QVariantList controllers_;
    QString games_summary_;
    bool scanning_{};
    bool keys_present_{};
    QString firmware_version_;
    QString active_controller_;
    QString base_theme_;
    QString initial_controller_;
    int import_strategy_{static_cast<int>(MigrationWorker::MigrationStrategy::Copy)};
    bool importing_{};
    bool import_done_{};
    QString import_status_;
    QuickStartResult result_;
};
