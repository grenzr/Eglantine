// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_audio.h"

#include <array>
#include <unordered_map>
#include <utility>

#include <QQuickWidget>
#include <QStringList>
#include <QUrl>
#include <QVariant>

#include "audio_core/sink/sink.h"
#include "audio_core/sink/sink_details.h"
#include "common/common_types.h"
#include "common/settings.h"
#include "common/settings_common.h"
#include "core/core.h"
#include "qt_common/config/shared_translation.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"

ConfigureAudio::ConfigureAudio(const Core::System& system_,
                               std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
                               const ConfigurationShared::Builder& builder, QWidget* parent)
    : QmlTab(std::move(group), parent), system{system_} {
    setAccessibleName(tr("Audio"));
    Setup(builder);
    SetConfiguration();
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureAudio.qml")));
}

ConfigureAudio::~ConfigureAudio() = default;

void ConfigureAudio::Setup(const ConfigurationShared::Builder& builder) {
    std::vector<Settings::BasicSetting*> settings;
    for (auto* setting : Settings::values.linkage.by_category[Settings::Category::Audio]) {
        settings.push_back(setting);
    }
    for (auto* setting : Settings::values.linkage.by_category[Settings::Category::SystemAudio]) {
        settings.push_back(setting);
    }
    for (auto* setting : UISettings::values.linkage.by_category[Settings::Category::UiAudio]) {
        settings.push_back(setting);
    }

    std::unordered_map<u32, ConfigurationShared::SettingRow*> built;
    std::vector<u32> remaining_ids;

    for (auto* setting : settings) {
        auto* row = builder.BuildRow(setting, apply_funcs, View());
        if (row == nullptr) {
            continue;
        }
        if (!row->Valid()) {
            row->deleteLater();
            continue;
        }
        const u32 id = setting->Id();
        if (id == Settings::values.sink_id.Id()) {
            sink_row_ = row;
        } else if (id == Settings::values.audio_output_device_id.Id()) {
            output_row_ = row;
        } else if (id == Settings::values.audio_input_device_id.Id()) {
            input_row_ = row;
        }
        built.emplace(id, row);
        remaining_ids.push_back(id);
    }

    const QString device_group = tr("Output & Devices");
    const std::array device_order{
        Settings::values.sink_id.Id(),
        Settings::values.audio_output_device_id.Id(),
        Settings::values.audio_input_device_id.Id(),
        Settings::values.sound_index.Id(),
    };
    for (const u32 id : device_order) {
        ConfigurationShared::TakeSettingRow(built, id, device_rows_, device_group);
    }

    const QString playback_group = tr("Volume & Latency");
    const std::array playback_order{
        Settings::values.volume.Id(),
        Settings::values.audio_muted.Id(),
        UISettings::values.mute_when_in_background.Id(),
        Settings::values.low_audio_latency.Id(),
    };
    for (const u32 id : playback_order) {
        ConfigurationShared::TakeSettingRow(built, id, playback_rows_, playback_group);
    }

    for (const u32 id : remaining_ids) {
        ConfigurationShared::TakeSettingRow(built, id, playback_rows_, playback_group);
    }

    InitializeAudioSinkOptions();

    if (sink_row_ != nullptr) {
        connect(sink_row_, &ConfigurationShared::SettingRow::currentIndexChanged, this,
                &ConfigureAudio::OnSinkChanged);
    }
    if (output_row_ != nullptr) {
        connect(output_row_, &ConfigurationShared::SettingRow::currentIndexChanged, this,
                &ConfigureAudio::OnOutputDeviceChanged);
    }
    if (input_row_ != nullptr) {
        connect(input_row_, &ConfigurationShared::SettingRow::currentIndexChanged, this,
                &ConfigureAudio::OnInputDeviceChanged);
    }

    if (!Settings::IsConfiguringGlobal()) {
        if (sink_row_ != nullptr) {
            sink_row_->EnableRestore();
            sink_row_->SetRestoreHandler([this] { RestoreSink(); });
        }
        if (output_row_ != nullptr) {
            output_row_->EnableRestore();
            output_row_->SetRestoreHandler([this] { RestoreOutputDevice(); });
        }
        if (input_row_ != nullptr) {
            input_row_->EnableRestore();
            input_row_->SetRestoreHandler([this] { RestoreInputDevice(); });
        }
    }
}

