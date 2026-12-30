// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdlib>
#include <QPointer>

#include "common/settings.h"
#include "common/switches.h"
#include "core/hle/nvn/hle_running.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/vtx_hle_grey.h"

namespace ConfigurationShared {

struct VtxHleGrey::Tracked {
    QPointer<SettingRow> row;
    Settings::VtxHle::Reason reason;
};

VtxHleGrey::VtxHleGrey(bool game_running, QObject* parent)
    : QObject{parent}, selected{Settings::values.graphics_path.GetValue()},
      target_is_running_game{game_running} {}

VtxHleGrey::~VtxHleGrey() = default;

void VtxHleGrey::Track(SettingRow* row, const Settings::VtxHle::Entry& entry) {
    widgets.push_back({QPointer<SettingRow>{row}, entry.reason});
    Apply(widgets.back());
}

void VtxHleGrey::SetPathSelection(Settings::GraphicsPath path) {
    selected = path;
    Refresh();
}

void VtxHleGrey::SetSwitch2Program(bool is_switch2_program) {
    switch2_program = is_switch2_program;
    Refresh();
}

void VtxHleGrey::SetTargetIsRunningGame(bool is_running_game) {
    target_is_running_game = is_running_game;
    Refresh();
}

void VtxHleGrey::Refresh() {
    const Settings::VtxHle::PathQuery query{
        .game_running = target_is_running_game,
        .running_hle = target_is_running_game && Core::NvnHle::HleRunning(),
        .selected = selected,
        .switch2_program = switch2_program,
        .environment = Common::Switch::Get("EDEN_NX2_NVN_HLE"),
    };
    const bool now = Settings::VtxHle::IsActive(query);
    const bool changed = now != active;
    active = now;
    std::erase_if(widgets, [](const Tracked& tracked) { return tracked.row.isNull(); });
    for (Tracked& tracked : widgets) {
        Apply(tracked);
    }
    if (changed) {
        emit ActiveChanged(active);
    }
}

void VtxHleGrey::Apply(Tracked& tracked) const {
    if (tracked.row.isNull()) {
        return;
    }
    if (active) {
        tracked.row->SetUnavailable(ReasonText(tracked.reason), LabelSuffix(tracked.reason));
    } else {
        tracked.row->SetUnavailable(QString(), QString());
    }
}

QString VtxHleGrey::ReasonText(Settings::VtxHle::Reason reason) {
    switch (reason) {
    case Settings::VtxHle::Reason::EmulatedGpuOnly:
        return tr("Emulated GPU only (not used by NVN).\n"
                  "Switch 1 games and the Emulated GPU path still use it.");
    case Settings::VtxHle::Reason::NotYetSupported:
        return tr("Not yet supported on NVN (VTX-HLE).\n"
                  "The Emulated GPU path applies it.");
    }
    return {};
}

QString VtxHleGrey::LabelSuffix(Settings::VtxHle::Reason reason) {
    switch (reason) {
    case Settings::VtxHle::Reason::EmulatedGpuOnly:
        return tr(" (Emulated GPU only)");
    case Settings::VtxHle::Reason::NotYetSupported:
        return tr(" (not yet supported on NVN)");
    }
    return {};
}

}
