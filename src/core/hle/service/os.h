// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#pragma once

#include <utility>

#include "common/common_types.h"
#include "common/intrusive_list.h"

namespace Kernel {
class KernelCore;
class KEvent;
class KReadableEvent;
}

namespace Service {

namespace KernelHelpers {
class ServiceContext;
}

class Event {
public:
    explicit Event(KernelHelpers::ServiceContext& ctx);
    ~Event();

    void Signal(Kernel::KernelCore& kernel) noexcept;
    void Clear(Kernel::KernelCore& kernel) noexcept;
    Kernel::KReadableEvent* GetHandle() noexcept;

private:
    KernelHelpers::ServiceContext& ctx;
    Kernel::KEvent* m_event;
};

}

namespace Kernel {
class KSynchronizationObject;
}

namespace Service {

class MultiWait;

class MultiWaitHolder {
public:
    explicit MultiWaitHolder(Kernel::KSynchronizationObject* native_handle)
        : m_native_handle(native_handle) {}

    void LinkToMultiWait(MultiWait* multi_wait);
    void UnlinkFromMultiWait();

    void SetUserData(uintptr_t user_data) {
        m_user_data = user_data;
    }

    uintptr_t GetUserData() const {
        return m_user_data;
    }

    Kernel::KSynchronizationObject* GetNativeHandle() const {
        return m_native_handle;
    }

private:
    friend class MultiWait;
    Common::IntrusiveListNode m_list_node{};
    MultiWait* m_multi_wait{};
    Kernel::KSynchronizationObject* m_native_handle{};
    uintptr_t m_user_data{};
};

}

namespace Kernel {
class KernelCore;
}

namespace Service {

class MultiWait final {
public:
    explicit MultiWait();
    ~MultiWait();

public:
    MultiWaitHolder* WaitAny(Kernel::KernelCore& kernel);
    MultiWaitHolder* TryWaitAny(Kernel::KernelCore& kernel);
    MultiWaitHolder* TimedWaitAny(Kernel::KernelCore& kernel, s64 timeout_ns);

    void MoveAll(MultiWait* other);

private:
    MultiWaitHolder* TimedWaitImpl(Kernel::KernelCore& kernel, s64 timeout_tick);

private:
    friend class MultiWaitHolder;
    using ListType = Common::IntrusiveListMemberTraits<&MultiWaitHolder::m_list_node>::ListType;
    ListType m_wait_list{};
};

}

namespace Service {

namespace impl {

class AutoMultiWaitHolder {
private:
    MultiWaitHolder m_holder;

public:
    template <typename T>
    explicit AutoMultiWaitHolder(MultiWait* multi_wait, T&& arg) : m_holder(arg) {
        m_holder.LinkToMultiWait(multi_wait);
    }

    ~AutoMultiWaitHolder() {
        m_holder.UnlinkFromMultiWait();
    }

