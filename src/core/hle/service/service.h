// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstddef>
#include <memory>
#include <mutex>
#include "common/container/unordered_map.h"
#include "common/common_types.h"
#include "core/hle/service/hle_ipc.h"
#include "core/hle/service/xspe_interface.h"


namespace Core {
class System;
}

namespace Kernel {
class KEvent;
class KServerSession;
class ServiceThread;
}

namespace Service {

namespace KernelHelpers {
class ServiceContext;
}

namespace FileSystem {
class FileSystemController;
}

namespace SM {
class ServiceManager;
}

static constexpr u32 ServerSessionCountMax = 0x40;
static_assert(ServerSessionCountMax == 0x40,
              "ServerSessionCountMax isn't 0x40 somehow, this assert is a reminder that this will "
              "break lots of things");

class ServiceFrameworkBase : public SessionRequestHandler {
public:
    [[nodiscard]] std::string_view GetServiceName() const noexcept {
        return service_name;
    }

    u32 GetMaxSessions() const noexcept {
        return max_sessions;
    }

    void InvokeRequest(HLERequestContext& ctx);

    void InvokeRequestTipc(HLERequestContext& ctx);

    Result HandleSyncRequest(Kernel::KServerSession& session, HLERequestContext& context) override;

protected:
    template <typename Self>
    using HandlerFnP = void (Self::*)(HLERequestContext&);

    [[nodiscard]] virtual std::unique_lock<std::mutex> LockService() noexcept {
        return std::unique_lock{lock_service};
    }

    void StubReplyZeroed(HLERequestContext& ctx);
    void StubReplyEvent(HLERequestContext& ctx);
    void StubReplyInterface(HLERequestContext& ctx);

private:
    bool StubAllowed(HLERequestContext& ctx);

    Kernel::KEvent* stub_event{};
    std::unique_ptr<KernelHelpers::ServiceContext> stub_context;

private:
    template <typename T>
    friend class ServiceFramework;

    struct FunctionInfoBase {
        u32 expected_header;
        HandlerFnP<ServiceFrameworkBase> handler_callback;
        const char* name;
    };

    using InvokerFn = void(ServiceFrameworkBase* object, HandlerFnP<ServiceFrameworkBase> member,
                           HLERequestContext& ctx);

    explicit ServiceFrameworkBase(Core::System& system_, const char* service_name_,
                                  u32 max_sessions_, InvokerFn* handler_invoker_);
    ~ServiceFrameworkBase() override;

    using HandlerTable = ::Common::unordered_map<u32, FunctionInfoBase>;

    static void DeclareCommands(HandlerTable& table, const Xspe::Interface& interface);
    static void BindHandler(HandlerTable& table, u32 command,
                            HandlerFnP<ServiceFrameworkBase> callback);
    void ReportUnimplementedFunction(HLERequestContext& ctx, const FunctionInfoBase* info);

protected:
    HandlerTable handlers;
    HandlerTable handlers_tipc;
    std::mutex lock_service;
    Core::System& system;
    const char* service_name;
    InvokerFn* handler_invoker;
    u32 max_sessions;
    bool service_registered = false;
};

template <typename Self>
class ServiceFramework : public ServiceFrameworkBase {
protected:
    template <typename T>
    struct HandlerBindingTyped {
        u32 command;
        HandlerFnP<T> callback;
    };
    using HandlerBinding = HandlerBindingTyped<Self>;

    explicit ServiceFramework(Core::System& system_, const char* service_name_, u32 max_sessions_ = ServerSessionCountMax)
        : ServiceFrameworkBase(system_, service_name_, max_sessions_, Invoker) {}

    void RegisterHandlers(const Xspe::Interface& interface) {
        DeclareCommands(handlers, interface);
    }

    template <typename T = Self, std::size_t N>
    void RegisterHandlers(const Xspe::Interface& interface,
                          const HandlerBindingTyped<T> (&bindings)[N]) {
        RegisterHandlers(interface);
        for (const auto& binding : bindings) {
            BindHandler(handlers, binding.command,
                        HandlerFnP<ServiceFrameworkBase>(binding.callback));
        }
    }

    void RegisterHandlersTipc(const Xspe::Interface& interface) {
        DeclareCommands(handlers_tipc, interface);
    }

    template <typename T = Self, std::size_t N>
    void RegisterHandlersTipc(const Xspe::Interface& interface,
                              const HandlerBindingTyped<T> (&bindings)[N]) {
        RegisterHandlersTipc(interface);
        for (const auto& binding : bindings) {
            BindHandler(handlers_tipc, binding.command,
                        HandlerFnP<ServiceFrameworkBase>(binding.callback));
        }
    }

protected:
    template <bool Domain, auto F>
    void CmifReplyWrap(HLERequestContext& ctx);

    template <auto F>
    static constexpr HandlerFnP<Self> D = &Self::template CmifReplyWrap<true, F>;

    template <auto F>
    static constexpr HandlerFnP<Self> C = &Self::template CmifReplyWrap<false, F>;

private:
    static void Invoker(ServiceFrameworkBase* object, HandlerFnP<ServiceFrameworkBase> member,
                        HLERequestContext& ctx) {
        (static_cast<Self*>(object)->*HandlerFnP<Self>(member))(ctx);
    }
};

}
