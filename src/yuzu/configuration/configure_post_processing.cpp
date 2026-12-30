// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cmath>
#include <string>

#include <QCoreApplication>
#include <QUrl>
#include <QVariantMap>

#include "common/settings.h"
#include "video_core/post_processing/fx_chain.h"
#include "video_core/post_processing/fx_effect.h"
#include "video_core/post_processing/fx_preset.h"
#include "yuzu/configuration/configure_post_processing.h"

namespace {

std::array<float, 4> CurrentValue(int index, const VideoCore::FxUniformDesc& uniform) {
    auto& chain = VideoCore::FxChain::Instance();
    if (chain.HasValue(static_cast<size_t>(index), uniform.name)) {
        return chain.GetValue(static_cast<size_t>(index), uniform.name);
    }
    return uniform.default_value;
}

int SliderSteps(const VideoCore::FxUniformDesc& uniform) {
    const float span = uniform.ui_max - uniform.ui_min;
    const int steps = static_cast<int>(std::lround(span / uniform.ui_step));
    if (steps < 1) {
        return 1;
    }
    return steps;
}

QString FormatValue(const VideoCore::FxUniformDesc& uniform, float value) {
    if (uniform.kind == VideoCore::FxUniformKind::Floating) {
        return QString::number(value, 'f', 3);
    }
    return QString::number(static_cast<int>(std::lround(value)));
}

QString SlotLabel(const VideoCore::FxEffectDesc& effect, const std::string& technique) {
    const QString name = QString::fromStdString(effect.label);
    if (effect.techniques.size() == 1) {
        return name;
    }
    return name + QStringLiteral(" · ") + QString::fromStdString(technique);
}

const VideoCore::FxUniformDesc* FindSlotUniform(int slot, const QString& name) {
    const auto entries = VideoCore::FxChain::Instance().Entries();
    if (slot < 0 || static_cast<size_t>(slot) >= entries.size()) {
        return nullptr;
    }
    const VideoCore::FxEffectDesc* effect =
        VideoCore::FindFxEffect(entries[static_cast<size_t>(slot)].file);
    if (effect == nullptr) {
        return nullptr;
    }
    return VideoCore::FindFxUniform(*effect, name.toStdString());
}

QVariantMap DescribeUniform(int index, const VideoCore::FxUniformDesc& uniform) {
    const auto value = CurrentValue(index, uniform);
    QVariantMap item;
    item.insert(QStringLiteral("name"), QString::fromStdString(uniform.name));
    item.insert(QStringLiteral("label"), QString::fromStdString(uniform.label));
    item.insert(QStringLiteral("toolTip"), QString::fromStdString(uniform.tooltip));

    if (uniform.ui_type == VideoCore::FxUiType::CheckBox) {
        item.insert(QStringLiteral("kind"), QStringLiteral("check"));
        item.insert(QStringLiteral("checked"), value[0] != 0.0f);
        return item;
    }

    if (uniform.ui_type == VideoCore::FxUiType::Combo ||
        uniform.ui_type == VideoCore::FxUiType::Radio) {
        item.insert(QStringLiteral("kind"), QStringLiteral("combo"));
        QVariantList options;
        for (const auto& text : uniform.items) {
            options.push_back(QVariantMap{{QStringLiteral("text"), QString::fromStdString(text)}});
        }
        if (options.isEmpty()) {
            options.push_back(QVariantMap{
                {QStringLiteral("text"),
                 QCoreApplication::translate("ConfigurePostProcessing", "Enabled")}});
            options.push_back(QVariantMap{
                {QStringLiteral("text"),
                 QCoreApplication::translate("ConfigurePostProcessing", "Disabled")}});
        }
        const int current = static_cast<int>(std::lround(value[0]));
        item.insert(QStringLiteral("options"), options);
        item.insert(QStringLiteral("current"),
                    current >= 0 && current < options.size() ? current : -1);
        return item;
    }

    item.insert(QStringLiteral("kind"), QStringLiteral("slider"));
    QVariantList components;
    const QString label = QString::fromStdString(uniform.label);
    for (unsigned component = 0; component < uniform.components; ++component) {
        QVariantMap entry;
        entry.insert(QStringLiteral("label"),
                     uniform.components > 1 ? label + QStringLiteral(" [%1]").arg(component)
                                            : label);
        entry.insert(QStringLiteral("steps"), SliderSteps(uniform));
        entry.insert(QStringLiteral("value"),
                     static_cast<int>(
                         std::lround((value[component] - uniform.ui_min) / uniform.ui_step)));
        entry.insert(QStringLiteral("text"), FormatValue(uniform, value[component]));
        components.push_back(entry);
    }
    item.insert(QStringLiteral("components"), components);
    return item;
}

}

