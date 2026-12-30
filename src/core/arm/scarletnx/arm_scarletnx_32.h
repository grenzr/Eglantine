// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <memory>

#include <boost/context/detail/fcontext.hpp>

#include "core/arm/arm_interface.h"
#include "core/arm/scarletnx/scarletnx_api.h"
#include "core/arm/scarletnx/scarletnx_process.h"
#include "core/arm/scarletnx/scarletnx_stack.h"

namespace Core {

class ArmScarletNx32 final : public ArmInterface {
public:
    explicit ArmScarletNx32(std::shared_ptr<ScarletNxProcess> process);
    ~ArmScarletNx32() override;

    Architecture GetArchitecture() const override {
        return Architecture::AArch32;
    }

    HaltReason RunThread(Kernel::KThread* thread) override;
    HaltReason StepThread(Kernel::KThread* thread) override;

    void GetContext(Kernel::Svc::ThreadContext& ctx) const override;
    void SetContext(const Kernel::Svc::ThreadContext& ctx) override;
    void SetTpidrroEl0(u64 value) override;

    void GetSvcArguments(std::span<uint64_t, 8> args) const override;
    void SetSvcArguments(std::span<const uint64_t, 8> args) override;
    u32 GetSvcNumber() const override;

    void SignalInterrupt(Kernel::KThread* thread) override;
    void ClearInstructionCache() override;
    void InvalidateCacheRange(u64 addr, std::size_t size) override;
    void InvalidateCacheOnExecuteRevocation(u64 addr, std::size_t size) override;

protected:
    const Kernel::DebugWatchpoint* HaltedWatchpoint() const override {
        return nullptr;
    }

    void RewindBreakpointInstruction() override {}

private:
    struct CachedBlock {
        u64 key{~u64{0}};
        u64 generation{};
        SnxArmBlock block{};
    };

    static void Coprocessor(SnxArmCPU* cpu, u32 word);
    static void Entry(boost::context::detail::transfer_t transfer);
    [[noreturn]] void Execute();
    [[noreturn]] void Dispatch();
    SnxArmBlock Lookup(u32 pc, bool thumb);
    void YieldToHost(HaltReason reason);

    std::shared_ptr<ScarletNxProcess> m_process;
    SnxArmCPU m_cpu{};
    u32 m_svc{};
    std::atomic<bool> m_interrupt{};
    std::array<CachedBlock, 4096> m_blocks{};

    HaltReason m_halt{};
    boost::context::detail::fcontext_t m_guest{};
    boost::context::detail::fcontext_t m_host{};
    ScarletNxStack m_stack;

    ScarletNxFaultScope m_fault_scope{};
};

}
