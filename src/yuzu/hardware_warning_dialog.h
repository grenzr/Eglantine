// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDialog>

#include "yuzu/hardware_warning.h"

class QCheckBox;

class HardwareWarningDialog final : public QDialog {
    Q_OBJECT

public:
    HardwareWarningDialog(const HardwareWarning::HardwareInfo& hardware,
                          const HardwareWarning::Result& result, QWidget* parent = nullptr);
    ~HardwareWarningDialog() override;

    [[nodiscard]] bool SkipWarning() const;

private:
    QCheckBox* skip_check = nullptr;
};
