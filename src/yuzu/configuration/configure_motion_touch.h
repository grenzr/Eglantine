// SPDX-FileCopyrightText: 2018 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <string>
#include <vector>

#include <QString>
#include <QStringList>

#include "common/common_types.h"
#include "common/settings.h"
#include "yuzu/util/qml_dialog.h"

class QCloseEvent;

namespace InputCommon {
class InputSubsystem;
}

namespace InputCommon::CemuhookUDP {
class CalibrationConfigurationJob;
}

class CalibrationConfigurationDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString statusText READ statusText NOTIFY textChanged)
    Q_PROPERTY(QString buttonText READ buttonText NOTIFY textChanged)

public:
    explicit CalibrationConfigurationDialog(QWidget* parent, const std::string& host, u16 port);
    ~CalibrationConfigurationDialog() override;

    [[nodiscard]] QString statusText() const {
        return status_text;
    }
    [[nodiscard]] QString buttonText() const {
        return button_text;
    }

    Q_INVOKABLE void finish();

signals:
    void textChanged();

private:
    QString status_text;
    QString button_text;
    std::unique_ptr<InputCommon::CemuhookUDP::CalibrationConfigurationJob> job;

    bool completed{};
    u16 min_x{};
    u16 min_y{};
    u16 max_x{};
    u16 max_y{};

    friend class ConfigureMotionTouch;
};

class ConfigureMotionTouch : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString calibrationText READ calibrationText NOTIFY calibrationChanged)
    Q_PROPERTY(bool calibrating READ calibrating NOTIFY calibrationChanged)
    Q_PROPERTY(QStringList touchMaps READ touchMaps NOTIFY touchMapsChanged)
    Q_PROPERTY(int touchMapIndex READ touchMapIndex WRITE setTouchMapIndex NOTIFY touchMapsChanged)
    Q_PROPERTY(QStringList servers READ servers NOTIFY serversChanged)
    Q_PROPERTY(int currentServer READ currentServer WRITE setCurrentServer NOTIFY serversChanged)
    Q_PROPERTY(QString serverAddress READ serverAddress WRITE setServerAddress NOTIFY
                   serverFieldsChanged)
    Q_PROPERTY(QString serverPort READ serverPort WRITE setServerPort NOTIFY serverFieldsChanged)
    Q_PROPERTY(bool testing READ testing NOTIFY testingChanged)

public:
    explicit ConfigureMotionTouch(QWidget* parent, InputCommon::InputSubsystem* input_subsystem_);
    ~ConfigureMotionTouch() override;

    [[nodiscard]] QString calibrationText() const;
    [[nodiscard]] bool calibrating() const {
        return calibration_in_progress;
    }
    [[nodiscard]] QStringList touchMaps() const;
    [[nodiscard]] int touchMapIndex() const {
        return touch_map_index;
    }
    void setTouchMapIndex(int index);
    [[nodiscard]] QStringList servers() const {
        return server_list;
    }
    [[nodiscard]] int currentServer() const {
        return current_server;
    }
    void setCurrentServer(int index);
    [[nodiscard]] QString serverAddress() const {
        return server_address;
    }
    void setServerAddress(const QString& value);
    [[nodiscard]] QString serverPort() const {
        return server_port;
    }
    void setServerPort(const QString& value);
    [[nodiscard]] bool testing() const {
        return udp_test_in_progress;
    }

    Q_INVOKABLE void addServer();
    Q_INVOKABLE void removeServer();
    Q_INVOKABLE void testServer();
    Q_INVOKABLE void configureTouchCalibration();
    Q_INVOKABLE void configureTouchFromButton();
    Q_INVOKABLE void cancel();

public slots:
    void ApplyConfiguration();
    void reject() override;

signals:
    void calibrationChanged();
    void touchMapsChanged();
    void serversChanged();
    void serverFieldsChanged();
    void testingChanged();

private:
    void closeEvent(QCloseEvent* event) override;
    void ShowUDPTestResult(bool result);
    void SetConfiguration();
    bool CanCloseDialog();
    std::string GetUDPServerString() const;

    InputCommon::InputSubsystem* input_subsystem;

    int min_x{};
    int min_y{};
    int max_x{};
    int max_y{};

    bool udp_test_in_progress{};
    bool calibration_in_progress{};

    QStringList server_list;
    int current_server{-1};
    QString server_address;
    QString server_port;

    std::vector<Settings::TouchFromButtonMap> touch_from_button_maps;
    int touch_map_index{-1};
};
