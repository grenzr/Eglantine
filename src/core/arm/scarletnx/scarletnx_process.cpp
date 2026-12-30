// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <optional>

#ifndef _WIN32
#include <signal.h>
#ifdef __APPLE__
#include <sys/ucontext.h>
#else
#include <ucontext.h>
#endif
#endif

#include "common/cityhash.h"
#include "common/fs/fs.h"
#include "common/fs/path_util.h"
#include "common/logging.h"
#include "common/settings.h"
#include "common/switches.h"
#include "core/arm/scarletnx/scarletnx_api.h"
#include "core/arm/scarletnx/scarletnx_aot_profile.h"
#include "core/arm/scarletnx/scarletnx_jit_budget.h"
#include "core/arm/scarletnx/scarletnx_process.h"
#include "core/arm/scarletnx/scarletnx_x64_store.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/device_memory.h"
#include "core/hardware_properties.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/nvn/bridge.h"
#include "core/memory.h"

#ifdef _WIN32
#include <windows.h>
#ifdef ARCHITECTURE_x86_64
#include "core/arm/scarletnx/scarletnx_win64_store.h"
#endif
#endif

namespace Core {

namespace {

constexpr u64 CodeWindowSize = 128 * 1024;

constexpr u64 CodeWindow(u64 pc) {
    return pc & ~(CodeWindowSize - 1);
}

size_t ReadJitBudget() {
    const auto budget = ParseScarletNxJitBudget(Common::Switch::Get("EDEN_SCARLETNX_JIT_BUDGET"));
    if (!budget) {
        LOG_WARNING(Core_ARM, "Invalid EDEN_SCARLETNX_JIT_BUDGET (expected {}..{}); using {}",
                    ScarletNxDefaultJitBudget, ScarletNxMaxJitBudget, ScarletNxDefaultJitBudget);
    }
    return budget.value_or(ScarletNxDefaultJitBudget);
}

thread_local ScarletNxFaultScope* g_fault_scope{};
std::once_flag handler_installed;

#ifndef _WIN32
static struct {
    struct sigaction old_sigsegv;
    struct sigaction old_sigbus;
} g_snx_data;

void ChainSignal(int sig, siginfo_t* info, void* raw_context) {
    const struct sigaction& old = sig == SIGSEGV ? g_snx_data.old_sigsegv : g_snx_data.old_sigbus;
    if (old.sa_flags & SA_SIGINFO) {
        old.sa_sigaction(sig, info, raw_context);
    } else if (old.sa_handler == SIG_DFL) {
        signal(sig, SIG_DFL);
    } else if (old.sa_handler != SIG_IGN) {
        old.sa_handler(sig);
    }
}

#endif


#if defined(ARCHITECTURE_x86_64) && !defined(_WIN32)
bool TryCompleteCachedStore(ScarletNxFaultScope& scope, ucontext_t& context, u64 fault_address) {
    const auto* code = reinterpret_cast<const u8*>(context.uc_mcontext.gregs[REG_RIP]);
    if (code == nullptr) {
        return false;
    }
    const auto& g = context.uc_mcontext.gregs;
    const std::array<u64, 16> regs{
        static_cast<u64>(g[REG_RAX]), static_cast<u64>(g[REG_RCX]),
        static_cast<u64>(g[REG_RDX]), static_cast<u64>(g[REG_RBX]),
        static_cast<u64>(g[REG_RSP]), static_cast<u64>(g[REG_RBP]),
        static_cast<u64>(g[REG_RSI]), static_cast<u64>(g[REG_RDI]),
        static_cast<u64>(g[REG_R8]),  static_cast<u64>(g[REG_R9]),
        static_cast<u64>(g[REG_R10]), static_cast<u64>(g[REG_R11]),
        static_cast<u64>(g[REG_R12]), static_cast<u64>(g[REG_R13]),
        static_cast<u64>(g[REG_R14]), static_cast<u64>(g[REG_R15]),
    };
    ScarletNxX64::Store store;
    if (!ScarletNxX64::DecodeStore(code, regs, reinterpret_cast<uintptr_t>(scope.arena), fault_address,
                                   Memory::YUZU_PAGESIZE, store)) {
        return false;
    }
    const void* data{};
    if (store.source == ScarletNxX64::Store::Source::Register) {
        data = &regs[store.index];
    } else if (store.source == ScarletNxX64::Store::Source::Xmm) {
        if (context.uc_mcontext.fpregs == nullptr || store.index >= 16) {
            return false;
        }
        data = reinterpret_cast<const u8*>(&context.uc_mcontext.fpregs->_xmm[store.index]) +
               store.source_offset;
    } else {
        data = store.immediate.data();
    }
    if (!scope.memory->WriteBlock(store.address, data, store.size)) {
        return false;
    }
    context.uc_mcontext.gregs[REG_RIP] += static_cast<greg_t>(store.length);
    scope.last_attempt = {};
    scope.fault = {};
    return true;
}
#endif

#ifdef _WIN32
bool ViewPermitsAccess(const ScarletNxFaultScope& scope, const ScarletNxFault& fault) {
    MEMORY_BASIC_INFORMATION view{};
    return VirtualQuery(scope.arena + fault.address, &view, sizeof(view)) &&
           view.State == MEM_COMMIT &&
           (view.Protect == PAGE_READWRITE || (!fault.IsWrite() && view.Protect == PAGE_READONLY));
}
#endif

bool RetryFault(ScarletNxFaultScope* scope, ScarletNxFault fault) {
    const u64 guest_address = fault.address;
    const u64 page = guest_address >> Memory::YUZU_PAGEBITS;
    if (page < scope->page_table->entries.size()) {
        static_assert(std::atomic<u64>::is_always_lock_free);
        const auto& entry = scope->page_table->entries[page];
        auto raw = entry.Raw();
#ifdef _WIN32
        if (fault.protection_fault) {
            constexpr unsigned MaxWaits = 8;
            for (unsigned attempt = 0;
                 static_cast<Common::PageType>(raw.type) == Common::PageType::Memory; ++attempt) {
                if (ViewPermitsAccess(*scope, fault)) {
                    return true;
                }
                if (attempt == MaxWaits) {
                    break;
                }
                Sleep(1);
                raw = entry.Raw();
            }
        }
#endif
        using Entry = Common::PageTable::PageEntryData;
        if (fault.protection_fault &&
            (fault.access == ScarletNxAccess::Read || fault.IsWrite()) &&
            static_cast<Common::PageType>(raw.type) == Common::PageType::Memory) {
            raw = std::bit_cast<Entry::Data>(scope->memory->ReadFastmemPageEntry(*scope->page_table, page));
        }
        fault.page_type = static_cast<Common::PageType>(raw.type);
        fault.block = Entry::ExtractBlock(raw);
        fault.marked = raw.marked != 0;
        if (const auto ptr = Entry::ExtractPointer(raw, true)) {
            fault.backing = ptr + guest_address;
        }
    }

    const auto& attempt = scope->last_attempt;
    const bool same_attempt = attempt.exception && attempt.address == fault.address &&
                              attempt.host_pc == fault.host_pc &&
                              attempt.IsWrite() == fault.IsWrite();
    const u64 now_ns =
        static_cast<u64>(std::chrono::steady_clock::now().time_since_epoch().count());
    if (!same_attempt || now_ns - scope->last_protection_retry_ns > 10'000'000ULL) {
        scope->protection_retries = 0;
    }
    auto action = fault.SelectAction(attempt);
    const bool protection_data =
        fault.protection_fault &&
        (fault.access == ScarletNxAccess::Read || fault.IsWrite());
    if (action == ScarletNxFaultAction::NotCachedBacking && protection_data &&
        fault.page_type == Common::PageType::Memory) {
        if (scope->protection_retries < 16) {
            ++scope->protection_retries;
            scope->last_protection_retry_ns = now_ns;
            scope->last_attempt = fault;
            scope->last_attempt_returned = true;
            return true;
        }
    } else if (action == ScarletNxFaultAction::RetryAlreadyRequested && protection_data &&
               fault.page_type == Common::PageType::RasterizerCachedMemory &&
               scope->protection_retries < 256) {
        action = fault.IsWrite() ? ScarletNxFaultAction::InvalidateCache
                                 : ScarletNxFaultAction::ReadCache;
    }
    if (action == ScarletNxFaultAction::ReadCache ||
        action == ScarletNxFaultAction::InvalidateCache) {
        ++scope->protection_retries;
        scope->last_protection_retry_ns = now_ns;
        scope->last_attempt = fault;
        u8 ignored{};
        scope->last_attempt_returned =
            action == ScarletNxFaultAction::InvalidateCache
                ? scope->memory->InvalidateNCE(guest_address & ~Memory::YUZU_PAGEMASK,
                                               Memory::YUZU_PAGESIZE)
                : scope->memory->ReadBlock(guest_address, &ignored, sizeof(ignored));
        if (scope->last_attempt_returned) {
#ifdef _WIN32
            if (ViewPermitsAccess(*scope, fault)) {
                scope->last_attempt = {};
            }
#endif
            return true;
        }
    }

    scope->fault = fault;
    scope->action = action;
    return false;
}

#ifdef _WIN32
#ifdef ARCHITECTURE_x86_64
bool CompleteCachedStore(ScarletNxFaultScope& scope, CONTEXT& context) {
    const auto& fault = scope.fault;
    if (scope.action != ScarletNxFaultAction::RetryAlreadyRequested || !fault.IsWrite() ||
        !scope.last_attempt_returned) {
        return false;
    }

    if (!ScarletNxWin64::TryStore<Memory::YUZU_PAGESIZE>(
            context, reinterpret_cast<uintptr_t>(scope.arena), fault.address,
            [&](u64 address, const void* data, size_t size) {
                return scope.memory->WriteBlock(address, data, size);
            })) {
        return false;
    }
    scope.last_attempt = {};
    scope.fault = {};
    return true;
}
#endif

LONG CALLBACK FaultHandler(EXCEPTION_POINTERS* info) {
    auto* const scope = g_fault_scope;
    const auto& record = *info->ExceptionRecord;
    if (!scope || record.ExceptionCode != EXCEPTION_ACCESS_VIOLATION ||
        record.NumberParameters < 2) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    const auto address = record.ExceptionInformation[1] - reinterpret_cast<uintptr_t>(scope->arena);
    if (address >= scope->arena_size) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    auto& context = *info->ContextRecord;
    const auto access = record.ExceptionInformation[0];
    const ScarletNxFault fault{
        .address = address,
#ifdef ARCHITECTURE_arm64
        .host_pc = context.Pc,
#else
        .host_pc = context.Rip,
#endif
        .access = access == 0 ? ScarletNxAccess::Read
                  : access == 1 ? ScarletNxAccess::Write
                  : access == 8 ? ScarletNxAccess::Execute : ScarletNxAccess::Unknown,
        .exception = record.ExceptionCode,
        .protection_fault = access == 0 || access == 1,
    };
    g_fault_scope = nullptr;
    bool handled = RetryFault(scope, fault);
#ifdef ARCHITECTURE_x86_64
    if (!handled) {
        handled = CompleteCachedStore(*scope, context);
    }
#endif
    if (handled) {
        g_fault_scope = scope;
    } else {
#ifdef ARCHITECTURE_arm64
        context.Pc = reinterpret_cast<uintptr_t>(scope->abort_guest);
        context.X0 = reinterpret_cast<uintptr_t>(scope->guest);
#else
        context.Rsp = (context.Rsp & ~u64{15}) - 40;
        context.Rip = reinterpret_cast<uintptr_t>(scope->abort_guest);
        context.Rcx = reinterpret_cast<uintptr_t>(scope->guest);
#endif
    }
    return EXCEPTION_CONTINUE_EXECUTION;
}
#else
void FaultHandler(int sig, siginfo_t* info, void* raw_context) {
    ScarletNxFaultScope* const scope = g_fault_scope;
    const auto address = reinterpret_cast<uintptr_t>(info->si_addr);
    const auto guest_address = scope ? address - reinterpret_cast<uintptr_t>(scope->arena) : 0;
    if (!scope || info->si_code <= 0 || guest_address >= scope->arena_size) {
        ChainSignal(sig, info, raw_context);
        return;
    }

    ScarletNxFault fault{.address = guest_address, .exception = static_cast<u32>(sig),
                         .signal_code = info->si_code,
                         .protection_fault = sig == SIGSEGV && info->si_code == SEGV_ACCERR};
    if (raw_context) {
        const auto* context = static_cast<ucontext_t*>(raw_context);
        const auto& machine = context->uc_mcontext;
#if defined(__APPLE__)
        fault.host_pc = machine->__ss.__pc;
        const u64 syndrome = machine->__es.__esr;
        fault.access = Arm64PageAccess(syndrome);
        if (sig == SIGBUS && (syndrome & 0x3c) == 0x0c) {
            fault.protection_fault = true;
        }
#elif defined(__FreeBSD__)
        fault.host_pc = machine.mc_rip;
        fault.access = X86PageAccess(machine.mc_err);
#elif defined(ARCHITECTURE_arm64)
        fault.host_pc = machine.pc;
        fault.access = LinuxArm64PageAccess(machine.__reserved);
#else
        fault.host_pc = static_cast<u64>(machine.gregs[REG_RIP]);
        if (machine.gregs[REG_TRAPNO] == 14) {
            fault.access = X86PageAccess(static_cast<u64>(machine.gregs[REG_ERR]));
        }
#endif
    }
#if defined(ARCHITECTURE_x86_64) && !defined(_WIN32)
    if (raw_context && fault.IsWrite() && fault.protection_fault) {
        const u64 guest_page = guest_address >> Memory::YUZU_PAGEBITS;
        if (guest_page < scope->page_table->entries.size() &&
            scope->page_table->entries[guest_page].Type() ==
                Common::PageType::RasterizerCachedMemory &&
            TryCompleteCachedStore(*scope, *static_cast<ucontext_t*>(raw_context), guest_address)) {
            return;
        }
    }
#endif
    if (!RetryFault(scope, fault)) {
        siglongjmp(scope->env, 1);
    }
}
#endif

}

class ScarletNxProfile {
    using Clock = std::chrono::steady_clock;
    using Nanoseconds = std::chrono::nanoseconds;

