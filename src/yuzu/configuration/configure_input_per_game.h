// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>

#include <QWidget>

#include "qt_common/config/qt_config.h"
#include "ui_configure_input_per_game.h"
#include "yuzu/configuration/input_profiles.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QSlider;

namespace Core {
class System;
}

class Config;

class ConfigureInputPerGame : public QWidget {
    Q_OBJECT

public:
    explicit ConfigureInputPerGame(Core::System& system_, QtConfig* config_,
                                   QWidget* parent = nullptr);

    void ApplyConfiguration();

private:
    void LoadConfiguration();

    void SaveConfiguration();

    std::unique_ptr<Ui::ConfigureInputPerGame> ui;
    std::unique_ptr<InputProfiles> profiles;

    std::array<QComboBox*, 8> profile_comboboxes;

    QCheckBox* sw2_override_check{};
    QCheckBox* sw2_mouse_enable_check{};
    QComboBox* sw2_mouse_hand_combo{};
    QSlider* sw2_mouse_sens_slider{};
    QLabel* sw2_mouse_sens_label{};
    QComboBox* sw2_gl_combo{};
    QComboBox* sw2_gr_combo{};
    QComboBox* sw2_c_combo{};

    Core::System& system;
    QtConfig* config;
};
