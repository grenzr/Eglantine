// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QEvent>
#include <QVBoxLayout>

#include "hid_core/hid_core.h"
#include "yuzu/configuration/configure_debug_controller.h"
#include "yuzu/configuration/configure_input_player.h"

ConfigureDebugController::ConfigureDebugController(QWidget* parent,
                                                   InputCommon::InputSubsystem* input_subsystem,
                                                   InputProfiles* profiles,
                                                   Core::HID::HIDCore& hid_core, bool is_powered_on)
    : QDialog(parent),
      debug_controller(new ConfigureInputPlayer(this, 9, nullptr, input_subsystem, profiles,
                                                hid_core, is_powered_on, true)) {
    setObjectName(QStringLiteral("ConfigureDebugController"));
    setWindowTitle(tr("Configure Debug Controller"));
    resize(780, 760);

    debug_controller->SetDialogButtons(ConfigureInputPlayer::DialogButtons::OkCancel);
    connect(debug_controller, &ConfigureInputPlayer::dialogAccepted, this, &QDialog::accept);
    connect(debug_controller, &ConfigureInputPlayer::dialogRejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(debug_controller);
}

ConfigureDebugController::~ConfigureDebugController() = default;

void ConfigureDebugController::ApplyConfiguration() {
    debug_controller->ApplyConfiguration();
}

void ConfigureDebugController::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        setWindowTitle(tr("Configure Debug Controller"));
    }
    QDialog::changeEvent(event);
}