    struct Counter {
        u64 calls{};
        u64 successes{};
        u64 ns{};
        u64 bytes{};
    };

public:
    ScarletNxProfile(size_t jit_budget, bool inprocess_loader, bool file_backed_rx)
        : m_jit_budget{jit_budget}, m_inprocess_loader{inprocess_loader},
          m_file_backed_rx{file_backed_rx} {}

    enum Stage : size_t {
        Query, CompileLockWait, Recheck, Snapshot, Library, Publish, Discard, StageCount,
    };
    enum Outcome : size_t {
        Published, AlreadyKnown, InvalidatedBefore, InvalidatedAfter, NotExecutable,
        SnapshotFailed, CompileFailed, MissingEntry, OutcomeCount,
    };

    struct ResolveData {
        Clock::time_point start = Clock::now();
        Clock::time_point stage_start = start;
        std::array<Counter, StageCount> stages{};
        std::array<Counter, SNX_PROFILE_STAGE_COUNT> library{};
    };

    class ResolveSample {
    public:
        explicit ResolveSample(ScarletNxProfile* profile) : m_profile{profile} {
            if (m_profile) {
                m_data.emplace(ResolveData{});
            }
        }

        ~ResolveSample() {
            if (m_data) {
                m_profile->Complete(*m_data, outcome, Elapsed(Clock::now() - m_data->start));
            }
        }

