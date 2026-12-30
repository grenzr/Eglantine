// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// Text : Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <string>
#include <vector>

#include <QImage>
#include <QStringList>

#include "yuzu/util/qml_dialog.h"

class QTimer;
class QCamera;
class QImageCapture;
class QMediaCaptureSession;

namespace InputCommon {
class InputSubsystem;
}

class ConfigureCamera : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QStringList devices READ devices CONSTANT)
    Q_PROPERTY(int deviceIndex READ deviceIndex WRITE setDeviceIndex NOTIFY deviceIndexChanged)
    Q_PROPERTY(QImage frame READ frame NOTIFY frameChanged)

public:
    explicit ConfigureCamera(QWidget* parent, InputCommon::InputSubsystem* input_subsystem_);
    ~ConfigureCamera() override;

    void ApplyConfiguration();

    [[nodiscard]] QStringList devices() const {
        return device_names;
    }
    [[nodiscard]] int deviceIndex() const {
        return device_index;
    }
    void setDeviceIndex(int value);
    [[nodiscard]] QImage frame() const {
        return current_frame;
    }

    Q_INVOKABLE void restoreDefaults();
    Q_INVOKABLE void previewCamera();

signals:
    void deviceIndexChanged();
    void frameChanged();

private:
    void changeEvent(QEvent* event) override;
    void LoadConfiguration();
    void DisplayCapturedFrame(int requestId, const QImage& img);

    int pending_snapshots{};
#if YUZU_USE_QT_MULTIMEDIA
    bool is_virtual_camera{};
    std::unique_ptr<QCamera> camera;
    std::unique_ptr<QImageCapture> camera_capture;
    std::unique_ptr<QMediaCaptureSession> capture_session;
#endif
    std::unique_ptr<QTimer> camera_timer;
    std::vector<std::string> input_devices;
    QStringList device_names;
    int device_index{};
    QImage current_frame;
};
