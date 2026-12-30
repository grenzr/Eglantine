// SPDX-FileCopyrightText: 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>

#include "common/dynamic_library.h"

namespace Core::Frontend {

class GraphicsContext {
public:
    virtual ~GraphicsContext() = default;

    virtual std::shared_ptr<Common::DynamicLibrary> GetDriverLibrary() {
        return {};
    }
};

}