        void Start() {
            if (m_data) {
                m_data->stage_start = Clock::now();
            }
        }

        void Record(Stage stage, bool success = true, u64 bytes = 0) {
            if (m_data) {
                m_data->stages[stage] = {1, success, Elapsed(Clock::now() - m_data->stage_start),
                                         bytes};
            }
        }

        void AttachLibrary(snx_recompiler* recompiler) {
            if (m_data) {
                snx_recompiler_set_profile(recompiler, &LibrarySample, &*m_data);
            }
        }

        void DetachLibrary(snx_recompiler* recompiler) {
            if (m_data) {
                snx_recompiler_set_profile(recompiler, nullptr, nullptr);
            }
        }

        Outcome outcome{MissingEntry};

    private:
        static void LibrarySample(void* context, snx_profile_stage stage, uint64_t ns,
                                  uint64_t bytes, int success) {
            auto& data = *static_cast<ResolveData*>(context);
            Add(data.library[stage], {1, success != 0, ns, bytes});
        }

        ScarletNxProfile* m_profile;
        std::optional<ResolveData> m_data;
    };

    void CountDispatch(const ScarletNxProcess::Function& function) {
        auto& counter = function.entry  ? m_dispatch_hit
                        : function.failed ? m_dispatch_failed
                                          : m_dispatch_resolve;
        counter.fetch_add(1, std::memory_order_relaxed);
    }

