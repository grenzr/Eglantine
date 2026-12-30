// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include "common/scope_exit.h"
#include "core/core.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/kernel/k_hardware_timer.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_synchronization_object.h"
#include "core/hle/kernel/k_thread.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/svc_common.h"
#include "core/hle/kernel/svc_types.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/hle/service/os.h"
#include "core/loader/loader.h"

namespace Service {

Event::Event(KernelHelpers::ServiceContext& ctx_)
    : ctx{ctx_}
{
    m_event = ctx.CreateEvent("Event");
}

Event::~Event() {
    m_event->GetReadableEvent().Close(ctx.kernel);
    m_event->Close(ctx.kernel);
}

void Event::Signal(Kernel::KernelCore& kernel) noexcept {
    m_event->Signal(kernel);
}

void Event::Clear(Kernel::KernelCore& kernel) noexcept {
    m_event->Clear(kernel);
}

Kernel::KReadableEvent* Event::GetHandle() noexcept {
    return std::addressof(m_event->GetReadableEvent());
}

}

namespace Service {

MultiWait::MultiWait() = default;
MultiWait::~MultiWait() = default;

MultiWaitHolder* MultiWait::WaitAny(Kernel::KernelCore& kernel) {
    return this->TimedWaitImpl(kernel, -1);
}

MultiWaitHolder* MultiWait::TryWaitAny(Kernel::KernelCore& kernel) {
    return this->TimedWaitImpl(kernel, 0);
}

MultiWaitHolder* MultiWait::TimedWaitAny(Kernel::KernelCore& kernel, s64 timeout_ns) {
    return this->TimedWaitImpl(kernel, kernel.HardwareTimer().GetTick() + timeout_ns);
}

MultiWaitHolder* MultiWait::TimedWaitImpl(Kernel::KernelCore& kernel, s64 timeout_tick) {
    std::array<MultiWaitHolder*, Kernel::Svc::ArgumentHandleCountMax> holders{};
    std::array<Kernel::KSynchronizationObject*, Kernel::Svc::ArgumentHandleCountMax> objects{};

    s32 out_index = -1;
    s32 num_objects = 0;

    for (auto it = m_wait_list.begin(); it != m_wait_list.end(); it++) {
        ASSERT(num_objects < Kernel::Svc::ArgumentHandleCountMax);
        holders[num_objects] = std::addressof(*it);
        objects[num_objects] = it->GetNativeHandle();
        num_objects++;
    }

    Kernel::KSynchronizationObject::Wait(kernel, std::addressof(out_index), objects.data(),
                                         num_objects, timeout_tick);

    if (out_index == -1) {
        return nullptr;
    } else {
        return holders[out_index];
    }
}

void MultiWait::MoveAll(MultiWait* other) {
    while (!other->m_wait_list.empty()) {
        MultiWaitHolder& holder = other->m_wait_list.front();
        holder.UnlinkFromMultiWait();
        holder.LinkToMultiWait(this);
    }
}

}

namespace Service {

void MultiWaitHolder::LinkToMultiWait(MultiWait* multi_wait) {
    if (m_multi_wait != nullptr) {
        UNREACHABLE();
    }

    m_multi_wait = multi_wait;
    m_multi_wait->m_wait_list.push_back(*this);
}

void MultiWaitHolder::UnlinkFromMultiWait() {
    if (m_multi_wait) {
        m_multi_wait->m_wait_list.erase(m_multi_wait->m_wait_list.iterator_to(*this));
        m_multi_wait = nullptr;
    }
}

}

namespace Service {

Mutex::Mutex(Core::System& system) : m_system(system) {
    m_event = KernelHelpers::CreateOwnedEvent(system.Kernel(),
                                              Kernel::GetCurrentProcess(system.Kernel()));
    ASSERT(m_event != nullptr);

    ASSERT(R_SUCCEEDED(m_event->Signal(system.Kernel())));
}

Mutex::~Mutex() {
    m_event->GetReadableEvent().Close(m_system.Kernel());
    m_event->Close(m_system.Kernel());
}

void Mutex::lock() {
    while (R_FAILED(m_event->GetReadableEvent().Reset(m_system.Kernel()))) {
        s32 index;
        Kernel::KSynchronizationObject* obj = &m_event->GetReadableEvent();

        ASSERT(R_SUCCEEDED(
            Kernel::KSynchronizationObject::Wait(m_system.Kernel(), &index, &obj, 1, -1)));
    }

}

void Mutex::unlock() {
    ASSERT(R_SUCCEEDED(m_event->Signal(m_system.Kernel())));
}

}

namespace Service {

bool Process::Initialize(Loader::AppLoader& loader, Loader::ResultStatus& out_load_result) {
    this->Finalize();

    auto* const process = Kernel::KProcess::Create(m_system.Kernel());
    Kernel::KProcess::Register(m_system.Kernel(), process);

    SCOPE_EXIT {
        process->Close(m_system.Kernel());
    };

    const auto [load_result, load_parameters] = loader.Load(*process, m_system);
    out_load_result = load_result;

    if (load_result != Loader::ResultStatus::Success) {
        return false;
    }

    m_system.Kernel().AppendNewProcess(process);

    m_main_thread_priority = load_parameters->main_thread_priority;
    m_main_thread_stack_size = load_parameters->main_thread_stack_size;

    m_process_started = false;

    m_process = process;
    m_process->Open(m_system.Kernel());

    return true;
}

void Process::Finalize() {
    this->Terminate();

    if (m_process) {
        m_process->Close(m_system.Kernel());
        m_system.Kernel().RemoveProcess(m_process);
    }

    m_process = nullptr;
    m_main_thread_priority = 0;
    m_main_thread_stack_size = 0;
    m_process_started = false;
}

bool Process::Run() {
    if (m_process_started) {
        return false;
    }

    if (m_process) {
        m_process->Run(m_system.Kernel(), m_main_thread_priority, m_main_thread_stack_size);
    }

    m_process_started = true;

    return true;
}

void Process::Terminate() {
    if (m_process) {
        m_process->Terminate(m_system.Kernel());
    }
}

void Process::ResetSignal() {
    if (m_process) {
        m_process->Reset(m_system.Kernel());
    }
}

bool Process::IsRunning() const {
    if (m_process) {
        const auto state = m_process->GetState();
        return state == Kernel::KProcess::State::Running ||
               state == Kernel::KProcess::State::RunningAttached ||
               state == Kernel::KProcess::State::DebugBreak;
    }

    return false;
}

bool Process::IsTerminated() const {
    if (m_process) {
        return m_process->IsTerminated();
    }

    return false;
}

u64 Process::GetProcessId() const {
    if (m_process) {
        return m_process->GetProcessId();
    }

    return 0;
}

u64 Process::GetProgramId() const {
    if (m_process) {
        return m_process->GetProgramId();
    }

    return 0;
}

void Process::Suspend(bool suspended) {
    if (m_process) {
        m_process->SetActivity(m_system.Kernel(), suspended ? Kernel::Svc::ProcessActivity::Paused : Kernel::Svc::ProcessActivity::Runnable);
    }
}

}