ConfigurePostProcessing::ConfigurePostProcessing(QWidget* parent) : QmlDialog(parent) {
    setObjectName(QStringLiteral("postProcessingDialog"));
    setWindowTitle(tr("Post-Processing Effects"));
    setMinimumWidth(560);
    setMinimumHeight(460);

    VideoCore::ReloadFxCatalog();
    VideoCore::ReloadFxPresetCatalog();
    VideoCore::FxChain::Instance().LoadFromSettings();
    VideoCore::FxChain::Instance().DropUnknownEntries();
    BuildEffectOptions();
    PopulatePresets();

    Expose(QStringLiteral("fx"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/PostProcessing.qml")});
}

ConfigurePostProcessing::~ConfigurePostProcessing() = default;

bool ConfigurePostProcessing::effectsEnabled() const {
    return Settings::values.post_shader_enabled.GetValue();
}

void ConfigurePostProcessing::setEffectsEnabled(bool enabled) {
    if (effectsEnabled() == enabled) {
        return;
    }
    Settings::values.post_shader_enabled.SetValue(enabled);
    emit enabledChanged();
}

void ConfigurePostProcessing::BuildEffectOptions() {
    effect_options.clear();
    for (const auto& effect : VideoCore::GetFxCatalog()) {
        if (!effect.Valid()) {
            continue;
        }
        for (const auto& technique : effect.techniques) {
            QVariantMap option;
            option.insert(QStringLiteral("text"), SlotLabel(effect, technique));
            option.insert(QStringLiteral("toolTip"), QString::fromStdString(effect.description));
            option.insert(QStringLiteral("file"), QString::fromStdString(effect.file));
            option.insert(QStringLiteral("technique"), QString::fromStdString(technique));
            effect_options.push_back(option);
        }
    }
}

bool ConfigurePostProcessing::hasUsableEffects() const {
    return !effect_options.isEmpty();
}

void ConfigurePostProcessing::PopulatePresets() {
    QString previous;
    if (preset_index > 0 && preset_index < preset_list.size()) {
        previous = preset_list[preset_index].toMap().value(QStringLiteral("name")).toString();
    }
    preset_list.clear();
    preset_list.push_back(QVariantMap{{QStringLiteral("text"), tr("None")},
                                      {QStringLiteral("name"), QString{}}});
    for (const auto& preset : VideoCore::GetFxPresetCatalog()) {
        const QString name = QString::fromStdString(preset.name);
        preset_list.push_back(QVariantMap{
            {QStringLiteral("text"), name},
            {QStringLiteral("name"), name},
            {QStringLiteral("toolTip"), QString::fromStdString(preset.description)}});
    }

    const auto find = [this](const QString& name) {
        for (qsizetype i = 1; i < preset_list.size(); ++i) {
            if (preset_list[i].toMap().value(QStringLiteral("name")).toString() == name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };
    preset_index = 0;
    if (const int restored = previous.isEmpty() ? -1 : find(previous); restored >= 0) {
        preset_index = restored;
    } else if (const int active = find(QString::fromStdString(VideoCore::GetActiveFxPreset()));
               active >= 0) {
        preset_index = active;
    }
    emit presetsChanged();
}

void ConfigurePostProcessing::setPresetIndex(int index) {
    if (index < 0 || index >= preset_list.size() || index == preset_index) {
        return;
    }
    preset_index = index;
    emit presetsChanged();
}

QString ConfigurePostProcessing::presetStatus() const {
    const std::string active = VideoCore::GetActiveFxPreset();
    if (active.empty()) {
        if (VideoCore::FxChain::Instance().Size() == 0) {
            return tr("No effects in use. Pick a preset and press Apply, or add effects one "
                      "by one.");
        }
        return tr("Custom chain. Pick a preset above and press Apply to replace it.");
    }
    if (VideoCore::IsActiveFxPresetModified()) {
        return tr("Active preset: %1 (modified). Press Reset Values to go back to how it ships.")
            .arg(QString::fromStdString(active));
    }
    return tr("Active preset: %1").arg(QString::fromStdString(active));
}

QVariantList ConfigurePostProcessing::chain() const {
    QVariantList list;
    const auto entries = VideoCore::FxChain::Instance().Entries();
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        const int index = static_cast<int>(i);
        QVariantMap slot;
        int selected = -1;
        for (qsizetype option = 0; option < effect_options.size(); ++option) {
            const QVariantMap map = effect_options[option].toMap();
            if (map.value(QStringLiteral("file")).toString().toStdString() == entry.file &&
                map.value(QStringLiteral("technique")).toString().toStdString() ==
                    entry.technique) {
                selected = static_cast<int>(option);
                break;
            }
        }
        slot.insert(QStringLiteral("option"), selected);
        slot.insert(QStringLiteral("canMoveUp"), index > 0);
        slot.insert(QStringLiteral("canMoveDown"), i + 1 < entries.size());

        QString problem;
        QVariantList uniforms;
        const VideoCore::FxEffectDesc* effect = VideoCore::FindFxEffect(entry.file);
        if (effect == nullptr) {
            problem = tr("Effect '%1' was not found.").arg(QString::fromStdString(entry.file));
        } else if (!effect->error.empty()) {
            problem =
                tr("Effect failed to compile:\n%1").arg(QString::fromStdString(effect->error));
        } else {
            std::string current_category;
            for (const auto& uniform : effect->uniforms) {
                if (uniform.category != current_category) {
                    current_category = uniform.category;
                    if (!current_category.empty()) {
                        uniforms.push_back(QVariantMap{
                            {QStringLiteral("kind"), QStringLiteral("category")},
                            {QStringLiteral("label"), QString::fromStdString(current_category)}});
                    }
                }
                uniforms.push_back(DescribeUniform(index, uniform));
            }
        }
        slot.insert(QStringLiteral("problem"), problem);
        slot.insert(QStringLiteral("uniforms"), uniforms);
        list.push_back(slot);
    }
    return list;
}

void ConfigurePostProcessing::ApplyStructuralChange() {
    VideoCore::FxChain::Instance().StoreToSettings();
    emit chainChanged();
}

void ConfigurePostProcessing::applyPreset() {
    if (preset_index <= 0 || preset_index >= preset_list.size()) {
        return;
    }
    const QString name = preset_list[preset_index].toMap().value(QStringLiteral("name")).toString();
    VideoCore::ApplyFxPreset(name.toStdString());
    ApplyStructuralChange();
}

void ConfigurePostProcessing::resetPresetValues() {
    const std::string active = VideoCore::GetActiveFxPreset();
    if (active.empty()) {
        return;
    }
    VideoCore::ApplyFxPreset(active);
    ApplyStructuralChange();
}

void ConfigurePostProcessing::savePreset(const QString& name) {
    if (name.trimmed().isEmpty()) {
        return;
    }
    VideoCore::SaveFxPreset(name.trimmed().toStdString(), std::string());
    PopulatePresets();
    emit chainChanged();
}

void ConfigurePostProcessing::clearChain() {
    VideoCore::FxChain::Instance().Clear();
    VideoCore::SetActiveFxPreset(std::string());
    preset_index = 0;
    emit presetsChanged();
    ApplyStructuralChange();
}

void ConfigurePostProcessing::addEffect(int option) {
    if (option < 0 || option >= effect_options.size()) {
        return;
    }
    const QVariantMap map = effect_options[option].toMap();
    VideoCore::FxChain::Instance().Append(
        map.value(QStringLiteral("file")).toString().toStdString(),
        map.value(QStringLiteral("technique")).toString().toStdString());
    ApplyStructuralChange();
}

void ConfigurePostProcessing::replaceEffect(int slot, int option) {
    if (slot < 0 || static_cast<size_t>(slot) >= VideoCore::FxChain::Instance().Size() ||
        option < 0 || option >= effect_options.size()) {
        return;
    }
    const QVariantMap map = effect_options[option].toMap();
    VideoCore::FxChain::Instance().Replace(
        static_cast<size_t>(slot), map.value(QStringLiteral("file")).toString().toStdString(),
        map.value(QStringLiteral("technique")).toString().toStdString());
    ApplyStructuralChange();
}

void ConfigurePostProcessing::moveEffect(int slot, int delta) {
    if (slot < 0 || static_cast<size_t>(slot) >= VideoCore::FxChain::Instance().Size()) {
        return;
    }
    VideoCore::FxChain::Instance().Move(static_cast<size_t>(slot), delta);
    ApplyStructuralChange();
}

void ConfigurePostProcessing::resetEffect(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= VideoCore::FxChain::Instance().Size()) {
        return;
    }
    VideoCore::FxChain::Instance().ResetValues(static_cast<size_t>(slot));
    ApplyStructuralChange();
}

void ConfigurePostProcessing::removeEffect(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= VideoCore::FxChain::Instance().Size()) {
        return;
    }
    VideoCore::FxChain::Instance().Remove(static_cast<size_t>(slot));
    ApplyStructuralChange();
}

void ConfigurePostProcessing::setToggle(int slot, const QString& name, bool checked) {
    if (FindSlotUniform(slot, name) == nullptr) {
        return;
    }
    std::array<float, 4> next{};
    if (checked) {
        next[0] = 1.0f;
    }
    VideoCore::FxChain::Instance().SetValue(static_cast<size_t>(slot), name.toStdString(), next);
    VideoCore::FxChain::Instance().StoreToSettings();
}

void ConfigurePostProcessing::setChoice(int slot, const QString& name, int index) {
    if (FindSlotUniform(slot, name) == nullptr) {
        return;
    }
    std::array<float, 4> next{};
    next[0] = static_cast<float>(index);
    VideoCore::FxChain::Instance().SetValue(static_cast<size_t>(slot), name.toStdString(), next);
    VideoCore::FxChain::Instance().StoreToSettings();
}

QString ConfigurePostProcessing::setSlider(int slot, const QString& name, int component,
                                           int steps) {
    const VideoCore::FxUniformDesc* desc = FindSlotUniform(slot, name);
    if (desc == nullptr || component < 0 || static_cast<unsigned>(component) >= desc->components) {
        return {};
    }
    auto next = CurrentValue(slot, *desc);
    next[static_cast<size_t>(component)] = desc->ui_min + static_cast<float>(steps) * desc->ui_step;
    VideoCore::FxChain::Instance().SetValue(static_cast<size_t>(slot), name.toStdString(), next);
    VideoCore::FxChain::Instance().StoreToSettings();
    return FormatValue(*desc, next[static_cast<size_t>(component)]);
}
