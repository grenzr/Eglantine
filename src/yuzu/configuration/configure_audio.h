// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <string>
#include <vector>

#include <QVariantList>

#include "common/settings_enums.h"
#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

namespace ConfigurationShared {
class Builder;
class SettingRow;
}

class ConfigureAudio : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList deviceRows READ deviceRows CONSTANT)
    Q_PROPERTY(QVariantList playbackRows READ playbackRows CONSTANT)

public:
    explicit ConfigureAudio(const Core::System& system_,
                            std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
                            const ConfigurationShared::Builder& builder, QWidget* parent = nullptr);
    ~ConfigureAudio() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList deviceRows() const;
    [[nodiscard]] QVariantList playbackRows() const;

private:
    void Setup(const ConfigurationShared::Builder& builder);
    void InitializeAudioSinkOptions();
    void UpdateAudioDevices();
    void SelectDeviceFromSettings(ConfigurationShared::SettingRow* row,
                                  const std::string& device_id);
    void OnSinkChanged();
    void OnOutputDeviceChanged();
    void OnInputDeviceChanged();
    void RestoreSink();
    void RestoreOutputDevice();
    void RestoreInputDevice();
    [[nodiscard]] bool GlobalSinkMatch() const;

    const Core::System& system;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> device_rows_;
    std::vector<ConfigurationShared::SettingRow*> playback_rows_;
    ConfigurationShared::SettingRow* sink_row_{};
    ConfigurationShared::SettingRow* output_row_{};
    ConfigurationShared::SettingRow* input_row_{};
    bool updating_sink_{};
    bool updating_devices_{};
};
