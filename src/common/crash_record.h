// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2026 Lichii Project
// SPDX-License-Identifier: GPL-3.0-or-later
// Adapted from https://github.com/zortos293/Lichii/blob/main/src/common/crash_record.h

#pragma once

#include <filesystem>
#include <source_location>
#include <span>
#include <string>

#include "common/common_types.h"

namespace Common::CrashRecord {

enum class Kind {
    Crash,
    DeviceLost,
    OutOfMemory,
    Freeze,
    LaunchFailed,
};

struct ThreadStack {
    const char* thread = "";
    std::span<void* const> frames;
};

struct Failure {
    Kind kind{};
    const char* code = "";
    const char* where = "";
    const char* thread = "";
    const char* access = "";
    const char* error = "";
    std::span<void* const> frames;
    int elapsed_s = 0;
    int still_s = 0;
    bool ever_presented{false};
    std::span<const ThreadStack> threads;
    const char* gpu_fault = "";
};

void InstallHandlers();
void Enable(const std::filesystem::path& directory);
void Disable();
void Clear();
bool IsEnabled();
u32 ElapsedSeconds();
void MarkShutdownRequested();
void MarkForceStop();
void MarkShutdownComplete(bool abandoned);
std::filesystem::path CurrentPath();
void SetContext(std::string context);
void Write(const Failure& failure);
bool SetOutOfMemory(bool out_of_memory);
void WriteHere(Kind kind, std::source_location where = std::source_location::current(),
               const char* code = "", int elapsed_s = 0, int still_s = 0,
               bool ever_presented = false, const char* gpu_fault = "");
void WriteException(Kind kind, const void* exception_pointers, const char* code = "minidump");
void WriteFreeze(std::source_location where = std::source_location::current(),
                 const char* code = "", int elapsed_s = 0, int still_s = 0,
                 bool ever_presented = false);

}
