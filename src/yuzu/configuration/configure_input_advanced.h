// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>

#include <QColor>
#include <QColorDialog>
#include <QVariantList>
#include <QVariantMap>

#include "yuzu/configuration/qml_tab.h"

namespace Core::HID {
class HIDCore;
}

class QTimer;

class ConfigureInputAdvanced : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList playerColors READ playerColors NOTIFY playerColorsChanged)
    Q_PROPERTY(int playerColorsRevision READ playerColorsRevision NOTIFY playerColorsChanged)
    Q_PROPERTY(QVariantMap options READ options NOTIFY optionsChanged)
    Q_PROPERTY(bool cameraAvailable READ cameraAvailable CONSTANT)
    Q_PROPERTY(bool isWindows READ isWindows CONSTANT)
    Q_PROPERTY(bool sw2Available READ sw2Available CONSTANT)
    Q_PROPERTY(QVariantMap sw2Settings READ sw2Settings NOTIFY sw2SettingsChanged)
    Q_PROPERTY(QVariantMap sw2MouseSlotSettings READ sw2MouseSlotSettings NOTIFY sw2SettingsChanged)
    Q_PROPERTY(QString sw2StatusText READ sw2StatusText NOTIFY sw2StateChanged)
    Q_PROPERTY(QString sw2ScannerBadge READ sw2ScannerBadge NOTIFY sw2StateChanged)
    Q_PROPERTY(bool sw2Scanning READ sw2Scanning NOTIFY sw2StateChanged)
    Q_PROPERTY(int sw2ScanRemainingSeconds READ sw2ScanRemainingSeconds NOTIFY sw2StateChanged)
    Q_PROPERTY(QVariantList sw2Devices READ sw2Devices NOTIFY sw2DevicesChanged)
    Q_PROPERTY(QVariantList sw2FinderTiles READ sw2FinderTiles NOTIFY sw2StateChanged)

public:
    explicit ConfigureInputAdvanced(Core::HID::HIDCore& hid_core_, QWidget* parent = nullptr);
    ~ConfigureInputAdvanced() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override {}
    void ReloadSwitch2Controls();

    [[nodiscard]] QVariantList playerColors() const;
    [[nodiscard]] int playerColorsRevision() const {
        return player_colors_revision_;
    }
    Q_INVOKABLE QString playerColorAt(int player_index, int color_index) const;
    Q_INVOKABLE void setPlayerColors(int player_index, const QVariantList& colors);
    [[nodiscard]] QVariantMap options() const {
        return options_;
    }
    [[nodiscard]] bool cameraAvailable() const;
    [[nodiscard]] bool isWindows() const;
    [[nodiscard]] bool sw2Available() const;
    [[nodiscard]] QVariantMap sw2Settings() const {
        return sw2_settings_;
    }
    [[nodiscard]] QVariantMap sw2MouseSlotSettings() const {
        return sw2_mouse_slot_settings_;
    }
    [[nodiscard]] QString sw2StatusText() const {
        return sw2_status_text_;
    }
    [[nodiscard]] QString sw2ScannerBadge() const {
        return sw2_scanner_badge_;
    }
    [[nodiscard]] bool sw2Scanning() const {
        return sw2_scanning_;
    }
    [[nodiscard]] int sw2ScanRemainingSeconds() const {
        return sw2_scan_remaining_seconds_;
    }
    [[nodiscard]] QVariantList sw2Devices() const {
        return sw2_devices_;
    }
    [[nodiscard]] QVariantList sw2FinderTiles() const {
        return sw2_finder_tiles_;
    }

    Q_INVOKABLE void chooseColor(int player_index, int button_index);
    Q_INVOKABLE void setOption(const QString& key, bool value);
    Q_INVOKABLE void setSw2Int(const QString& key, int value);
    Q_INVOKABLE void setSw2Bool(const QString& key, bool value);
    Q_INVOKABLE void openDebugControllerDialog();
    Q_INVOKABLE void openTouchscreenConfigDialog();
    Q_INVOKABLE void openMotionTouchConfigDialog();
    Q_INVOKABLE void openRingControllerDialog();
    Q_INVOKABLE void openCameraDialog();
    Q_INVOKABLE void openSwitch2ConfigDialog();
    Q_INVOKABLE void toggleSw2Scan();
    Q_INVOKABLE void restartSw2Scan();
    Q_INVOKABLE void toggleSw2JoinSplit();
    Q_INVOKABLE void sw2FinderTap(int slot);
    Q_INVOKABLE void sw2FinderHold(int slot);
    Q_INVOKABLE void sw2FinderRing(int slot, int duration_ms);
    Q_INVOKABLE void sw2FinderStop();
    Q_INVOKABLE void applySw2MousePreset(int preset_index);
    Q_INVOKABLE void setSw2MouseSlotInt(const QString& key, int value);
    Q_INVOKABLE void setSw2MouseSlotBool(const QString& key, bool value);
    Q_INVOKABLE void openSwitch2MouseDialog();

signals:
    void CallDebugControllerDialog();
    void CallTouchscreenConfigDialog();
    void CallMotionTouchConfigDialog();
    void CallRingControllerDialog();
    void CallCameraDialog();
    void CallSwitch2ConfigDialog();
    void playerColorsChanged();
    void optionsChanged();
    void sw2SettingsChanged();
    void sw2StateChanged();
    void sw2DevicesChanged();

private:
    void LoadConfiguration();
    void RefreshSwitch2Status();
    void ReloadSwitch2MouseSlotControls();

    std::array<std::array<QColor, 4>, 8> controllers_colors;
    QVariantMap options_;
    QVariantMap sw2_settings_;
    QVariantMap sw2_mouse_slot_settings_;
    QString sw2_status_text_;
    QString sw2_scanner_badge_;
    QString sw2_device_signature_;
    QVariantList sw2_devices_;
    QVariantList sw2_finder_tiles_;
    bool sw2_scanning_ = false;
    QTimer* sw2_status_timer_ = nullptr;

    QColorDialog* color_dialog_ = nullptr;
    int color_player_{-1};
    int color_button_{-1};
    QColor color_previous_;
    int sw2_scan_remaining_seconds_{0};
    int player_colors_revision_{0};

    Core::HID::HIDCore& hid_core;
};