    void Report(std::string_view reason) {
        std::array<Counter, StageCount> resolve;
        std::array<Counter, SNX_PROFILE_STAGE_COUNT> library;
        std::array<u64, OutcomeCount> outcomes;
        u64 count;
        u64 total_ns;
        {
            std::scoped_lock lk{m_lock};
            resolve = m_resolve;
            library = m_library;
            outcomes = m_outcomes;
            count = m_count;
            total_ns = m_total_ns;
        }

        constexpr std::array resolve_labels{
            "exec_query", "compile_lock_wait", "recheck", "snapshot", "library", "publish", "discard",
        };
        constexpr std::array library_labels{
            "discovery", "cache_lookup", "cache_read", "cache_image_load",
            "native_units", "native_metadata",
            "link", "image_load", "image_write", "dlopen", "cache_write",
            "inprocess_load", "inprocess_map", "inprocess_descriptor",
            "rx_file_write", "rx_file_map",
        };
        constexpr std::array outcome_labels{
            "published", "already_known", "invalidated_before", "invalidated_after",
            "not_executable", "snapshot_failed", "compile_failed", "missing_entry",
        };
        const auto hit = m_dispatch_hit.load(std::memory_order_relaxed);
        const auto failed = m_dispatch_failed.load(std::memory_order_relaxed);
        const auto requested = m_dispatch_resolve.load(std::memory_order_relaxed);
        std::string outcome_text;
        for (size_t i = 0; i < outcomes.size(); ++i) {
            fmt::format_to(std::back_inserter(outcome_text), " {}={}", outcome_labels[i],
                           outcomes[i]);
        }
        LOG_INFO(Core_ARM,
                 "ScarletNX profile {}: elapsed_ms={:.3f} resolves={} resolve_total_ms={:.3f} "
                 "dispatch_misses={} dispatch_hit={} dispatch_failed={} dispatch_resolve={} "
                 "jit_budget={} jit_loader={} jit_rx={}{}",
                 reason, Milliseconds(Elapsed(Clock::now() - m_start)), count, Milliseconds(total_ns),
                 hit + failed + requested, hit, failed, requested, m_jit_budget,
                 m_inprocess_loader ? "inprocess" : "dlopen",
                 m_file_backed_rx ? "disk" : m_inprocess_loader ? "anonymous" : "legacy",
                 outcome_text);
        LOG_INFO(Core_ARM, "ScarletNX profile {} resolve stages (calls/ok/ms/bytes), resolves={}:{}",
                 reason, count, Format(resolve_labels, resolve));
        LOG_INFO(Core_ARM, "ScarletNX profile {} library stages (calls/ok/ms/bytes), resolves={}:{}",
                 reason, count, Format(library_labels, library));
        snx_unit_cache_stats cache{};
        snx_recompiler_unit_cache_stats(&cache);
        LOG_INFO(Core_ARM,
                 "ScarletNX profile {} object cache: units={} bytes={} limit={} hits={} misses={} "
                 "evicted={}",
                 reason, cache.units, cache.bytes, cache.limit, cache.hits, cache.misses,
                 cache.evicted);

        const auto time = [&](snx_profile_stage stage) { return library[stage].ns; };
        u64 resolve_stages_ns = 0;
        for (const auto& stage : resolve) {
            resolve_stages_ns += stage.ns;
        }
        const auto library_stages_ns =
            time(SNX_PROFILE_DISCOVERY) + time(SNX_PROFILE_CACHE_LOOKUP) +
            time(SNX_PROFILE_NATIVE_UNITS) + time(SNX_PROFILE_NATIVE_METADATA) +
            time(SNX_PROFILE_LINK) +
            time(SNX_PROFILE_IMAGE_LOAD) + time(SNX_PROFILE_CACHE_WRITE);
        LOG_INFO(Core_ARM,
                 "ScarletNX profile {} exclusive ms, resolves={}: resolve_other={:.3f} "
                 "library_other={:.3f} cache_lookup={:.3f} image_load_both={:.3f} "
                 "inprocess_load={:.3f} inprocess_map={:.3f}",
                 reason, count, DifferenceMs(total_ns, resolve_stages_ns),
                 DifferenceMs(resolve[Library].ns, library_stages_ns),
                 DifferenceMs(time(SNX_PROFILE_CACHE_LOOKUP),
                              time(SNX_PROFILE_CACHE_READ) + time(SNX_PROFILE_CACHE_IMAGE_LOAD)),
                 DifferenceMs(time(SNX_PROFILE_IMAGE_LOAD) + time(SNX_PROFILE_CACHE_IMAGE_LOAD),
                              time(SNX_PROFILE_IMAGE_WRITE) + time(SNX_PROFILE_DLOPEN) +
                                  time(SNX_PROFILE_INPROCESS_LOAD)),
                 DifferenceMs(time(SNX_PROFILE_INPROCESS_LOAD),
                              time(SNX_PROFILE_INPROCESS_MAP) + time(SNX_PROFILE_INPROCESS_DESCRIPTOR)),
                 DifferenceMs(time(SNX_PROFILE_INPROCESS_MAP),
                              time(SNX_PROFILE_RX_FILE_WRITE) + time(SNX_PROFILE_RX_FILE_MAP)));
    }

private:
    static u64 Elapsed(Clock::duration duration) {
        return static_cast<u64>(std::chrono::duration_cast<Nanoseconds>(duration).count());
    }

    static double Milliseconds(u64 ns) {
        return static_cast<double>(ns) / 1'000'000;
    }

    static double DifferenceMs(u64 inclusive, u64 children) {
        return Milliseconds(inclusive - std::min(inclusive, children));
    }

    static void Add(Counter& total, const Counter& sample) {
        total.calls += sample.calls;
        total.successes += sample.successes;
        total.ns += sample.ns;
        total.bytes += sample.bytes;
    }

    template <size_t Size>
    static std::string Format(const std::array<const char*, Size>& names,
                              const std::array<Counter, Size>& counters) {
        std::string text;
        for (size_t i = 0; i < Size; ++i) {
            const auto& c = counters[i];
            fmt::format_to(std::back_inserter(text), " {}={}/{}/{:.3f}/{}", names[i], c.calls,
                           c.successes, Milliseconds(c.ns), c.bytes);
        }
        return text;
    }

    void Complete(const ResolveData& sample, Outcome outcome, u64 ns) {
        bool milestone;
        {
            std::scoped_lock lk{m_lock};
            for (size_t i = 0; i < m_resolve.size(); ++i) {
                Add(m_resolve[i], sample.stages[i]);
            }
            for (size_t i = 0; i < m_library.size(); ++i) {
                Add(m_library[i], sample.library[i]);
            }
            ++m_outcomes[outcome];
            m_total_ns += ns;
            milestone = ++m_count % 4096 == 0;
        }
        if (milestone) {
            Report("milestone");
        }
    }

