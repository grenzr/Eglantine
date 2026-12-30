// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QVariantList>

#include "yuzu/util/qml_dialog.h"

class ConfigurePostProcessing : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(bool effectsEnabled READ effectsEnabled WRITE setEffectsEnabled NOTIFY enabledChanged)
    Q_PROPERTY(QVariantList presets READ presets NOTIFY presetsChanged)
    Q_PROPERTY(int presetIndex READ presetIndex WRITE setPresetIndex NOTIFY presetsChanged)
    Q_PROPERTY(QString presetStatus READ presetStatus NOTIFY chainChanged)
    Q_PROPERTY(bool hasUsableEffects READ hasUsableEffects CONSTANT)
    Q_PROPERTY(QVariantList effectOptions READ effectOptions CONSTANT)
    Q_PROPERTY(QVariantList chain READ chain NOTIFY chainChanged)

public:
    explicit ConfigurePostProcessing(QWidget* parent = nullptr);
    ~ConfigurePostProcessing() override;

    [[nodiscard]] bool effectsEnabled() const;
    void setEffectsEnabled(bool enabled);
    [[nodiscard]] QVariantList presets() const {
        return preset_list;
    }
    [[nodiscard]] int presetIndex() const {
        return preset_index;
    }
    void setPresetIndex(int index);
    [[nodiscard]] QString presetStatus() const;
    [[nodiscard]] bool hasUsableEffects() const;
    [[nodiscard]] QVariantList effectOptions() const {
        return effect_options;
    }
    [[nodiscard]] QVariantList chain() const;

    Q_INVOKABLE void applyPreset();
    Q_INVOKABLE void resetPresetValues();
    Q_INVOKABLE void savePreset(const QString& name);
    Q_INVOKABLE void clearChain();
    Q_INVOKABLE void addEffect(int option);
    Q_INVOKABLE void replaceEffect(int slot, int option);
    Q_INVOKABLE void moveEffect(int slot, int delta);
    Q_INVOKABLE void resetEffect(int slot);
    Q_INVOKABLE void removeEffect(int slot);
    Q_INVOKABLE void setToggle(int slot, const QString& name, bool checked);
    Q_INVOKABLE void setChoice(int slot, const QString& name, int index);
    Q_INVOKABLE QString setSlider(int slot, const QString& name, int component, int steps);

signals:
    void enabledChanged();
    void presetsChanged();
    void chainChanged();

private:
    void ApplyStructuralChange();
    void PopulatePresets();
    void BuildEffectOptions();

    QVariantList preset_list;
    QVariantList effect_options;
    int preset_index{};
};
