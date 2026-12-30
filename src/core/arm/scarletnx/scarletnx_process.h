// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <condition_variable>
#include <csetjmp>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <signal.h>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "common/common_types.h"
#include "common/page_table.h"
#include "core/arm/scarletnx/scarletnx_dispatch_cache.h"
#include "core/arm/scarletnx/scarletnx_fault.h"

struct CPU;
struct snx_recompiler;
struct snx_recompiled;
struct SnxArmCPU;
struct SnxArmExec;

namespace Kernel {
class KProcess;
}

namespace Core::Memory {
class Memory;
}

namespace Core {

class System;
class ScarletNxProfile;
class ScarletNxAotProfile;
namespace Timing {
class CoreTiming;
}

class ScarletNxProcess {
public:
    using Function = ScarletNxDispatchCache::Function;

    static constexpr u64 ArenaSize = 1ULL << 39;

    ScarletNxProcess(System& system, Kernel::KProcess& process);
    ~ScarletNxProcess();

    static bool ShouldUse(System& system, const Kernel::KProcess& process);
    static constexpr std::string_view MemoryModeFallback(bool fastmem, bool reactive_flushing) {
        if (!fastmem) {
            return "requires fastmem";
        }
        if (reactive_flushing) {
            return "requires Reactive Flushing disabled";
        }
        return {};
    }

    Function FindFunction(u64 pc, u64* generation = nullptr);
    void Resolve(u64 pc);
    void PrepareCode(u64 address, std::size_t size);
    void (*FindBlock32(u32 pc, bool thumb))(SnxArmCPU*);

    const ScarletNxSharedDispatch* SharedDispatch() const;
    void InvalidateCacheRange(u64 addr, u64 size);
    void ClearInstructionCache();

    u64 CodeGeneration() const {
        return m_code_generation.load(std::memory_order_acquire);
    }

private:
    friend class ArmScarletNx64;
    friend class ArmScarletNx32;

    struct CodeRange {
        u64 addr;
        u64 size;
        std::optional<u32> thunk_slot{};
    };

    struct Module {
        CodeRange range;
        u64 lo;
        u64 hi;
        snx_recompiled* mod;
        std::size_t functions{};
        std::size_t retired{};
    };

    class RecompilerLease {
    public:
        explicit RecompilerLease(ScarletNxProcess& process);
        ~RecompilerLease();
        RecompilerLease(const RecompilerLease&) = delete;
        RecompilerLease& operator=(const RecompilerLease&) = delete;
        snx_recompiler* operator->() const {
            return m_recompiler;
        }
        snx_recompiler* Get() const {
            return m_recompiler;
        }

    private:
        ScarletNxProcess& m_process;
        snx_recompiler* m_recompiler;
    };

    std::optional<CodeRange> GetCodeRange(u64 pc) const;
    Function FindFunctionLocked(u64 pc) const;
    void CountDispatchMiss(const Function& function);
    std::shared_ptr<std::mutex> WindowCompileLock(u64 pc);
    snx_recompiler* BorrowRecompiler();
    void ReturnRecompiler(snx_recompiler* recompiler);

    const ScarletNxSharedDispatch* EnableSharedDispatch(u64 begin, u64 end);
    const ScarletNxSharedDispatch* EnableNvnDispatch();
    ScarletNxSharedDispatch m_shared_dispatch;
    std::unordered_map<u64, std::vector<Module>> m_windows;
    std::unordered_map<u64, std::shared_ptr<std::mutex>> m_window_locks;
    std::vector<snx_recompiled*> m_retired_modules;
    std::unordered_set<u64> m_failed_entries;
    std::atomic<u64> m_code_generation{};

    System& m_system;
    Kernel::KProcess& m_process;
    u8* m_arena{};
    const std::size_t m_compile_instruction_budget;
    std::vector<snx_recompiler*> m_recompilers;
    std::vector<snx_recompiler*> m_free_recompilers;
    SnxArmExec* m_exec32{};
    std::unique_ptr<ScarletNxProfile> m_profile;
    std::unique_ptr<ScarletNxAotProfile> m_aot_profile;

    std::mutex m_recompiler_mutex;
    std::condition_variable m_recompiler_cv;
    std::mutex m_compile_mutex;
    std::mutex m_mutex;
};

enum class ScarletNxFaultAction {
    NotDataProtectionFault,
    NotCachedBacking,
    RetryAlreadyRequested,
    ReadCache,
    InvalidateCache,
};

struct ScarletNxFault {
    u64 address{};
    u64 host_pc{};
    ScarletNxAccess access{};
    u32 exception{};
    int signal_code{};
    bool protection_fault{};
    Common::PageType page_type{Common::PageType::Unmapped};
    u16 block{};
    bool marked{};
    uintptr_t backing{};

    constexpr bool IsWrite() const {
        return access == ScarletNxAccess::Write;
    }

    constexpr ScarletNxFaultAction SelectAction(const ScarletNxFault& attempted) const {
        if (!protection_fault || (access != ScarletNxAccess::Read && !IsWrite())) {
            return ScarletNxFaultAction::NotDataProtectionFault;
        }
        if (page_type != Common::PageType::RasterizerCachedMemory || !backing) {
            return ScarletNxFaultAction::NotCachedBacking;
        }
        if (attempted.exception && address == attempted.address && host_pc == attempted.host_pc &&
            IsWrite() == attempted.IsWrite()) {
            return ScarletNxFaultAction::RetryAlreadyRequested;
        }
        return IsWrite() ? ScarletNxFaultAction::InvalidateCache : ScarletNxFaultAction::ReadCache;
    }
};

struct ScarletNxFaultScope {
#ifdef _WIN32
    void (*abort_guest)(void*){};
    void* guest{};
#else
    sigjmp_buf env;
#endif
    Memory::Memory* memory{};
    Timing::CoreTiming* timing{};
    const Common::PageTable* page_table{};
    u8* arena{};
    u64 arena_size{};
    ScarletNxFault fault{};
    ScarletNxFault last_attempt{};
    ScarletNxFaultAction action{};
    bool last_attempt_returned{};
    u32 protection_retries{};
    u64 last_protection_retry_ns{};
};

void InstallScarletNxFaultHandler();
void SetScarletNxFaultScope(ScarletNxFaultScope* scope);

u64 ScarletNxTicks();

}
