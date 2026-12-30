// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <memory>

#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include "qt_common/config/qt_config.h"
#include "yuzu/configuration/input_profiles.h"
#include "yuzu/util/qml_panel.h"

namespace Core {
class System;
}

class ConfigureInputPerGame : public QmlPanel {
    Q_OBJECT

    Q_PROPERTY(QStringList profileOptions READ profileOptions CONSTANT)
    Q_PROPERTY(QVariantList selections READ selections NOTIFY selectionsChanged)
    Q_PROPERTY(bool sw2Available READ sw2Available CONSTANT)
    Q_PROPERTY(bool sw2Override READ sw2Override NOTIFY sw2Changed)
    Q_PROPERTY(QVariantMap sw2Settings READ sw2Settings NOTIFY sw2Changed)
    Q_PROPERTY(QStringList sw2MouseHandOptions READ sw2MouseHandOptions CONSTANT)
    Q_PROPERTY(QStringList sw2ActionOptions READ sw2ActionOptions CONSTANT)

public:
    static constexpr std::size_t PlayerCount = 8;

    explicit ConfigureInputPerGame(Core::System& system_, QtConfig* config_,
                                   QWidget* parent = nullptr);
    ~ConfigureInputPerGame() override;

    void ApplyConfiguration();

    [[nodiscard]] QStringList profileOptions() const {
        return profile_options;
    }
    [[nodiscard]] QVariantList selections() const;
    [[nodiscard]] bool sw2Available() const;
    [[nodiscard]] bool sw2Override() const {
        return sw2_override_;
    }
    [[nodiscard]] QVariantMap sw2Settings() const;
    [[nodiscard]] QStringList sw2MouseHandOptions() const {
        return sw2_mouse_hand_options_;
    }
    [[nodiscard]] QStringList sw2ActionOptions() const {
        return sw2_action_options_;
    }

    Q_INVOKABLE void setSelection(int player_index, int option_index);
    Q_INVOKABLE void setSw2Override(bool override);
    Q_INVOKABLE void setSw2Int(const QString& key, int value);
    Q_INVOKABLE void setSw2Bool(const QString& key, bool value);

signals:
    void selectionsChanged();
    void sw2Changed();

private:
    void LoadConfiguration();
    void SaveConfiguration();

    std::unique_ptr<InputProfiles> profiles;
    QStringList profile_options;
    std::array<int, PlayerCount> selected{};

    bool sw2_override_{};
    bool sw2_mouse_enabled_{true};
    int sw2_mouse_hand_{};
    int sw2_mouse_sensitivity_{100};
    int sw2_gl_action_{};
    int sw2_gr_action_{};
    int sw2_c_action_{};
    QStringList sw2_mouse_hand_options_;
    QStringList sw2_action_options_;

    Core::System& system;
    QtConfig* config;
};
