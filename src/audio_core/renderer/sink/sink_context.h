// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <span>
#include <string>

#include "audio_core/renderer/sink/sink_info_base.h"
#include "common/common_types.h"

namespace Common::SaveState {
class Archive;
}

namespace AudioCore::Renderer {
class SinkContext {
public:
    void Initialize(std::span<SinkInfoBase> sink_infos, u32 sink_count);

    SinkInfoBase* GetInfo(u32 index);

    u32 GetCount() const;

    void CaptureForSaveState(Common::SaveState::Archive& ar);
    bool RestoreForSaveState(Common::SaveState::Archive& ar, std::string& error, bool apply);

private:
    std::span<SinkInfoBase> sink_infos{};
    u32 sink_count{};
};

}
