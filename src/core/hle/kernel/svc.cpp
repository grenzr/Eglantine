// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-late


#include <cstdlib>
#include <cstring>
#include <type_traits>

#include "common/switches.h"
#include "core/arm/arm_interface.h"
#include "core/core.h"
#include "core/debugger/det_log.h"
#include "core/debugger/trace_hooks.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/svc.h"
#include "core/hle/kernel/k_readable_event.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/savestate/enabled.h"
#include "video_core/nx2_spikes.h"

namespace Kernel::Svc {

static uint32_t GetArg32(std::span<uint64_t, 8> args, int n) {
    return uint32_t(args[n]);
}

static void SetArg32(std::span<uint64_t, 8> args, int n, uint32_t result) {
    args[n] = result;
}

static uint64_t GetArg64(std::span<uint64_t, 8> args, int n) {
    return args[n];
}

static void SetArg64(std::span<uint64_t, 8> args, int n, uint64_t result) {
    args[n] = result;
}

template <typename To, typename From>
    requires((std::is_trivially_default_constructible_v<To> && std::is_trivially_copyable_v<To>) && std::is_trivially_copyable_v<From>)
static To Convert(const From& from) {
    To to{};
    if constexpr (sizeof(To) >= sizeof(From))
        std::memcpy(std::addressof(to), std::addressof(from), sizeof(From));
    else
        std::memcpy(std::addressof(to), std::addressof(from), sizeof(To));
    return to;
}
#include "core/hle/kernel/svc_wrappers.inc"

void Call(Core::System& system, u32 imm) {
    auto& kernel = system.Kernel();
    auto& process = GetCurrentProcess(kernel);
    std::array<uint64_t, 8> args;
    kernel.CurrentPhysicalCore().SaveSvcArguments(process, args);
    auto& current_thread = GetCurrentThread(kernel);
    current_thread.SetEnteredKernel();
    const bool save_states = Core::SaveState::Enabled();
    if (save_states) {
        current_thread.SetSvcEntrySnapshot(imm, args);
    }
    const auto svc_hook = Core::Trace::g_svc_hook.load(std::memory_order_relaxed);
    std::array<u64, 4> svc_in{};
    if (svc_hook != nullptr) {
        svc_in = {GetArg64(args, 0), GetArg64(args, 1), GetArg64(args, 2), GetArg64(args, 3)};
    }
    const bool det = Core::Det::Enabled();
    std::array<uint64_t, 8> det_in{};
    if (det) {
        det_in = args;
    }
    LOG_TRACE(Kernel_SVC, "{} [0]={:#x} [1]={:#x} [2]={:#x} [3]={:#x} [4]={:#x} [5]={:#x} [6]={:#x}",
        imm, GetArg64(args, 0), GetArg64(args, 1), GetArg64(args, 2),
        GetArg64(args, 3), GetArg64(args, 4), GetArg64(args, 5), GetArg64(args, 6));
    static const std::pair<u64, u64> trace_range = [] {
        const char* text = Common::Switch::Get("EDEN_NX2_SVC_TRACE");
        if (text == nullptr) return std::pair<u64, u64>{1, 0};
        const char* colon = std::strchr(text, ':');
        if (colon == nullptr) return std::pair<u64, u64>{0, ~u64{}};
        return std::pair<u64, u64>{std::strtoull(text, nullptr, 10), std::strtoull(colon + 1, nullptr, 10)};
    }();
    const u64 presents = Core::g_nx2_present_count.load(std::memory_order_relaxed);
    const bool svc_trace = presents >= trace_range.first && presents <= trace_range.second;
    if (svc_trace) {
        LOG_INFO(Kernel_SVC, "svc {:#04x} in  t{} [0]={:#x} [1]={:#x} [2]={:#x} [3]={:#x}", imm,
                 GetCurrentThread(kernel).GetThreadId(),
                 GetArg64(args, 0), GetArg64(args, 1), GetArg64(args, 2), GetArg64(args, 3));
        if (imm == 0x18) {
            std::string list;
            const s32 count = static_cast<s32>(GetArg64(args, 2));
            for (s32 i = 0; i < std::min(count, 8); ++i) {
                const u32 handle = process.GetMemory().Read32(GetArg64(args, 1) + 4 * i);
                KScopedAutoObject event =
                    process.GetHandleTable().GetObject<KReadableEvent>(kernel, handle);
                list += fmt::format(" {:#x}{}", handle,
                                    event.IsNotNull()
                                        ? "=" + Service::KernelHelpers::DebugEventName(event.GetPointerUnsafe())
                                        : std::string{});
            }
            LOG_INFO(Kernel_SVC, "svc 0x18 t{} waits on{}", GetCurrentThread(kernel).GetThreadId(), list);
        }
    }
    namespace Spikes = VideoCommon::Nx2Spikes;
    const bool spikes = Spikes::Counting();
    const auto started = spikes ? Spikes::Clock::now() : Spikes::Clock::time_point{};
    if (process.Is64Bit()) {
        Call64(system, imm, args);
    } else {
        Call32(system, imm, args);
    }
    if (spikes) {
        const auto time = Spikes::Clock::now() - started;
        Spikes::Note(Spikes::Event::Svc, time);
        switch (imm) {
        case 0x0B:
            Spikes::Note(Spikes::Event::SvcSleep, time);
            break;
        case 0x18:
            Spikes::Note(Spikes::Event::SvcWaitSync, time);
            break;
        case 0x1A:
        case 0x1B:
        case 0x1C:
        case 0x1D:
            Spikes::Note(Spikes::Event::SvcMutexCondvar, time);
            break;
        case 0x34:
        case 0x35:
            Spikes::Note(Spikes::Event::SvcAddressArbiter, time);
            break;
        case 0x21:
        case 0x22:
        case 0x43:
        case 0x44:
            Spikes::Note(Spikes::Event::SvcIpc, time);
            break;
        default:
            break;
        }
    }
    if (save_states) {
        auto& returning_thread = GetCurrentThread(kernel);
        returning_thread.ClearSvcEntrySnapshot();
        std::array<uint64_t, 8> override_args;
        if (returning_thread.TakeSvcReturnOverride(override_args)) {
            args = override_args;
        }
    }
    if (svc_trace) {
        LOG_INFO(Kernel_SVC, "svc {:#04x} out t{} [0]={:#x} [1]={:#x} [2]={:#x}", imm,
                 GetCurrentThread(kernel).GetThreadId(), GetArg64(args, 0), GetArg64(args, 1),
                 GetArg64(args, 2));
    }
    if (svc_hook != nullptr) {
        svc_hook(Core::Trace::SvcCall{
            .imm = imm,
            .thread_id = GetCurrentThread(kernel).GetThreadId(),
            .in = svc_in,
            .out = {GetArg64(args, 0), GetArg64(args, 1), GetArg64(args, 2)},
        });
    }
    if (det) {
        Core::Det::OnSvc(system, GetCurrentThread(kernel), imm, det_in, args);
    }
    kernel.CurrentPhysicalCore().LoadSvcArguments(process, args);
}

}
