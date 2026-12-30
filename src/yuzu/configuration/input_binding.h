// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string>
#include <QString>

namespace Common {
class ParamPackage;
}

namespace InputCommon {
class InputSubsystem;
}

namespace InputBinding {

[[nodiscard]] QString GetKeyName(int key_code);
void SetAnalogParam(const Common::ParamPackage& input_param, Common::ParamPackage& analog_param,
                    const std::string& button_name);
QString ButtonToText(const InputCommon::InputSubsystem& input, const Common::ParamPackage& param);
QString AnalogToText(const InputCommon::InputSubsystem& input, const Common::ParamPackage& param,
                     const std::string& dir);

}
