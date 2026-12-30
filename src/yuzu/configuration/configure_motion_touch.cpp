// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2018 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <sstream>

#include <QCloseEvent>
#include <QRegularExpression>
#include <QUrl>

#include "common/logging.h"
#include "common/settings.h"
#include "input_common/drivers/udp_client.h"
#include "input_common/helpers/udp_protocol.h"
#include "input_common/main.h"
#include "yuzu/configuration/configure_motion_touch.h"
#include "yuzu/configuration/configure_touch_from_button.h"
#include "yuzu/util/qml_message_box.h"

CalibrationConfigurationDialog::CalibrationConfigurationDialog(QWidget* parent,
                                                               const std::string& host, u16 port)
    : QmlDialog(parent), status_text{tr("Communicating with the server...")},
      button_text{tr("Cancel")} {
    setObjectName(QStringLiteral("CalibrationConfigurationDialog"));

    using namespace InputCommon::CemuhookUDP;
    job = std::make_unique<CalibrationConfigurationJob>(
        host, port,
        [this](CalibrationConfigurationJob::Status status) {
            QMetaObject::invokeMethod(this, [status, this] {
                switch (status) {
                case CalibrationConfigurationJob::Status::Ready:
                    status_text = tr("Touch the top left corner <br>of your touchpad.");
                    break;
                case CalibrationConfigurationJob::Status::Stage1Completed:
                    status_text = tr("Now touch the bottom right corner <br>of your touchpad.");
                    break;
                case CalibrationConfigurationJob::Status::Completed:
                    status_text = tr("Configuration completed!");
                    button_text = tr("OK");
                    break;
                case CalibrationConfigurationJob::Status::Failed:
                    status_text = tr("Could not open the UDP input connection.");
                    break;
                default:
                    status_text.clear();
                    break;
                }
                emit textChanged();
            });
        },
        [this](u16 min_x_, u16 min_y_, u16 max_x_, u16 max_y_) {
            completed = true;
            min_x = min_x_;
            min_y = min_y_;
            max_x = max_x_;
            max_y = max_y_;
        });

    Expose(QStringLiteral("calibration"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/CalibrationConfiguration.qml")});
}

CalibrationConfigurationDialog::~CalibrationConfigurationDialog() = default;

void CalibrationConfigurationDialog::finish() {
    if (!completed) {
        job->Stop();
    }
    accept();
}

ConfigureMotionTouch::ConfigureMotionTouch(QWidget* parent,
                                           InputCommon::InputSubsystem* input_subsystem_)
    : QmlDialog(parent), input_subsystem{input_subsystem_} {
    setObjectName(QStringLiteral("ConfigureMotionTouch"));
    setWindowTitle(tr("Configure Motion / Touch"));
    SetConfiguration();
    Expose(QStringLiteral("motionTouch"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ConfigureMotionTouch.qml")});
}

ConfigureMotionTouch::~ConfigureMotionTouch() = default;

void ConfigureMotionTouch::SetConfiguration() {
    const Common::ParamPackage touch_param(Settings::values.touch_device.GetValue());

    touch_from_button_maps = Settings::values.touch_from_button_maps;
    touch_map_index = touch_from_button_maps.empty() ? -1 : 0;
    if (const auto index = Settings::values.touch_from_button_map_index.GetValue();
        static_cast<std::size_t>(index) < touch_from_button_maps.size()) {
        touch_map_index = static_cast<int>(index);
    }

    min_x = touch_param.Get("min_x", 100);
    min_y = touch_param.Get("min_y", 50);
    max_x = touch_param.Get("max_x", 1800);
    max_y = touch_param.Get("max_y", 850);

    server_address = QStringLiteral("127.0.0.1");
    server_port = QString::number(26760);

    std::stringstream ss(Settings::values.udp_input_servers.GetValue());
    std::string token;
    while (std::getline(ss, token, ',')) {
        server_list.append(QString::fromStdString(token));
    }
}

QString ConfigureMotionTouch::calibrationText() const {
    return QStringLiteral("(%1, %2) - (%3, %4)").arg(min_x).arg(min_y).arg(max_x).arg(max_y);
}

QStringList ConfigureMotionTouch::touchMaps() const {
    QStringList names;
    for (const auto& touch_map : touch_from_button_maps) {
        names.append(QString::fromStdString(touch_map.name));
    }
    return names;
}

void ConfigureMotionTouch::setTouchMapIndex(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= touch_from_button_maps.size() ||
        touch_map_index == index) {
        return;
    }
    touch_map_index = index;
    emit touchMapsChanged();
}

void ConfigureMotionTouch::setCurrentServer(int index) {
    if (index < -1 || index >= server_list.size() || current_server == index) {
        return;
    }
    current_server = index;
    emit serversChanged();
}

void ConfigureMotionTouch::setServerAddress(const QString& value) {
    if (server_address == value) {
        return;
    }
    server_address = value;
    emit serverFieldsChanged();
}

void ConfigureMotionTouch::setServerPort(const QString& value) {
    if (server_port == value) {
        return;
    }
    server_port = value;
    emit serverFieldsChanged();
}

void ConfigureMotionTouch::addServer() {
    const QRegularExpression re(QStringLiteral(
        R"re(^(?:(?:25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)\.){3}(?:25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)$)re"));
    bool ok;
    const QString server_string = tr("%1:%2").arg(server_address, server_port);
    const int port_number = server_port.toInt(&ok, 10);

    if (!ok) {
        QmlMessageBox::warning(this, tr("Eglantine"), tr("Port number has invalid characters"));
        return;
    }
    if (port_number < 0 || port_number > 65353) {
        QmlMessageBox::warning(this, tr("Eglantine"), tr("Port has to be in range 0 and 65353"));
        return;
    }
    if (!re.match(server_address).hasMatch()) {
        QmlMessageBox::warning(this, tr("Eglantine"), tr("IP address is not valid"));
        return;
    }
    if (server_list.contains(server_string)) {
        QmlMessageBox::warning(this, tr("Eglantine"), tr("This UDP server already exists"));
        return;
    }
    if (server_list.size() == 8) {
        QmlMessageBox::warning(this, tr("Eglantine"), tr("Unable to add more than 8 servers"));
        return;
    }

    server_list.append(server_string);
    current_server = static_cast<int>(server_list.size()) - 1;
    emit serversChanged();
}

void ConfigureMotionTouch::removeServer() {
    if (current_server < 0 || current_server >= server_list.size()) {
        return;
    }
    server_list.removeAt(current_server);
    current_server = std::min(current_server, static_cast<int>(server_list.size()) - 1);
    emit serversChanged();
}

void ConfigureMotionTouch::testServer() {
    udp_test_in_progress = true;
    emit testingChanged();
    InputCommon::CemuhookUDP::TestCommunication(
        server_address.toStdString(), static_cast<u16>(server_port.toInt()),
        [this] {
            LOG_INFO(Frontend, "UDP input test success");
            QMetaObject::invokeMethod(this, [this] { ShowUDPTestResult(true); });
        },
        [this] {
            LOG_ERROR(Frontend, "UDP input test failed");
            QMetaObject::invokeMethod(this, [this] { ShowUDPTestResult(false); });
        });
}

void ConfigureMotionTouch::configureTouchCalibration() {
    calibration_in_progress = true;
    emit calibrationChanged();
    CalibrationConfigurationDialog dialog(this, server_address.toStdString(),
                                          static_cast<u16>(server_port.toUInt()));
    dialog.exec();
    if (dialog.completed) {
        min_x = dialog.min_x;
        min_y = dialog.min_y;
        max_x = dialog.max_x;
        max_y = dialog.max_y;
        LOG_INFO(Frontend,
                 "UDP touchpad calibration config success: min_x={}, min_y={}, max_x={}, max_y={}",
                 min_x, min_y, max_x, max_y);
    } else {
        LOG_ERROR(Frontend, "UDP touchpad calibration config failed");
    }
    calibration_in_progress = false;
    emit calibrationChanged();
}

void ConfigureMotionTouch::closeEvent(QCloseEvent* event) {
    if (CanCloseDialog()) {
        event->accept();
    } else {
        event->ignore();
    }
}

void ConfigureMotionTouch::reject() {
    if (CanCloseDialog()) {
        QmlDialog::reject();
    }
}

void ConfigureMotionTouch::cancel() {
    reject();
}

void ConfigureMotionTouch::ShowUDPTestResult(bool result) {
    udp_test_in_progress = false;
    if (result) {
        QmlMessageBox::information(this, tr("Test Successful"),
                                   tr("Successfully received data from the server."));
    } else {
        QmlMessageBox::warning(this, tr("Test Failed"),
                               tr("Could not receive valid data from the server.<br>Please verify "
                                  "that the server is set up correctly and "
                                  "the address and port are correct."));
    }
    emit testingChanged();
}

void ConfigureMotionTouch::configureTouchFromButton() {
    ConfigureTouchFromButton dialog{this, touch_from_button_maps, input_subsystem,
                                    touch_map_index};
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    touch_from_button_maps = dialog.GetMaps();
    touch_map_index = touch_from_button_maps.empty()
                          ? -1
                          : std::clamp(dialog.GetSelectedIndex(), 0,
                                       static_cast<int>(touch_from_button_maps.size()) - 1);
    emit touchMapsChanged();
}

bool ConfigureMotionTouch::CanCloseDialog() {
    if (udp_test_in_progress) {
        QmlMessageBox::warning(this, tr("Eglantine"),
                               tr("UDP Test or calibration configuration is in progress.<br>Please "
                                  "wait for them to finish."));
        return false;
    }
    return true;
}

void ConfigureMotionTouch::ApplyConfiguration() {
    if (!CanCloseDialog()) {
        return;
    }

    Common::ParamPackage touch_param{};
    touch_param.Set("min_x", min_x);
    touch_param.Set("min_y", min_y);
    touch_param.Set("max_x", max_x);
    touch_param.Set("max_y", max_y);

    Settings::values.touch_device = touch_param.Serialize();
    Settings::values.touch_from_button_map_index = static_cast<u32>(std::max(touch_map_index, 0));
    Settings::values.touch_from_button_maps = touch_from_button_maps;
    Settings::values.udp_input_servers = GetUDPServerString();
    input_subsystem->ReloadInputDevices();

    accept();
}

std::string ConfigureMotionTouch::GetUDPServerString() const {
    return server_list.join(QLatin1Char{','}).toStdString();
}