    const size_t m_jit_budget;
    const bool m_inprocess_loader;
    const bool m_file_backed_rx;
    Clock::time_point m_start = Clock::now();
    std::mutex m_lock;
    std::array<Counter, StageCount> m_resolve{};
    std::array<Counter, SNX_PROFILE_STAGE_COUNT> m_library{};
    std::array<u64, OutcomeCount> m_outcomes{};
    u64 m_count{};
    u64 m_total_ns{};
    std::atomic<u64> m_dispatch_hit{};
    std::atomic<u64> m_dispatch_failed{};
    std::atomic<u64> m_dispatch_resolve{};
};

void InstallScarletNxFaultHandler() {
    std::call_once(handler_installed, [] {
#ifdef _WIN32
        const auto handler = AddVectoredExceptionHandler(1, &FaultHandler);
        ASSERT_MSG(handler, "Failed to install the ScarletNX fastmem handler");
#else
        struct sigaction action {};
        action.sa_flags = SA_SIGINFO;
        action.sa_sigaction = &FaultHandler;
        sigemptyset(&action.sa_mask);
        sigaction(SIGSEGV, &action, &g_snx_data.old_sigsegv);
        sigaction(SIGBUS, &action, &g_snx_data.old_sigbus);
#endif
    });
}

void SetScarletNxFaultScope(ScarletNxFaultScope* scope) {
    g_fault_scope = scope;
}

u64 ScarletNxTicks() {
    return g_fault_scope->timing->GetClockTicks();
}

ScarletNxProcess::ScarletNxProcess(System& system, Kernel::KProcess& process)
    : m_system{system}
    , m_process{process}
    , m_arena{system.DeviceMemory().buffer.VirtualBasePointer()}
    , m_compile_instruction_budget{ReadJitBudget()}
{
    InstallScarletNxFaultHandler();

    const char* unit_cache = Common::Switch::Get("EDEN_SCARLETNX_UNIT_CACHE");
    const bool unit_cache_enabled = unit_cache && std::string_view{unit_cache} == "1";
    const char* disk_cache = Common::Switch::Get("EDEN_SCARLETNX_DISK_CACHE");
    const bool disk_cache_enabled = !disk_cache || std::string_view{disk_cache} != "0";
#ifdef _WIN32
    constexpr bool inprocess_loader = true;
    constexpr bool file_backed_rx = false;
    constexpr bool fresh_image_loader = false;
    constexpr bool delta_loader = false;
    constexpr bool prune_rtlib = false;
#elif defined(__linux__) && defined(ARCHITECTURE_x86_64)
    const char* loader = Common::Switch::Get("EDEN_SCARLETNX_INPROCESS_LOADER");
    const bool inprocess_loader =
        loader ? std::string_view{loader} == "1" : snx_recompiler_inprocess_loader_supported() != 0;
    const bool fresh_image_loader = inprocess_loader;
    const bool delta_loader = inprocess_loader;
    const char* prune_helpers = Common::Switch::Get("EDEN_SCARLETNX_PRUNE_HELPERS");
    const bool prune_rtlib = !prune_helpers || std::string_view{prune_helpers} != "0";
    const char* backing = Common::Switch::Get("EDEN_SCARLETNX_FILE_RX");
    const bool file_backed_rx_requested = inprocess_loader && backing && std::string_view{backing} == "1";
    const bool file_backed_rx = file_backed_rx_requested && disk_cache_enabled;
    if (file_backed_rx_requested && !disk_cache_enabled) {
        LOG_WARNING(Core_ARM, "ScarletNX disk RX requires the disk cache; using anonymous RX");
    }
#else
    constexpr bool inprocess_loader = false;
    constexpr bool file_backed_rx = false;
    constexpr bool fresh_image_loader = false;
    constexpr bool delta_loader = false;
    constexpr bool prune_rtlib = false;
#endif
    if (const char* value = Common::Switch::Get("EDEN_SCARLETNX_PROFILE");
        value && std::string_view{value} == "1") {
        m_profile = std::make_unique<ScarletNxProfile>(m_compile_instruction_budget, inprocess_loader,
                                                       file_backed_rx);
        LOG_INFO(Core_ARM,
                 "ScarletNX profile enabled: jit_budget={} jit_loader={} jit_rx={}",
                 m_compile_instruction_budget, inprocess_loader ? "inprocess" : "dlopen",
                 file_backed_rx ? "disk" : inprocess_loader ? "anonymous" : "legacy");
    }

    std::string cache_path;
    bool use_cache = false;
    if (disk_cache_enabled) {
        const auto cache = Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) / "scarletnx-sail";
        if (process.Is64Bit() && Common::FS::CreateDirs(cache)) {
            m_aot_profile = std::make_unique<ScarletNxAotProfile>(
                cache / fmt::format("aot-profile-v2-{:016x}.txt", process.GetProgramId()));
        }
        if (fresh_image_loader && !file_backed_rx) {
            LOG_INFO(Core_ARM, "ScarletNX in-process loader skips the persistent module cache");
        } else {
            cache_path = Common::FS::PathToUTF8String(cache);
            use_cache = true;
        }
    } else {
        LOG_INFO(Core_ARM, "ScarletNX persistent module cache disabled");
    }

    bool cache_warned = false;
    m_recompilers.reserve(Hardware::NUM_CPU_CORES);
    m_free_recompilers.reserve(Hardware::NUM_CPU_CORES);
    for (size_t i = 0; i < Hardware::NUM_CPU_CORES; ++i) {
        auto* recompiler = snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE);
        ASSERT(recompiler && "cannot create the recompiler");
        snx_recompiler_set_unit_cache(recompiler, unit_cache_enabled);
        snx_recompiler_set_jobs(recompiler, 2);
        snx_recompiler_set_hook_direct_calls(recompiler, 1);
        snx_recompiler_set_local_links(recompiler, 1);
        snx_recompiler_set_prune_rtlib(recompiler, prune_rtlib);
        if (process.IsSwitch2()) {
            snx_recompiler_set_a64_target(recompiler, SNX_RECOMPILER_A64_MAX);
        }
        if (delta_loader) {
            snx_recompiler_set_inprocess_delta_loader(recompiler, 1);
        }
        if (file_backed_rx) {
            snx_recompiler_set_file_backed_rx(recompiler, 1);
        }
        if (use_cache && snx_recompiler_set_cache(recompiler, cache_path.c_str()) != 0 &&
            !cache_warned) {
            cache_warned = true;
            LOG_WARNING(Core_ARM, "no code cache: {}", snx_recompiler_error(recompiler));
        }
        m_recompilers.push_back(recompiler);
        m_free_recompilers.push_back(recompiler);
    }
    if (process.Is64Bit()) {
        const u64 begin = GetInteger(m_process.GetEntryPoint());
        const u64 code_size = m_process.GetCodeSize();
        if (code_size <= UINT64_MAX - begin) {
            EnableSharedDispatch(begin, begin + code_size);
        }
    }
}

ScarletNxProcess::~ScarletNxProcess() {
    if (m_profile) {
        m_profile->Report("shutdown");
    }
    for (const auto& [_, modules] : m_windows) {
        for (const auto& module : modules) {
            snx_recompiled_free(module.mod);
        }
    }
    for (auto* module : m_retired_modules) {
        snx_recompiled_free(module);
    }
    for (auto* recompiler : m_recompilers) {
        snx_recompiler_free(recompiler);
    }
    snx_arm_exec_free(m_exec32);
}

ScarletNxProcess::RecompilerLease::RecompilerLease(ScarletNxProcess& process)
    : m_process{process}, m_recompiler{process.BorrowRecompiler()} {}

ScarletNxProcess::RecompilerLease::~RecompilerLease() {
    m_process.ReturnRecompiler(m_recompiler);
}

snx_recompiler* ScarletNxProcess::BorrowRecompiler() {
    std::unique_lock lk{m_recompiler_mutex};
    m_recompiler_cv.wait(lk, [&] { return !m_free_recompilers.empty(); });
    auto* recompiler = m_free_recompilers.back();
    m_free_recompilers.pop_back();
    return recompiler;
}

void ScarletNxProcess::ReturnRecompiler(snx_recompiler* recompiler) {
    std::scoped_lock lk{m_recompiler_mutex};
    m_free_recompilers.push_back(recompiler);
    m_recompiler_cv.notify_one();
}

