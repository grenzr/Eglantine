// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <memory>
#include <QDate>
#include <QString>
#include "core/frontend/applets/cabinet.h"
#include "yuzu/util/qml_dialog.h"

class MainWindow;

namespace InputCommon {
class InputSubsystem;
}

namespace Service::NFC {
class NfcDevice;
}

class QtAmiiboSettingsDialog final : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString description READ description NOTIFY changed)
    Q_PROPERTY(bool imageVisible READ imageVisible NOTIFY changed)
    Q_PROPERTY(QString imageSource READ imageSource NOTIFY changed)
    Q_PROPERTY(bool infoVisible READ infoVisible NOTIFY changed)
    Q_PROPERTY(QString series READ series NOTIFY changed)
    Q_PROPERTY(QString amiiboType READ amiiboType NOTIFY changed)
    Q_PROPERTY(QString amiiboName READ amiiboName NOTIFY changed)
    Q_PROPERTY(QString customName READ customName WRITE setCustomName NOTIFY changed)
    Q_PROPERTY(QString owner READ owner WRITE setOwner NOTIFY changed)
    Q_PROPERTY(bool namesReadOnly READ namesReadOnly NOTIFY changed)
    Q_PROPERTY(QString creationDate READ creationDate NOTIFY changed)
    Q_PROPERTY(bool creationDateEnabled READ creationDateEnabled NOTIFY changed)
    Q_PROPERTY(QString modificationDate READ modificationDate NOTIFY changed)
    Q_PROPERTY(bool modificationDateEnabled READ modificationDateEnabled NOTIFY changed)
    Q_PROPERTY(QString gameIdLabel READ gameIdLabel NOTIFY changed)
    Q_PROPERTY(QString gameId READ gameId NOTIFY changed)
    Q_PROPERTY(bool gameIdVisible READ gameIdVisible NOTIFY changed)
    Q_PROPERTY(QString filePath READ filePath WRITE setFilePath NOTIFY changed)

public:
    explicit QtAmiiboSettingsDialog(QWidget* parent, Core::Frontend::CabinetParameters parameters_,
                                    InputCommon::InputSubsystem* input_subsystem_,
                                    std::shared_ptr<Service::NFC::NfcDevice> nfp_device_);
    ~QtAmiiboSettingsDialog() override;

    int exec() override;

    std::string GetName() const;

    [[nodiscard]] QString description() const {
        return description_;
    }
    [[nodiscard]] bool imageVisible() const {
        return image_visible;
    }
    [[nodiscard]] QString imageSource() const {
        return image_source;
    }
    [[nodiscard]] bool infoVisible() const {
        return info_visible;
    }
    [[nodiscard]] QString series() const {
        return series_;
    }
    [[nodiscard]] QString amiiboType() const {
        return type_;
    }
    [[nodiscard]] QString amiiboName() const {
        return amiibo_name_;
    }
    [[nodiscard]] QString customName() const {
        return custom_name;
    }
    [[nodiscard]] QString owner() const {
        return owner_;
    }
    [[nodiscard]] bool namesReadOnly() const {
        return names_read_only;
    }
    [[nodiscard]] QString creationDate() const;
    [[nodiscard]] bool creationDateEnabled() const {
        return creation_date_enabled;
    }
    [[nodiscard]] QString modificationDate() const;
    [[nodiscard]] bool modificationDateEnabled() const {
        return modification_date_enabled;
    }
    [[nodiscard]] QString gameIdLabel() const {
        return game_id_label;
    }
    [[nodiscard]] QString gameId() const {
        return game_id;
    }
    [[nodiscard]] bool gameIdVisible() const {
        return game_id_visible;
    }
    [[nodiscard]] QString filePath() const {
        return file_path;
    }

    void setCustomName(const QString& value);
    void setOwner(const QString& value);
    void setFilePath(const QString& value);

signals:
    void changed();

private:
    void LoadInfo();
    void LoadAmiiboInfo();
    void LoadAmiiboApiInfo(std::string_view amiibo_id);
    void LoadAmiiboData();
    void LoadAmiiboGameInfo();
    void SetGameDataName(u32 application_area_id);
    void SetSettingsDescription();

    InputCommon::InputSubsystem* input_subsystem;
    std::shared_ptr<Service::NFC::NfcDevice> nfp_device;

    Core::Frontend::CabinetParameters parameters;

    bool is_initialized{};

    QString description_;
    bool image_visible{true};
    QString image_source;
    bool info_visible{true};
    QString series_;
    QString type_;
    QString amiibo_name_;
    QString custom_name;
    QString owner_;
    bool names_read_only{};
    QDate creation_date_{2000, 1, 1};
    bool creation_date_enabled{true};
    QDate modification_date_{2000, 1, 1};
    bool modification_date_enabled{true};
    QString game_id_label;
    QString game_id;
    bool game_id_visible{true};
    QString file_path;
};

class QtAmiiboSettings final : public QObject, public Core::Frontend::CabinetApplet {
    Q_OBJECT

public:
    explicit QtAmiiboSettings(MainWindow& parent);
    ~QtAmiiboSettings() override;

    void Close() const override;
    void ShowCabinetApplet(const Core::Frontend::CabinetCallback& callback_,
                           const Core::Frontend::CabinetParameters& parameters,
                           std::shared_ptr<Service::NFC::NfcDevice> nfp_device) const override;

signals:
    void MainWindowShowAmiiboSettings(const Core::Frontend::CabinetParameters& parameters,
                                      std::shared_ptr<Service::NFC::NfcDevice> nfp_device) const;
    void MainWindowRequestExit() const;

private:
    void MainWindowFinished(bool is_success, const std::string& name);

    mutable Core::Frontend::CabinetCallback callback;
};