void ConfigureAudio::InitializeAudioSinkOptions() {
    if (sink_row_ == nullptr) {
        return;
    }
    QStringList texts;
    QList<u32> values;
    texts.push_back(QString::fromUtf8(AudioCore::Sink::auto_device_name));
    values.push_back(static_cast<u32>(Settings::AudioEngine::Auto));
    for (const auto id : AudioCore::Sink::GetSinkIDs()) {
        texts.push_back(QString::fromStdString(std::string{Settings::CanonicalizeEnum(id)}));
        values.push_back(static_cast<u32>(id));
    }
    sink_row_->SetCustomOptions(texts, values, 0);
}

void ConfigureAudio::SetConfiguration() {
    if (sink_row_ == nullptr || output_row_ == nullptr || input_row_ == nullptr) {
        return;
    }
    const bool previous_sink = updating_sink_;
    const bool previous_devices = updating_devices_;
    updating_sink_ = true;
    updating_devices_ = true;

    sink_row_->SetOptionValueProgrammatic(static_cast<u32>(Settings::values.sink_id.GetValue()));
    UpdateAudioDevices();
    SelectDeviceFromSettings(output_row_, Settings::values.audio_output_device_id.GetValue());
    SelectDeviceFromSettings(input_row_, Settings::values.audio_input_device_id.GetValue());

    updating_devices_ = previous_devices;
    updating_sink_ = previous_sink;

    if (!Settings::IsConfiguringGlobal()) {
        sink_row_->SetCustomized(!Settings::values.sink_id.UsingGlobal());
        output_row_->SetCustomized(!Settings::values.audio_output_device_id.UsingGlobal());
        input_row_->SetCustomized(!Settings::values.audio_input_device_id.UsingGlobal());
        output_row_->SetRestoreEnabled(GlobalSinkMatch());
        input_row_->SetRestoreEnabled(GlobalSinkMatch());
    }
}

void ConfigureAudio::UpdateAudioDevices() {
    if (sink_row_ == nullptr || output_row_ == nullptr || input_row_ == nullptr) {
        return;
    }
    const auto sink_id = static_cast<Settings::AudioEngine>(sink_row_->currentOptionValue());

    QStringList outputs;
    outputs.push_back(QString::fromUtf8(AudioCore::Sink::auto_device_name));
    for (const auto& device : AudioCore::Sink::GetDeviceListForSink(sink_id, false)) {
        outputs.push_back(QString::fromStdString(device));
    }
    output_row_->SetStringOptions(outputs, 0);

    QStringList inputs;
    inputs.push_back(QString::fromUtf8(AudioCore::Sink::auto_device_name));
    for (const auto& device : AudioCore::Sink::GetDeviceListForSink(sink_id, true)) {
        inputs.push_back(QString::fromStdString(device));
    }
    input_row_->SetStringOptions(inputs, 0);
}

void ConfigureAudio::SelectDeviceFromSettings(ConfigurationShared::SettingRow* row,
                                              const std::string& device_id) {
    if (row == nullptr) {
        return;
    }
    int index = row->FindOptionText(QString::fromStdString(device_id));
    if (index < 0) {
        index = 0;
    }
    row->SetOptionIndexProgrammatic(index);
}

bool ConfigureAudio::GlobalSinkMatch() const {
    if (sink_row_ == nullptr) {
        return false;
    }
    return static_cast<Settings::AudioEngine>(sink_row_->currentOptionValue()) ==
           Settings::values.sink_id.GetValue(true);
}

void ConfigureAudio::OnSinkChanged() {
    if (updating_sink_ || updating_devices_) {
        return;
    }
    if (Settings::IsConfiguringGlobal()) {
        const bool previous_devices = updating_devices_;
        updating_devices_ = true;
        UpdateAudioDevices();
        updating_devices_ = previous_devices;
        return;
    }

    Settings::values.sink_id.SetGlobal(false);
    Settings::values.audio_output_device_id.SetGlobal(false);
    Settings::values.audio_input_device_id.SetGlobal(false);

    if (sink_row_ != nullptr) {
        sink_row_->SetCustomized(true);
    }
    if (output_row_ != nullptr) {
        output_row_->SetCustomized(true);
    }
    if (input_row_ != nullptr) {
        input_row_->SetCustomized(true);
    }

    const bool match = GlobalSinkMatch();
    if (output_row_ != nullptr) {
        output_row_->SetRestoreEnabled(match);
    }
    if (input_row_ != nullptr) {
        input_row_->SetRestoreEnabled(match);
    }

    const bool previous_devices = updating_devices_;
    updating_devices_ = true;
    if (output_row_ != nullptr) {
        output_row_->SetOptionIndexProgrammatic(0);
    }
    if (input_row_ != nullptr) {
        input_row_->SetOptionIndexProgrammatic(0);
    }
    UpdateAudioDevices();
    updating_devices_ = previous_devices;
}