bool ScarletNxProcess::ShouldUse(System& system, const Kernel::KProcess& process) {
    if (Settings::values.cpu_backend.GetValue() != Settings::CpuBackend::ScarletNx)
        return false;
    const auto fallback = [](std::string_view reason) {
        LOG_WARNING(Core_ARM, "ScarletNX: {}; using Dynarmic", reason);
        return false;
    };
    if (!process.IsApplication())
        return fallback("only runs the application process");
    if (system.DebuggerEnabled() ||
        Settings::values.cpu_accuracy.GetValue() == Settings::CpuAccuracy::Debugging)
        return fallback("does not support the debugger");
    const auto& buffer = system.DeviceMemory().buffer;
    const bool fastmem = Settings::IsFastmemEnabled() && buffer.VirtualBasePointer() &&
                         buffer.VirtualSize() >= (process.Is64Bit() ? ArenaSize : u64{1} << 32);
    if (const auto reason =
            MemoryModeFallback(fastmem, Settings::values.use_reactive_flushing.GetValue());
        !reason.empty()) {
        return fallback(reason);
    }
    if (snx_recompiler_abi() != SNX_ABI || !snx_recompiler_has(SNX_RECOMPILER_FLAG_NATIVE))
        return fallback("incompatible recompiler library");
    return true;
}

std::optional<ScarletNxProcess::CodeRange> ScarletNxProcess::GetCodeRange(u64 pc) const {
    const auto& page_table = m_process.GetPageTable().GetBasePageTable();
    Kernel::KMemoryInfo info;
    Kernel::Svc::PageInfo page_info;
    if (pc % sizeof(u32) != 0 || page_table.QueryInfo(&info, &page_info, pc).IsError()) {
        return {};
    }
    if (!True(info.GetPermission() & Kernel::KMemoryPermission::UserExecute)) {
        const auto& bridge = NvnHle::Bridge::Instance();
        if (!bridge.IsActive() || pc - bridge.RegionBase() >= NvnHle::Thunk::CodeBytes ||
            (info.GetPermission() & Kernel::KMemoryPermission::UserRead) !=
                Kernel::KMemoryPermission::UserRead) {
            return {};
        }
        const auto slot = static_cast<u32>((pc - bridge.RegionBase()) / NvnHle::Thunk::SlotBytes);
        return CodeRange{bridge.RegionBase() + NvnHle::Thunk::SlotOffset(slot),
                         NvnHle::Thunk::SlotBytes * bridge.SlotSpan(slot), slot};
    }
    const u64 window = CodeWindow(pc);
    const u64 start = std::max<u64>(window, info.GetAddress());
    const u64 end = std::min<u64>(window + CodeWindowSize, info.GetEndAddress());
    return CodeRange{start, end - start};
}

ScarletNxProcess::Function ScarletNxProcess::FindFunctionLocked(u64 pc) const {
    if (const auto window = m_windows.find(CodeWindow(pc)); window != m_windows.end()) {
        for (const auto& module : window->second) {
            if (pc >= module.lo && pc < module.hi) {
                if (const auto entry = snx_recompiled_function(module.mod, pc)) {
                    return {module.mod, entry, false};
                }
            }
        }
    }
    return {.failed = m_failed_entries.contains(pc)};
}

void ScarletNxSharedDispatch::Bind(CPU& cpu) const {
    cpu.disp = m_slots.get();
    cpu.code_lo = m_begin;
    cpu.code_hi = m_end;
    cpu.code_span = m_end - m_begin;
}

void ScarletNxSharedDispatch::PublishModule(const snx_recompiled* module) {
    if (!m_slots) {
        return;
    }
    size_t count{};
    const auto* entries = snx_recompiled_entries(module, &count);
    for (size_t i = 0; i < count; ++i) {
        const u64 pc = entries[i];
        if (!Contains(pc)) {
            continue;
        }
        auto& slot = m_slots.get()[(pc - m_begin) / 4];
#if defined(__cpp_lib_atomic_ref)
        const bool published = std::atomic_ref{slot}.load(std::memory_order_relaxed) != nullptr;
#else
        const bool published = __atomic_load_n(&slot, __ATOMIC_RELAXED) != nullptr;
#endif
        if (!published) {
            Publish(pc, snx_recompiled_function(module, pc));
        }
    }
}

const ScarletNxSharedDispatch* ScarletNxProcess::EnableSharedDispatch(u64 begin, u64 end) {
    std::scoped_lock lk{m_mutex};
    if (!m_shared_dispatch.Initialized()) {
        if (!m_shared_dispatch.Initialize(begin, end)) {
            return nullptr;
        }
        for (const auto& [_, modules] : m_windows) {
            for (const auto& module : modules) {
                m_shared_dispatch.PublishModule(module.mod);
            }
        }
    }
    return &m_shared_dispatch;
}

const ScarletNxSharedDispatch* ScarletNxProcess::EnableNvnDispatch() {
    const auto& bridge = NvnHle::Bridge::Instance();
    const u64 begin = GetInteger(m_process.GetEntryPoint());
    const u64 end = bridge.RegionBase() + NvnHle::Thunk::CodeBytes;
    return EnableSharedDispatch(begin, end);
}

const ScarletNxSharedDispatch* ScarletNxProcess::SharedDispatch() const {
    return m_shared_dispatch.Initialized() ? &m_shared_dispatch : nullptr;
}

ScarletNxProcess::Function ScarletNxProcess::FindFunction(u64 pc, u64* generation) {
    std::scoped_lock lk{m_mutex};
    if (generation) {
        *generation = m_code_generation.load(std::memory_order_relaxed);
    }
    const auto found = FindFunctionLocked(pc);
    m_shared_dispatch.Publish(pc, found.entry);
    return found;
}

void ScarletNxProcess::CountDispatchMiss(const Function& function) {
    m_profile->CountDispatch(function);
}

std::shared_ptr<std::mutex> ScarletNxProcess::WindowCompileLock(u64 pc) {
    std::scoped_lock lk{m_mutex};
    auto& lock = m_window_locks[CodeWindow(pc)];
    if (!lock) {
        lock = std::make_shared<std::mutex>();
    }
    return lock;
}

