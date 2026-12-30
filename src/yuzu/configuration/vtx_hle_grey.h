// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <vector>
#include <QObject>
#include <QString>

#include "common/settings_enums.h"
#include "common/vtx_hle_settings.h"

namespace ConfigurationShared {

class SettingRow;

class VtxHleGrey final : public QObject {
    Q_OBJECT

public:
    explicit VtxHleGrey(bool game_running, QObject* parent);
    ~VtxHleGrey() override;

    void Track(SettingRow* row, const Settings::VtxHle::Entry& entry);

    void SetPathSelection(Settings::GraphicsPath path);
    void SetSwitch2Program(bool switch2_program);
    void SetTargetIsRunningGame(bool is_running_game);

    void Refresh();

    [[nodiscard]] bool Active() const {
        return active;
    }

    [[nodiscard]] static QString ReasonText(Settings::VtxHle::Reason reason);
    [[nodiscard]] static QString LabelSuffix(Settings::VtxHle::Reason reason);

signals:
    void ActiveChanged(bool active);

private:
    struct Tracked;
    void Apply(Tracked& tracked) const;

    std::vector<Tracked> widgets;
    Settings::GraphicsPath selected;
    bool switch2_program{true};
    bool target_is_running_game;
    bool active{};
};

}
