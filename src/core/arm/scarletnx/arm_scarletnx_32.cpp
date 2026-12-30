// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <cstring>

#include "common/assert.h"
#include "common/logging.h"
#include "core/arm/scarletnx/arm_scarletnx_32.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/device_memory.h"
#include "core/hle/kernel/k_process.h"
#include "core/memory.h"

namespace Core {

namespace {

namespace ctx = boost::context::detail;

constexpr u32 UserMode = 0x10;
constexpr u32 FpsrMask = 0xf800009f;
constexpr u32 FpcrMask = 0x07ff9f00;

}

ArmScarletNx32::ArmScarletNx32(std::shared_ptr<ScarletNxProcess> process)
    : ArmInterface{true}, m_process{std::move(process)} {
    static constexpr SnxArmRt Runtime{.undefined = nullptr, .coproc = &Coprocessor};

#ifdef _WIN32
    m_fault_scope.guest = this;
    m_fault_scope.abort_guest = [](void* guest) {
        static_cast<ArmScarletNx32*>(guest)->YieldToHost(HaltReason::PrefetchAbort);
        UNREACHABLE();
    };
#endif

    m_cpu.mem = m_process->m_arena;
    m_cpu.mem_size = u64{1} << 32;
    m_cpu.cpsr = UserMode;
    m_cpu.rt = &Runtime;

    m_fault_scope.memory = &m_process->m_process.GetMemory();
    m_fault_scope.timing = &m_process->m_system.CoreTiming();
    m_fault_scope.page_table = &m_process->m_process.GetPageTable().GetImpl();
    m_fault_scope.arena = m_process->m_arena;
    m_fault_scope.arena_size = m_process->m_system.DeviceMemory().buffer.VirtualSize();
}

ArmScarletNx32::~ArmScarletNx32() = default;

void ArmScarletNx32::Coprocessor(SnxArmCPU* cpu, u32 word) {
    const u32 rt = (word >> 12) & 0xf;
    const u32 rt2 = (word >> 16) & 0xf;
    if ((word & 0x0ff00fff) == 0x0c500f0e) {
        const u64 ticks = ScarletNxTicks();
        cpu->r[rt] = static_cast<u32>(ticks);
        cpu->r[rt2] = static_cast<u32>(ticks >> 32);
        return;
    }
    switch (word & 0x0fff0fff) {
    case 0x0e070f95:
    case 0x0e070f9a:
    case 0x0e070fba:
        std::atomic_thread_fence(std::memory_order_seq_cst);
        return;
    case 0x0e1d0f50:
        cpu->r[rt] = cpu->tpidrurw;
        return;
    case 0x0e0d0f50:
        cpu->tpidrurw = cpu->r[rt];
        return;
    case 0x0e1d0f70:
        cpu->r[rt] = cpu->tpidruro;
        return;
    default:
        cpu->exit = SNX_ARM_UNDEFINED;
        cpu->syndrome = word;
    }
}

SnxArmBlock ArmScarletNx32::Lookup(u32 pc, bool thumb) {
    const u64 key = u64{pc} | (u64{thumb} << 32);
    const u64 generation = m_process->CodeGeneration();
    auto& cached = m_blocks[(pc >> 1) % m_blocks.size()];
    if (cached.key != key || cached.generation != generation) {
        cached = {key, generation, m_process->FindBlock32(pc, thumb)};
    }
    return cached.block;
}

void ArmScarletNx32::Entry(ctx::transfer_t transfer) {
    auto* const self = static_cast<ArmScarletNx32*>(transfer.data);
    self->m_host = transfer.fctx;
    self->Execute();
}

void ArmScarletNx32::Execute() {
#ifndef _WIN32
    if (sigsetjmp(m_fault_scope.env, 1) != 0) {
        YieldToHost(HaltReason::PrefetchAbort);
        UNREACHABLE();
    }
#endif

    Dispatch();
}

YUZU_NO_INLINE void ArmScarletNx32::Dispatch() {
    while (true) {
        if (m_interrupt.exchange(false)) {
            YieldToHost(HaltReason::BreakLoop);
        }
        const u32 pc = m_cpu.r[15];
        const bool thumb = (m_cpu.cpsr & SNX_ARM_T) != 0;
        const auto block = Lookup(pc, thumb);
        if (!block) {
            LOG_CRITICAL(Core_ARM, "Cannot execute instruction at {:#010x}", pc);
            YieldToHost(HaltReason::PrefetchAbort);
        }
        block(&m_cpu);
        const u32 exit = m_cpu.exit;
        if (exit == SNX_ARM_OK) {
            continue;
        }
        m_cpu.exit = SNX_ARM_OK;
        switch (exit) {
        case SNX_ARM_SVC:
            m_svc = m_cpu.syndrome;
            YieldToHost(HaltReason::SupervisorCall);
            break;
        case SNX_ARM_CODE_CHANGED:
            break;
        case SNX_ARM_BREAKPOINT:
            YieldToHost(HaltReason::InstructionBreakpoint);
            break;
        default:
            LOG_CRITICAL(Core_ARM, "A32 exit {} at {:#010x}, syndrome {:#010x}", exit,
                         m_cpu.r[15], m_cpu.syndrome);
            YieldToHost(HaltReason::PrefetchAbort);
        }
    }
}

void ArmScarletNx32::YieldToHost(HaltReason reason) {
    m_halt = reason;
    m_host = ctx::jump_fcontext(m_host, nullptr).fctx;
}

HaltReason ArmScarletNx32::RunThread(Kernel::KThread*) {
    if (m_interrupt.exchange(false)) {
        return HaltReason::BreakLoop;
    }
    m_cpu.exit = SNX_ARM_OK;
    m_cpu.exclusive_valid = 0;
    m_fault_scope.fault.exception = 0;
    m_fault_scope.last_attempt.exception = 0;
    m_guest = ctx::make_fcontext(m_stack.Top(), ScarletNxStack::Usable, &Entry);
    SetScarletNxFaultScope(&m_fault_scope);
    m_guest = ctx::jump_fcontext(m_guest, this).fctx;
    SetScarletNxFaultScope(nullptr);
    return m_halt;
}

HaltReason ArmScarletNx32::StepThread(Kernel::KThread*) {
    LOG_ERROR(Core_ARM, "ScarletNX cannot single step");
    return HaltReason::BreakLoop;
}

void ArmScarletNx32::GetContext(Kernel::Svc::ThreadContext& ctx) const {
    ctx = {};
    for (std::size_t i = 0; i < 16; i++) {
        ctx.r[i] = m_cpu.r[i];
    }
    ctx.fp = m_cpu.r[11];
    ctx.sp = m_cpu.r[13];
    ctx.lr = m_cpu.r[14];
    ctx.pc = m_cpu.r[15];
    ctx.pstate = m_cpu.cpsr;
    static_assert(sizeof(m_cpu.d) <= sizeof(ctx.v));
    std::memcpy(ctx.v.data(), m_cpu.d, sizeof(m_cpu.d));
    ctx.fpsr = m_cpu.fpscr & FpsrMask;
    ctx.fpcr = m_cpu.fpscr & FpcrMask;
    ctx.tpidr = m_cpu.tpidrurw;
}

void ArmScarletNx32::SetContext(const Kernel::Svc::ThreadContext& ctx) {
    for (std::size_t i = 0; i < 16; i++) {
        m_cpu.r[i] = static_cast<u32>(ctx.r[i]);
    }
    m_cpu.cpsr = ctx.pstate;
    std::memcpy(m_cpu.d, ctx.v.data(), sizeof(m_cpu.d));
    m_cpu.fpscr = (ctx.fpsr & FpsrMask) | (ctx.fpcr & FpcrMask);
    m_cpu.tpidrurw = static_cast<u32>(ctx.tpidr);
}

void ArmScarletNx32::SetTpidrroEl0(u64 value) {
    m_cpu.tpidruro = static_cast<u32>(value);
}

void ArmScarletNx32::GetSvcArguments(std::span<uint64_t, 8> args) const {
    for (std::size_t i = 0; i < args.size(); i++) {
        args[i] = m_cpu.r[i];
    }
}

void ArmScarletNx32::SetSvcArguments(std::span<const uint64_t, 8> args) {
    for (std::size_t i = 0; i < args.size(); i++) {
        m_cpu.r[i] = static_cast<u32>(args[i]);
    }
}

u32 ArmScarletNx32::GetSvcNumber() const {
    return m_svc;
}

void ArmScarletNx32::SignalInterrupt(Kernel::KThread*) {
    m_interrupt.store(true);
}

void ArmScarletNx32::ClearInstructionCache() {
    m_process->ClearInstructionCache();
    SignalInterrupt(nullptr);
}

void ArmScarletNx32::InvalidateCacheRange(u64 addr, std::size_t size) {
    m_process->InvalidateCacheRange(addr, size);
    SignalInterrupt(nullptr);
}

void ArmScarletNx32::InvalidateCacheOnExecuteRevocation(u64 addr, std::size_t size) {
    InvalidateCacheRange(addr, size);
}

}