void ScarletNxProcess::PrepareCode(u64 address, std::size_t size) {
    if (!size || address > UINT64_MAX - size) {
        return;
    }
    std::scoped_lock compile_lk{m_compile_mutex};
    const u64 end = address + size;
    for (u64 pc = address; pc < end;) {
        const auto range = GetCodeRange(pc);
        if (!range || range->thunk_slot || range->size == 0) {
            break;
        }
        const auto window_lock = WindowCompileLock(pc);
        std::unique_lock window_lk{*window_lock};
        std::vector<u8> snapshot(range->size);
        if (!m_process.GetMemory().ReadBlockUnsafe(range->addr, snapshot.data(), snapshot.size())) {
            break;
        }
        const snx_code_range code{range->addr, snapshot.data(), snapshot.size()};
        constexpr std::size_t ProfilePageSize = 4096;
        std::vector<u64> hints;
        if (m_aot_profile) {
            for (std::size_t offset = 0; offset < snapshot.size(); offset += ProfilePageSize) {
                const auto page_size = std::min(ProfilePageSize, snapshot.size() - offset);
                const u64 hash = Common::CityHash64(
                    reinterpret_cast<const char*>(snapshot.data() + offset), page_size);
                auto page_hints = m_aot_profile->Hints(hash, range->addr + offset, page_size);
                hints.insert(hints.end(), page_hints.begin(), page_hints.end());
            }
        }
        if (hints.empty() && pc != address) {
            pc = range->addr + range->size;
            continue;
        }
        if (pc == address) {
            hints.push_back(pc);
        }
        std::sort(hints.begin(), hints.end());
        hints.erase(std::unique(hints.begin(), hints.end()), hints.end());
        RecompilerLease recompiler{*this};
        LOG_INFO(Core_ARM, "ScarletNX AOT compiling {:#x}-{:#x}: {} entry hints", range->addr,
                 range->addr + range->size, hints.size());
        auto* module = snx_recompile_ranges(recompiler.Get(), &code, 1, hints.data(), hints.size());
        if (module) {
            std::scoped_lock lk{m_mutex};
            auto& mod = m_windows[CodeWindow(pc)].emplace_back(
                Module{*range, 0, 0, module, snx_recompiled_functions(module), 0});
            snx_recompiled_range(module, &mod.lo, &mod.hi);
            m_shared_dispatch.PublishModule(module);
            LOG_INFO(Core_ARM, "ScarletNX AOT compiled {:#x}-{:#x}: {} functions", range->addr,
                     range->addr + range->size, snx_recompiled_functions(module));
        } else {
            LOG_WARNING(Core_ARM, "ScarletNX AOT failed at {:#x}: {}", pc,
                        snx_recompiler_error(recompiler.Get()));
        }
        pc = range->addr + range->size;
    }
}

void ScarletNxProcess::Resolve(u64 pc) {
    using Profile = ScarletNxProfile;
    Profile::ResolveSample sample{m_profile.get()};
    const auto generation = CodeGeneration();
    if (!ScarletNxDispatchCache::IsStable(generation)) {
        sample.Record(Profile::Recheck, false);
        sample.outcome = Profile::InvalidatedBefore;
        return;
    }
    const auto range = GetCodeRange(pc);
    sample.Record(Profile::Query, range.has_value());
    sample.Start();
    const auto window_lock = WindowCompileLock(pc);
    std::unique_lock window_lk{*window_lock};
    RecompilerLease recompiler{*this};
    sample.Record(Profile::CompileLockWait);
    sample.Start();
    Function known;
    {
        std::scoped_lock lk{m_mutex};
        if (generation != CodeGeneration()) {
            sample.Record(Profile::Recheck, false);
            sample.outcome = Profile::InvalidatedBefore;
            return;
        }
        known = FindFunctionLocked(pc);
    }
    sample.Record(Profile::Recheck);
    if (known.entry || known.failed) {
        sample.outcome = Profile::AlreadyKnown;
        return;
    }

    snx_recompiled* module{};
    std::optional<u64> profile_hash;
    if (range) {
        sample.Start();
        std::vector<u8> snapshot(range->size);
        bool read =
            m_process.GetMemory().ReadBlockUnsafe(range->addr, snapshot.data(), snapshot.size());
        if (read && range->thunk_slot) {
            const auto& bridge = NvnHle::Bridge::Instance();
            u32 slot = *range->thunk_slot;
            for (size_t offset = 0; offset < snapshot.size(); offset += NvnHle::Thunk::SlotBytes) {
                const auto words = bridge.SlotCode(slot++);
                static_assert(sizeof(words) == NvnHle::Thunk::SlotBytes);
                if (std::memcmp(snapshot.data() + offset, words.data(), sizeof(words)) != 0) {
                    read = false;
                    break;
                }
            }
        }
        sample.Record(Profile::Snapshot, read, snapshot.size());
        if (read) {
            if (m_aot_profile && !range->thunk_slot) {
                constexpr std::size_t ProfilePageSize = 4096;
                const auto offset = static_cast<std::size_t>(pc - range->addr) & ~(ProfilePageSize - 1);
                const auto size = std::min(ProfilePageSize, snapshot.size() - offset);
                profile_hash = Common::CityHash64(
                    reinterpret_cast<const char*>(snapshot.data() + offset), size);
            }
            constexpr std::size_t MaxBatchHints = 16;
            std::array<u64, MaxBatchHints> hints{pc};
            std::size_t hint_count = 1;
            const char* batch = Common::Switch::Get("EDEN_SCARLETNX_PROFILE_BATCH");
            if (profile_hash && (!batch || std::string_view{batch} != "0")) {
                constexpr std::size_t ProfilePageSize = 4096;
                const auto offset = static_cast<std::size_t>(pc - range->addr) & ~(ProfilePageSize - 1);
                const auto size = std::min(ProfilePageSize, snapshot.size() - offset);
                std::scoped_lock lk{m_mutex};
                const auto batch_hints = m_aot_profile->Batch(
                    *profile_hash, range->addr + offset, size, pc, MaxBatchHints, [&](u64 candidate) {
                        const auto known_candidate = FindFunctionLocked(candidate);
                        return known_candidate.entry || known_candidate.failed;
                    });
                hint_count = batch_hints.size();
                std::copy(batch_hints.begin(), batch_hints.end(), hints.begin());
            }
            const snx_code_range code{range->addr, snapshot.data(), snapshot.size()};
            LOG_DEBUG(Core_ARM, "ScarletNX compiling from {:#x}", pc);
            sample.AttachLibrary(recompiler.Get());
            sample.Start();
            module = snx_recompile_from(recompiler.Get(), &code, 1, hints.data(), hint_count,
                                        m_compile_instruction_budget, nullptr, nullptr);
            sample.Record(Profile::Library, module != nullptr);
            sample.DetachLibrary(recompiler.Get());
            if (!module) {
                sample.outcome = Profile::CompileFailed;
                LOG_ERROR(Core_ARM, "ScarletNX compilation failed at {:#x}: {}", pc,
                          snx_recompiler_error(recompiler.Get()));
            }
        } else {
            sample.outcome = Profile::SnapshotFailed;
        }
    } else {
        sample.outcome = Profile::NotExecutable;
    }

    sample.Start();
    {
        std::scoped_lock lk{m_mutex};
        if (generation == CodeGeneration()) {
            const auto existing = FindFunctionLocked(pc);
            if (existing.entry || existing.failed) {
                sample.Record(Profile::Publish, false);
                sample.outcome = Profile::AlreadyKnown;
            } else if (module && snx_recompiled_function(module, pc)) {
                if (profile_hash) {
                    m_aot_profile->Record(*profile_hash, static_cast<u32>((pc - range->addr) % 4096));
                }
                auto& mod = m_windows[CodeWindow(pc)].emplace_back(
                    Module{*range, 0, 0, module, snx_recompiled_functions(module), 0});
                snx_recompiled_range(module, &mod.lo, &mod.hi);
                m_shared_dispatch.PublishModule(module);
                sample.Record(Profile::Publish);
                sample.outcome = Profile::Published;
                return;
            } else {
                m_failed_entries.insert(pc);
            }
        } else {
            sample.outcome = Profile::InvalidatedAfter;
        }
    }
    sample.Record(Profile::Publish, false);
    if (module) {
        sample.Start();
        snx_recompiled_free(module);
        sample.Record(Profile::Discard);
    }
}

