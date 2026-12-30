// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

#include "common/common_types.h"

namespace Core {
class System;
}

namespace Kernel {
class KThread;
}

namespace Core::Det {

extern bool g_enabled;

extern bool g_slices_requested;

extern std::atomic<u64> g_exclusive_fails;
extern std::atomic<u64> g_exclusive_fail_addr;

inline void NoteExclusiveResult(bool ok, u64 vaddr) {
    if (!ok && g_enabled) {
        g_exclusive_fails.fetch_add(1, std::memory_order_relaxed);
        g_exclusive_fail_addr.store(vaddr, std::memory_order_relaxed);
    }
}

inline bool Enabled() {
    return g_enabled;
}

void OnSvc(Core::System& system, const Kernel::KThread& thread, u32 imm,
           std::span<const u64, 8> in, std::span<const u64, 8> out);

void NoteIpc(std::string&& text);

void OnIpc(Core::System& system, const Kernel::KThread& requester, std::string_view service,
           u32 command, u32 type, u32 result, std::span<const u32> request,
           std::span<const u32> response, u64 buffers = 0);

void BeginLogRun();

void OnPresent(Core::System& system);

bool SliceTraceWanted(s64 now_ns);

void OnSlice(Core::System& system, std::size_t core, u64 thread_id, u64 pc, u64 lr, u64 halt);

void OnSched(Core::System& system, std::string&& text);

}