void ConfigureAudio::OnOutputDeviceChanged() {
    if (updating_devices_ || Settings::IsConfiguringGlobal() || output_row_ == nullptr) {
        return;
    }
    Settings::values.audio_output_device_id.SetGlobal(false);
    output_row_->SetCustomized(true);
    output_row_->SetRestoreEnabled(GlobalSinkMatch());
}

void ConfigureAudio::OnInputDeviceChanged() {
    if (updating_devices_ || Settings::IsConfiguringGlobal() || input_row_ == nullptr) {
        return;
    }
    Settings::values.audio_input_device_id.SetGlobal(false);
    input_row_->SetCustomized(true);
    input_row_->SetRestoreEnabled(GlobalSinkMatch());
}

void ConfigureAudio::RestoreSink() {
    if (Settings::IsConfiguringGlobal()) {
        return;
    }
    Settings::values.sink_id.SetGlobal(true);
    Settings::values.audio_output_device_id.SetGlobal(true);
    Settings::values.audio_input_device_id.SetGlobal(true);

    const bool previous_sink = updating_sink_;
    const bool previous_devices = updating_devices_;
    updating_sink_ = true;
    updating_devices_ = true;
    if (sink_row_ != nullptr) {
        sink_row_->SetOptionValueProgrammatic(
            static_cast<u32>(Settings::values.sink_id.GetValue(true)));
    }
    UpdateAudioDevices();
    if (output_row_ != nullptr) {
        SelectDeviceFromSettings(output_row_,
                                 Settings::values.audio_output_device_id.GetValue(true));
        output_row_->SetCustomized(false);
    }
    if (input_row_ != nullptr) {
        SelectDeviceFromSettings(input_row_,
                                 Settings::values.audio_input_device_id.GetValue(true));
        input_row_->SetCustomized(false);
    }
    if (output_row_ != nullptr) {
        output_row_->SetRestoreEnabled(GlobalSinkMatch());
    }
    if (input_row_ != nullptr) {
        input_row_->SetRestoreEnabled(GlobalSinkMatch());
    }
    updating_devices_ = previous_devices;
    updating_sink_ = previous_sink;
}

void ConfigureAudio::RestoreOutputDevice() {
    if (Settings::IsConfiguringGlobal()) {
        return;
    }
    Settings::values.audio_output_device_id.SetGlobal(true);
    const bool previous_devices = updating_devices_;
    updating_devices_ = true;
    if (output_row_ != nullptr) {
        SelectDeviceFromSettings(output_row_,
                                 Settings::values.audio_output_device_id.GetValue(true));
    }
    updating_devices_ = previous_devices;
}

void ConfigureAudio::RestoreInputDevice() {
    if (Settings::IsConfiguringGlobal()) {
        return;
    }
    Settings::values.audio_input_device_id.SetGlobal(true);
    const bool previous_devices = updating_devices_;
    updating_devices_ = true;
    if (input_row_ != nullptr) {
        SelectDeviceFromSettings(input_row_,
                                 Settings::values.audio_input_device_id.GetValue(true));
    }
    updating_devices_ = previous_devices;
}

void ConfigureAudio::ApplyConfiguration() {
    const bool is_powered_on = system.IsPoweredOn();
    for (const auto& apply_func : apply_funcs) {
        apply_func(is_powered_on);
    }
    if (sink_row_ == nullptr || output_row_ == nullptr || input_row_ == nullptr) {
        return;
    }
    Settings::values.sink_id.SetValue(
        static_cast<Settings::AudioEngine>(sink_row_->currentOptionValue()));
    Settings::values.audio_output_device_id.SetValue(
        output_row_->currentOptionText().toStdString());
    Settings::values.audio_input_device_id.SetValue(input_row_->currentOptionText().toStdString());
}

QVariantList ConfigureAudio::deviceRows() const {
    return ConfigurationShared::ToVariantList(device_rows_);
}

QVariantList ConfigureAudio::playbackRows() const {
    return ConfigurationShared::ToVariantList(playback_rows_);
}