SnxArmBlock ScarletNxProcess::FindBlock32(u32 pc, bool thumb) {
    std::scoped_lock compile_lk{m_compile_mutex};
    const auto range = GetCodeRange(pc & ~u32{3});
    if (!range) {
        return nullptr;
    }
    if (!m_exec32) {
        char error[256];
        m_exec32 = snx_arm_exec_new(error, sizeof(error));
        if (!m_exec32) {
            LOG_CRITICAL(Core_ARM, "ScarletNX has no A32 compiler: {}", error);
            return nullptr;
        }
    }
    const SnxArmExecRange code{range->addr, nullptr, range->size};
    return snx_arm_exec_block(m_exec32, &code, 1, pc, thumb, m_arena);
}

void ScarletNxProcess::InvalidateCacheRange(u64 addr, u64 size) {
    if (!size) {
        return;
    }
    const u64 end = addr > UINT64_MAX - size ? UINT64_MAX : addr + size;
    std::scoped_lock compile_lk{m_compile_mutex};
    if (m_exec32) {
        constexpr u64 MaxBlockBytes = 0x1000;
        snx_arm_exec_forget(m_exec32, addr - std::min(addr, MaxBlockBytes), end);
    }
    struct PendingUpdate {
        snx_recompiled* module;
        u64 addr;
        u64 size;
        bool thunk;
    };
    std::vector<PendingUpdate> updates;
    {
        std::scoped_lock lk{m_mutex};
        m_code_generation.fetch_add(1, std::memory_order_acq_rel);
        for (const auto& [_, modules] : m_windows) {
            for (const auto& mod : modules) {
                if (end <= mod.range.addr || addr >= mod.range.addr + mod.range.size) {
                    continue;
                }
                const u64 lo = std::max(addr, mod.range.addr) & ~u64{3};
                const u64 hi_raw = std::min(end, mod.range.addr + mod.range.size);
                const u64 hi = static_cast<u64>(std::min(u64{hi_raw + 3}, mod.range.addr + mod.range.size)) &
                               ~u64{3};
                if (lo < hi) {
                    updates.push_back({mod.mod, lo, hi - lo, mod.range.thunk_slot.has_value()});
                }
            }
        }
    }
    for (const auto& update : updates) {
        if (update.thunk || !update.size) {
            continue;
        }
        std::vector<u8> bytes(update.size);
        if (m_process.GetMemory().ReadBlockUnsafe(update.addr, bytes.data(), bytes.size())) {
            snx_recompiled_update_code(update.module, update.addr, bytes.data(), bytes.size());
        }
    }
    std::scoped_lock lk{m_mutex};
    for (auto& [window, modules] : m_windows) {
        bool changed = false;
        for (auto it = modules.begin(); it != modules.end();) {
            Module& mod = *it;
            if (end <= mod.range.addr || addr >= mod.range.addr + mod.range.size) {
                ++it;
                continue;
            }
            const size_t retired = snx_recompiled_invalidate(
                mod.mod, addr, end - addr,
                [](void* context, u64 start, u64 range_end) {
                    static_cast<ScarletNxSharedDispatch*>(context)->ClearRange(start, range_end);
                },
                &m_shared_dispatch);
            if (!retired) {
                ++it;
                continue;
            }
            changed = true;
            mod.retired += retired;
            bool empty = false;
            if (mod.retired >= mod.functions) {
                size_t count = 0;
                const auto* entries = snx_recompiled_entries(mod.mod, &count);
                empty = true;
                for (size_t i = 0; i < count; ++i) {
                    if (snx_recompiled_function(mod.mod, entries[i])) {
                        empty = false;
                        break;
                    }
                }
            }
            if (empty) {
                m_retired_modules.push_back(mod.mod);
                it = modules.erase(it);
            } else {
                ++it;
            }
        }
        if (changed) {
            for (const auto& mod : modules) {
                m_shared_dispatch.PublishModule(mod.mod);
            }
        }
    }
    std::erase_if(m_failed_entries, [&](u64 pc) { return pc >= addr && pc - addr < end - addr; });
    m_code_generation.fetch_add(1, std::memory_order_release);
}

void ScarletNxProcess::ClearInstructionCache() {
    std::scoped_lock compile_lk{m_compile_mutex};
    if (m_exec32) {
        snx_arm_exec_forget(m_exec32, 0, u64{1} << 32);
    }
    std::scoped_lock lk{m_mutex};
    m_code_generation.fetch_add(1, std::memory_order_acq_rel);
    for (const auto& [window, modules] : m_windows) {
        m_shared_dispatch.ClearWindow(window, window + CodeWindowSize);
        for (const auto& mod : modules) {
            snx_recompiled_invalidate(mod.mod, mod.lo, mod.hi - mod.lo, nullptr, nullptr);
            m_retired_modules.push_back(mod.mod);
        }
    }
    m_windows.clear();
    m_failed_entries.clear();
    m_code_generation.fetch_add(1, std::memory_order_release);
}

}
