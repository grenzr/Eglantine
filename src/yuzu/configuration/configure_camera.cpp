// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// Text : Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <memory>
#include <QtCore>
#if YUZU_USE_QT_MULTIMEDIA
#include <QCamera>
#include <QImageCapture>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#endif
#include <QTimer>
#include <QUrl>

#include "common/logging.h"
#include "common/settings.h"
#include "input_common/drivers/camera.h"
#include "input_common/main.h"
#include "yuzu/configuration/configure_camera.h"
#include "yuzu/util/qml_image_item.h"

namespace {
QImage BlankFrame() {
    QImage blank_image(320, 240, QImage::Format::Format_RGB32);
    blank_image.fill(Qt::black);
    return blank_image;
}
}

ConfigureCamera::ConfigureCamera(QWidget* parent, InputCommon::InputSubsystem*)
    : QmlDialog(parent) {
    setObjectName(QStringLiteral("ConfigureCamera"));
    setWindowTitle(tr("Configure Infrared Camera"));
    DisplayCapturedFrame(0, BlankFrame());
    LoadConfiguration();

    QmlItems::Register();
    Expose(QStringLiteral("camera"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ConfigureCamera.qml")});
}

ConfigureCamera::~ConfigureCamera() = default;

void ConfigureCamera::setDeviceIndex(int value) {
    value = std::clamp(value, 0, std::max(0, static_cast<int>(input_devices.size()) - 1));
    if (device_index == value) {
        return;
    }
    device_index = value;
    emit deviceIndexChanged();
}

void ConfigureCamera::previewCamera() {
#if YUZU_USE_QT_MULTIMEDIA
    bool camera_found = false;
    const auto& selected = input_devices[static_cast<std::size_t>(device_index)];
    const QList<QCameraDevice> cameras = QMediaDevices::videoInputs();
    for (const QCameraDevice& cameraDevice : cameras) {
        if (selected == cameraDevice.id().toStdString() || selected == "auto") {
            LOG_INFO(Frontend, "Selected Camera {} {}", cameraDevice.description().toStdString(),
                     cameraDevice.id().toStdString());
            if (cameraDevice.videoFormats().isEmpty()) {
                LOG_ERROR(Frontend, "Camera doesn't provide any video formats.");
                continue;
            }
            camera = std::make_unique<QCamera>(cameraDevice);
            camera_found = true;
            break;
        }
    }

    DisplayCapturedFrame(0, BlankFrame());

    if (!camera_found) {
        return;
    }

    capture_session = std::make_unique<QMediaCaptureSession>();
    camera_capture = std::make_unique<QImageCapture>();
    capture_session->setCamera(camera.get());
    capture_session->setImageCapture(camera_capture.get());
    connect(camera_capture.get(), &QImageCapture::imageCaptured, this,
            &ConfigureCamera::DisplayCapturedFrame);
    camera->start();

    pending_snapshots = 0;
    is_virtual_camera = false;

    camera_timer = std::make_unique<QTimer>();
    connect(camera_timer.get(), &QTimer::timeout, [this] {
        if (pending_snapshots > 5) {
            is_virtual_camera = true;
        }
        if (is_virtual_camera) {
            camera->stop();
            camera->start();
        }
        pending_snapshots++;
        camera_capture->capture();
    });

    camera_timer->start(250);
#endif
}

void ConfigureCamera::DisplayCapturedFrame(int, const QImage& img) {
    LOG_INFO(Frontend, "ImageCaptured {} {}", img.width(), img.height());
    current_frame = img.scaled(320, 240, Qt::AspectRatioMode::IgnoreAspectRatio,
                               Qt::TransformationMode::SmoothTransformation);
    pending_snapshots = 0;
    emit frameChanged();
}

void ConfigureCamera::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        setWindowTitle(tr("Configure Infrared Camera"));
    }
    QmlDialog::changeEvent(event);
}

void ConfigureCamera::ApplyConfiguration() {
    std::string current_device = input_devices[static_cast<std::size_t>(device_index)];
#ifdef _WIN32
    std::replace(current_device.begin(), current_device.end(), '\\', '|');
#endif
    Settings::values.ir_sensor_device.SetValue(current_device);
}

void ConfigureCamera::LoadConfiguration() {
    input_devices.clear();
    device_names.clear();
    input_devices.push_back("auto");
    device_names.append(tr("Auto"));
#if YUZU_USE_QT_MULTIMEDIA
    const auto cameras = QMediaDevices::videoInputs();
    for (const QCameraDevice& cameraDevice : cameras) {
        input_devices.push_back(cameraDevice.id().toStdString());
        device_names.append(cameraDevice.description());
    }
#endif

    std::string current_device = Settings::values.ir_sensor_device.GetValue();
#ifdef _WIN32
    std::replace(current_device.begin(), current_device.end(), '|', '\\');
#endif

    const auto devices_it = std::find(input_devices.begin(), input_devices.end(), current_device);
    device_index = devices_it != input_devices.end()
                       ? static_cast<int>(std::distance(input_devices.begin(), devices_it))
                       : 0;
}

void ConfigureCamera::restoreDefaults() {
    setDeviceIndex(0);
}