    std::pair<MultiWaitHolder*, int> ConvertResult(const std::pair<MultiWaitHolder*, int> result,
                                                   int index) {
        if (result.first == std::addressof(m_holder)) {
            return std::make_pair(static_cast<MultiWaitHolder*>(nullptr), index);
        } else {
            return result;
        }
    }
};

using WaitAnyFunction = decltype(&MultiWait::WaitAny);

inline std::pair<MultiWaitHolder*, int> WaitAnyImpl(Kernel::KernelCore& kernel,
                                                    MultiWait* multi_wait, WaitAnyFunction func,
                                                    int) {
    return std::pair<MultiWaitHolder*, int>((multi_wait->*func)(kernel), -1);
}

template <typename T, typename... Args>
inline std::pair<MultiWaitHolder*, int> WaitAnyImpl(Kernel::KernelCore& kernel,
                                                    MultiWait* multi_wait, WaitAnyFunction func,
                                                    int index, T&& x, Args&&... args) {
    AutoMultiWaitHolder holder(multi_wait, std::forward<T>(x));
    return holder.ConvertResult(
        WaitAnyImpl(kernel, multi_wait, func, index + 1, std::forward<Args>(args)...), index);
}

template <typename... Args>
inline std::pair<MultiWaitHolder*, int> WaitAnyImpl(Kernel::KernelCore& kernel,
                                                    MultiWait* multi_wait, WaitAnyFunction func,
                                                    Args&&... args) {
    return WaitAnyImpl(kernel, multi_wait, func, 0, std::forward<Args>(args)...);
}

template <typename... Args>
inline std::pair<MultiWaitHolder*, int> WaitAnyImpl(Kernel::KernelCore& kernel,
                                                    WaitAnyFunction func, Args&&... args) {
    MultiWait temp_multi_wait;
    return WaitAnyImpl(kernel, std::addressof(temp_multi_wait), func, 0,
                       std::forward<Args>(args)...);
}

class NotBoolButInt {
public:
    constexpr NotBoolButInt(int v) : m_value(v) {}
    constexpr operator int() const {
        return m_value;
    }
    explicit operator bool() const = delete;

private:
    int m_value;
};

}

template <typename... Args>
    requires(sizeof...(Args) > 0)
inline std::pair<MultiWaitHolder*, int> WaitAny(Kernel::KernelCore& kernel, MultiWait* multi_wait,
                                                Args&&... args) {
    return impl::WaitAnyImpl(kernel, &MultiWait::WaitAny, multi_wait, std::forward<Args>(args)...);
}

template <typename... Args>
    requires(sizeof...(Args) > 0)
inline int WaitAny(Kernel::KernelCore& kernel, Args&&... args) {
    return impl::WaitAnyImpl(kernel, &MultiWait::WaitAny, std::forward<Args>(args)...).second;
}

template <typename... Args>
    requires(sizeof...(Args) > 0)
inline std::pair<MultiWaitHolder*, int> TryWaitAny(Kernel::KernelCore& kernel,
                                                   MultiWait* multi_wait, Args&&... args) {
    return impl::WaitAnyImpl(kernel, &MultiWait::TryWaitAny, multi_wait,
                             std::forward<Args>(args)...);
}

template <typename... Args>
    requires(sizeof...(Args) > 0)
inline impl::NotBoolButInt TryWaitAny(Kernel::KernelCore& kernel, Args&&... args) {
    return impl::WaitAnyImpl(kernel, &MultiWait::TryWaitAny, std::forward<Args>(args)...).second;
}

}

namespace Core {
class System;
}

namespace Kernel {
class KEvent;
}

namespace Service {

class Mutex {
public:
    explicit Mutex(Core::System& system);
    ~Mutex();

    void lock();
    void unlock();

private:
    Core::System& m_system;
    Kernel::KEvent* m_event{};
};

}

namespace Core {
class System;
}

namespace Loader {
class AppLoader;
enum class ResultStatus : u16;
}

namespace Kernel {
class KProcess;
}

namespace Service {

class Process {
public:
    inline explicit Process(Core::System& system) noexcept : m_system(system) {}
    inline ~Process() { this->Finalize(); }

    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;
    Process& operator=(Process&&) = delete;
    inline Process(Process&& other) noexcept
        : m_system(other.m_system), m_process(std::exchange(other.m_process, nullptr)),
          m_main_thread_stack_size(std::exchange(other.m_main_thread_stack_size, 0)),
          m_main_thread_priority(std::exchange(other.m_main_thread_priority, 0)),
          m_process_started(std::exchange(other.m_process_started, false)) {}

    bool Initialize(Loader::AppLoader& loader, Loader::ResultStatus& out_load_result);
    void Finalize();

    bool Run();
    void Terminate();
    void Suspend(bool suspended);
    void ResetSignal();

    bool IsInitialized() const {
        return m_process != nullptr;
    }

    bool IsRunning() const;
    bool IsTerminated() const;

    u64 GetProcessId() const;
    u64 GetProgramId() const;

    Kernel::KProcess* GetHandle() const {
        return m_process;
    }

private:
    Core::System& m_system;
    Kernel::KProcess* m_process{};
    u64 m_main_thread_stack_size{};
    s32 m_main_thread_priority{};
    bool m_process_started{};
};

}
