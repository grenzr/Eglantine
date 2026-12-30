// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2017-2018 libnx Authors
// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later AND ISC

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <common/settings.h>
#include <condition_variable>
#include <cstring>
#include <fmt/ranges.h>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/assert.h"
#include "common/common_types.h"
#include "common/logging.h"
#include "common/polyfill_thread.h"
#include "common/socket_types.h"
#include "common/string_util.h"
#include "common/swap.h"
#include "common/zstd_compression.h"
#include "core/core.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/kernel/k_thread.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/sockets.h"
#include "core/hle/service/xspe/anif.h"
#include "core/hle/service/xspe/bsdsocket.h"
#include "core/hle/service/xspe/eth.h"
#include "core/hle/service/xspe/nsd.h"
#include "core/hle/service/xspe/socket.h"
#include "core/hle/service/xspe/types.h"
#include "core/internal_network/network.h"
#include "core/internal_network/socket_proxy.h"
#include "core/internal_network/sockets.h"
#include "core/memory.h"
#include "network/network.h"

// WinSock's INVALID_SOCKET is a macro, so it cannot be named through the class on Windows.
namespace {
#ifdef _WIN32
const auto INVALID_SOCKET_FD = INVALID_SOCKET;
#else
constexpr auto INVALID_SOCKET_FD = Network::SocketBase::INVALID_SOCKET;
#endif
} // namespace

namespace Service::Sockets {

class ETHC_C final : public ServiceFramework<ETHC_C> {
public:
    explicit ETHC_C(Core::System& system_);
};

class ETHC_I final : public ServiceFramework<ETHC_I> {
public:
    explicit ETHC_I(Core::System& system_);
};

class ISfDriverServiceCreator final : public ServiceFramework<ISfDriverServiceCreator> {
public:
    explicit ISfDriverServiceCreator(Core::System& system_);
};

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);

    const auto select_notifier = BSD_USA::CreateSelectNotifier(system, *server_manager);

    server_manager->RegisterNamedService("ethc:c", std::make_shared<ETHC_C>(system), 5);
    server_manager->RegisterNamedService("ethc:i", std::make_shared<ETHC_I>(system), 5);
    server_manager->RegisterNamedService(
        "bsd:s", std::make_shared<BSD_USA>(system, "bsd:s", false, select_notifier), 0x7E);
    server_manager->RegisterNamedService(
        "bsd:u", std::make_shared<BSD_USA>(system, "bsd:u", true, select_notifier), 0x0f);
    server_manager->RegisterNamedService(
        "bsd:a", std::make_shared<BSD_USA>(system, "bsd:a", true, select_notifier), 0x17);
    server_manager->RegisterNamedService("bsd:nu", std::make_shared<BSD_NU>(system), 4);
    server_manager->RegisterNamedService("bsdcfg", std::make_shared<BSDCFG>(system, "bsdcfg"));
    server_manager->RegisterNamedService("ifcfg", std::make_shared<BSDCFG>(system, "ifcfg"));
    server_manager->RegisterNamedService("nsd:a", std::make_shared<NSD>(system, "nsd:a"));
    server_manager->RegisterNamedService("nsd:u", std::make_shared<NSD>(system, "nsd:u"));
    server_manager->RegisterNamedService("sfdnsres", std::make_shared<SFDNSRES>(system), 30);
    server_manager->RegisterNamedService("dns:priv", std::make_shared<DNS_PRIV>(system));
    server_manager->RegisterNamedService("eth:nd", std::make_shared<ISfDriverServiceCreator>(system));

    server_manager->StartAdditionalHostThreads("bsdsocket", 2);
    ServerManager::RunServer(std::move(server_manager));
}

}

namespace Service::Sockets {

namespace {

constexpr u64 MarioKartWorldProgramId = 0x0400C3F00006E000ULL;

bool IsConnectionBased(Type type) {
    switch (type) {
    case Type::STREAM:
        return true;
    case Type::DGRAM:
    case Type::RAW:
        return false;
    default:
        UNIMPLEMENTED_MSG("Unimplemented type={}", type);
        return false;
    }
}

template <typename T>
T GetValue(std::span<const u8> buffer) {
    T t{};
    std::memcpy(&t, buffer.data(), (std::min)(sizeof(T), buffer.size()));
    return t;
}

template <typename T>
void PutValue(std::span<u8> buffer, const T& t) {
    std::memcpy(buffer.data(), &t, (std::min)(sizeof(T), buffer.size()));
}

void PutSockAddr(std::vector<u8>& buffer, const SockAddrIn& addr) {
    buffer.resize((std::min)(buffer.size(), static_cast<size_t>(addr.len)));
    PutValue(buffer, addr);
}

bool FdIsSet(std::span<const u8> set, size_t fd) {
    return fd / 8 < set.size() && ((set[fd / 8] >> (fd % 8)) & 1) != 0;
}

constexpr u32 FLAG_MSG_WAITFORONE = 0x80000;
constexpr u32 FLAG_MSG_NOSIGNAL = 0x20000;

using SelectClock = std::chrono::steady_clock;

SelectClock::time_point TimeoutDeadline(u32 timeout_ms) {
    if (timeout_ms == 0) {
        return SelectClock::time_point::max();
    }
    return SelectClock::now() + std::chrono::milliseconds{timeout_ms};
}

Network::Errno OpenSignalSocket(Network::Socket& socket) {
    Network::Errno host_errno =
        socket.Initialize(Network::Domain::INET, Network::Type::DGRAM, Network::Protocol::UDP);
    if (host_errno != Network::Errno::SUCCESS) {
        return host_errno;
    }
    host_errno = socket.Bind(Network::SockAddrIn{
        .family = Network::Domain::INET,
        .ip = {127, 0, 0, 1},
        .portno = 0,
    });
    if (host_errno != Network::Errno::SUCCESS) {
        return host_errno;
    }
    const auto [address, name_errno] = socket.GetSockName();
    if (name_errno != Network::Errno::SUCCESS) {
        return name_errno;
    }
    host_errno = socket.Connect(address);
    if (host_errno != Network::Errno::SUCCESS) {
        return host_errno;
    }
    return socket.SetNonBlock(true);
}

std::vector<u8> ReadMessages(HLERequestContext& ctx) {
    std::vector<u8> messages;
    if (!ctx.BufferDescriptorB().empty()) {
        const auto& buffer = ctx.BufferDescriptorB()[0];
        messages.resize(buffer.Size());
        if (!ctx.GetMemory().ReadBlock(buffer.Address(), messages.data(), messages.size())) {
            messages.clear();
        }
    }
    return messages;
}

struct SerializedMessage {
    std::span<u8> name;
    std::span<u8> control;
    std::span<u8> msg_flags;
    std::span<u8> msg_len;
};

class MessageParser {
public:
    explicit MessageParser(std::span<u8> buffer_) : buffer{buffer_} {}

    std::optional<std::span<u8>> Take(u64 size) {
        if (buffer.size() - offset < size) {
            return std::nullopt;
        }
        const std::span<u8> field = buffer.subspan(offset, static_cast<size_t>(size));
        offset += static_cast<size_t>(size);
        return field;
    }

    std::optional<std::span<u8>> TakeSized(size_t size_width) {
        const auto size_field = Take(size_width);
        if (!size_field) {
            return std::nullopt;
        }
        return Take(size_width == sizeof(u64) ? GetValue<u64>(*size_field)
                                              : GetValue<u32>(*size_field));
    }

    std::optional<SerializedMessage> TakeMessage(std::vector<std::span<u8>>& iovs) {
        iovs.clear();
        const auto name = TakeSized(sizeof(u32));
        const auto iov_count = name ? Take(sizeof(u32)) : std::nullopt;
        if (!iov_count) {
            return std::nullopt;
        }
        const u32 count = GetValue<u32>(*iov_count);
        for (u32 index = 0; index < count; ++index) {
            const auto iov = TakeSized(sizeof(u64));
            if (!iov) {
                return std::nullopt;
            }
            iovs.push_back(*iov);
        }
        const auto control = TakeSized(sizeof(u32));
        const auto msg_flags = control ? Take(sizeof(u32)) : std::nullopt;
        const auto msg_len = msg_flags ? Take(sizeof(u32)) : std::nullopt;
        if (!msg_len) {
            return std::nullopt;
        }
        return SerializedMessage{
            .name = *name,
            .control = *control,
            .msg_flags = *msg_flags,
            .msg_len = *msg_len,
        };
    }

private:
    std::span<u8> buffer;
    size_t offset = 0;
};

}

struct BSD_USA::EventFdState {
    static constexpr u32 FLAG_SEMAPHORE = 1;
    static constexpr u32 FLAG_NONBLOCK = 4;
    static constexpr u64 MAX_COUNTER = 0xFFFF'FFFF'FFFF'FFFE;

    std::mutex mutex;
    u64 counter = 0;
    std::atomic<u64> version{0};
    std::atomic<s32> status_flags{0};
    bool semaphore = false;
    bool closed = false;

    bool IsNonBlocking() const {
        return (status_flags.load(std::memory_order_relaxed) & Network::FLAG_O_NONBLOCK) != 0;
    }

    std::pair<s32, Errno> Read(std::span<u8> message, u64& blocked_version) {
        if (message.size() < sizeof(u64)) {
            return {-1, Errno::INVAL};
        }
        std::scoped_lock lock{mutex};
        if (closed) {
            return {-1, Errno::BADF};
        }
        if (counter == 0) {
            blocked_version = version.load(std::memory_order_relaxed);
            return {-1, Errno::AGAIN};
        }
        const u64 value = semaphore ? 1 : counter;
        counter -= value;
        version.fetch_add(1, std::memory_order_relaxed);
        std::memcpy(message.data(), &value, sizeof(value));
        return {static_cast<s32>(sizeof(value)), Errno::SUCCESS};
    }

    std::pair<s32, Errno> Write(std::span<const u8> message, u64& blocked_version) {
        if (message.size() < sizeof(u64)) {
            return {-1, Errno::INVAL};
        }
        u64 value;
        std::memcpy(&value, message.data(), sizeof(value));
        if (value == (std::numeric_limits<u64>::max)()) {
            return {-1, Errno::INVAL};
        }
        std::scoped_lock lock{mutex};
        if (closed) {
            return {-1, Errno::BADF};
        }
        if (value > MAX_COUNTER - counter) {
            blocked_version = version.load(std::memory_order_relaxed);
            return {-1, Errno::AGAIN};
        }
        counter += value;
        version.fetch_add(1, std::memory_order_relaxed);
        return {static_cast<s32>(sizeof(value)), Errno::SUCCESS};
    }

    std::tuple<u64, bool, bool> Readiness() {
        std::scoped_lock lock{mutex};
        return {version.load(std::memory_order_relaxed), counter != 0, counter < MAX_COUNTER};
    }

    void DescriptorClosed() {
        std::scoped_lock lock{mutex};
        version.fetch_add(1, std::memory_order_relaxed);
    }

    void Close() {
        std::scoped_lock lock{mutex};
        closed = true;
    }
};

namespace {
std::atomic<bool> end_waits{false};
}

struct BSD_USA::SelectRequest {
    size_t nfds = 0;
    std::array<std::vector<u8>, 3> fd_sets;
    std::vector<PollFD> pollfds;
    SelectClock::time_point deadline = SelectClock::time_point::max();
    u64 file_descriptor_generation = 0;
    u32 messages_done = 0;
    size_t message_offset = 0;
    std::vector<u8> reply;
    bool can_end_early = false;
};

struct BSD_USA::SelectWait {
    struct Entry {
        s32 fd;
        std::shared_ptr<Network::SocketBase> socket;
        std::shared_ptr<EventFdState> event_fd;
        u64 event_fd_version = 0;
        std::optional<u64> generation;
        Network::PollEvents events{};
        bool emulated = false;
    };

    std::vector<Entry> entries;
    SelectClock::time_point recheck = SelectClock::time_point::max();
};

class BSD_USA::SelectNotifier {
public:
    SelectNotifier(Core::System& system, Kernel::KEvent* deferral_event_)
        : kernel{system.Kernel()}, deferral_event{deferral_event_} {
        {
            std::scoped_lock lock{notifiers_mutex};
            notifiers.push_back(this);
        }
        if (const Network::Errno host_errno = OpenSignalSocket(wake_socket);
            host_errno != Network::Errno::SUCCESS) {
            LOG_ERROR(Service, "Failed to open the wake socket of Select, which cannot wait: {}",
                      static_cast<int>(host_errno));
            stopped = true;
            return;
        }
        thread = kernel.RunOnHostCoreThread("bsdsocket:select", [this] { Run(); });
    }

    ~SelectNotifier() {
        {
            std::scoped_lock lock{notifiers_mutex};
            std::erase(notifiers, this);
        }
        {
            std::scoped_lock lock{mutex};
            stopped = true;
            Wake();
        }
        if (thread.joinable()) {
            thread.join();
        }
        deferral_event->Close(kernel);
    }

    static void WakeAll() {
        std::scoped_lock lock{notifiers_mutex};
        for (SelectNotifier* const notifier : notifiers) {
            std::scoped_lock notifier_lock{notifier->mutex};
            notifier->Wake();
        }
    }

    std::optional<SelectRequest> Take(const HLERequestContext& ctx) {
        std::scoped_lock lock{mutex};
        const auto it = requests.find(&ctx);
        if (it == requests.end()) {
            return std::nullopt;
        }
        SelectRequest request = std::move(it->second.request);
        requests.erase(it);
        return request;
    }

    bool Defer(const HLERequestContext& ctx, SelectRequest& request, SelectWait& wait) {
        std::scoped_lock lock{mutex};
        if (stopped) {
            return false;
        }
        requests.insert_or_assign(&ctx, Deferred{
                                            .request = std::move(request),
                                            .wait = std::move(wait),
                                            .id = ++last_id,
                                            .armed = true,
                                        });
        Wake();
        return true;
    }

    void Cancel(const HLERequestContext& ctx) {
        std::scoped_lock lock{mutex};
        const auto it = requests.find(&ctx);
        if (it == requests.end()) {
            return;
        }
        const bool armed = it->second.armed;
        requests.erase(it);
        if (armed) {
            Wake();
        }
    }

    void NotifyChange(const Network::SocketBase* closing = nullptr) {
        std::unique_lock lock{mutex};
        if (!polling) {
            return;
        }
        const bool polls_closing =
            closing != nullptr &&
            std::any_of(polled_sockets.begin(), polled_sockets.end(),
                        [closing](const auto& socket) { return socket.get() == closing; });
        if (!polls_closing && std::none_of(requests.begin(), requests.end(),
                                           [](const auto& item) { return item.second.armed; })) {
            return;
        }
        const u64 epoch = poll_epoch;
        Wake();
        while (polls_closing && poll_epoch == epoch) {
            poll_done.wait_for(lock, std::chrono::milliseconds{50});
            Wake();
        }
    }

private:
    struct Deferred {
        SelectRequest request;
        SelectWait wait;
        u64 id;
        bool armed;
    };

    void Wake() {
        if (!polling || wake_pending) {
            return;
        }
        constexpr std::array<u8, 1> token{};
        const Network::Errno host_errno = wake_socket.Send(token, 0).second;
        wake_pending = host_errno == Network::Errno::SUCCESS || host_errno == Network::Errno::AGAIN;
        if (!wake_pending) {
            LOG_ERROR(Service, "Failed to wake Select's host poll: {}",
                      static_cast<int>(host_errno));
        }
    }

    static bool IsCurrent(const SelectWait& wait) {
        return std::all_of(
            wait.entries.begin(), wait.entries.end(), [](const SelectWait::Entry& entry) {
                const FileDescriptor* const descriptor = FindOpenDescriptor(entry.fd);
                return descriptor != nullptr && descriptor->socket == entry.socket &&
                       descriptor->event_fd == entry.event_fd &&
                       (!entry.generation ||
                        file_descriptor_generations[entry.fd] == *entry.generation) &&
                       (!entry.event_fd ||
                        entry.event_fd->version.load(std::memory_order_relaxed) ==
                                               entry.event_fd_version);
            });
    }

    static bool HasEmulatedReady(const SelectWait& wait) {
        return std::any_of(wait.entries.begin(), wait.entries.end(),
                           [](const SelectWait::Entry& entry) {
                return entry.emulated && True(entry.events) &&
                                      True(entry.socket->EmulatedPoll(entry.events)
                                               .value_or(Network::PollEvents{}));
            });
    }

    void Run() {
        constexpr auto failure_backoff = std::chrono::milliseconds{50};

        std::vector<Network::PollFD> pollfds;
        std::vector<std::pair<const HLERequestContext*, u64>> polled_for;
        std::unique_lock lock{mutex};
        while (true) {
            if (Network::SocketOperationsCancelled()) {
                stopped = true;
            }
            const auto now = SelectClock::now();
            auto wake_at = SelectClock::time_point::max();
            bool retry = false;
            pollfds.clear();
            polled_for.clear();
            polled_sockets.clear();
            {
                std::scoped_lock table_lock{file_descriptors_mutex};
                for (auto& [ctx, deferred] : requests) {
                    if (!deferred.armed) {
                        continue;
                    }
                    if (stopped || now >= deferred.request.deadline ||
                        now >= deferred.wait.recheck || !IsCurrent(deferred.wait) ||
                        (deferred.request.can_end_early && end_waits.load()) ||
                        HasEmulatedReady(deferred.wait)) {
                        deferred.armed = false;
                        retry = true;
                        continue;
                    }
                    wake_at =
                        (std::min)({wake_at, deferred.request.deadline, deferred.wait.recheck});
                    for (const SelectWait::Entry& entry : deferred.wait.entries) {
                        if (entry.emulated || False(entry.events)) {
                            continue;
                        }
                        pollfds.push_back(Network::PollFD{
                            .socket = entry.socket.get(),
                            .events = entry.events,
                            .revents = Network::PollEvents{},
                        });
                        polled_for.emplace_back(ctx, deferred.id);
                        polled_sockets.push_back(entry.socket);
                    }
                }
            }
            if (retry) {
                polled_sockets.clear();
                lock.unlock();
                deferral_event->Signal(kernel);
                lock.lock();
                continue;
            }
            if (stopped) {
                return;
            }

            pollfds.push_back(Network::PollFD{
                .socket = &wake_socket,
                .events = Network::PollEvents::In,
                .revents = Network::PollEvents{},
            });
            s32 timeout = -1;
            if (wake_at != SelectClock::time_point::max()) {
                const auto remaining =
                    std::chrono::ceil<std::chrono::milliseconds>(wake_at - now).count();
                timeout = static_cast<s32>(std::clamp<std::chrono::milliseconds::rep>(
                    remaining, 0, (std::numeric_limits<s32>::max)()));
            }
            polling = true;
            lock.unlock();
            const auto [polled, poll_errno] = Network::Poll(pollfds, timeout);
            lock.lock();
            polling = false;
            ++poll_epoch;
            polled_sockets.clear();
            poll_done.notify_all();

            const Network::PollEvents wake_revents = pollfds.back().revents;
            if (True(wake_revents & Network::PollEvents::In)) {
                std::array<u8, 16> sink;
                while (wake_socket.Recv(0, sink).first > 0) {
                }
            }
            wake_pending = false;

            const bool failed = polled < 0 || True(wake_revents & (Network::PollEvents::Err |
                                                   Network::PollEvents::Hup |
                                                   Network::PollEvents::Nval));
            if (failed) {
                LOG_ERROR(Service, "Select's host poll failed: {}", static_cast<int>(poll_errno));
            }
            for (size_t i = 0; i < polled_for.size(); ++i) {
                if (!failed && False(pollfds[i].revents)) {
                    continue;
                }
                const auto it = requests.find(polled_for[i].first);
                if (it != requests.end() && it->second.armed &&
                    it->second.id == polled_for[i].second) {
                    it->second.armed = false;
                    retry = true;
                }
            }
            if (retry || failed) {
                lock.unlock();
                if (retry) {
                    deferral_event->Signal(kernel);
                }
                if (failed) {
                    std::this_thread::sleep_for(failure_backoff);
                }
                lock.lock();
            }
        }
    }

    Kernel::KernelCore& kernel;
    Kernel::KEvent* const deferral_event;
    Network::Socket wake_socket;

    std::mutex mutex;
    std::condition_variable poll_done;
    std::unordered_map<const HLERequestContext*, Deferred> requests;
    u64 last_id = 0;
    std::vector<std::shared_ptr<Network::SocketBase>> polled_sockets;
    u64 poll_epoch = 0;
    bool polling = false;
    bool wake_pending = false;
    bool stopped = false;

    std::jthread thread;

    inline static std::mutex notifiers_mutex;
    inline static std::vector<SelectNotifier*> notifiers;
};

void EndSocketWaits(bool end) {
    end_waits.store(end);
    if (end) {
        BSD_USA::SelectNotifier::WakeAll();
    }
}

std::shared_ptr<BSD_USA::SelectNotifier> BSD_USA::CreateSelectNotifier(
    Core::System& system, ServerManager& server_manager) {
    Kernel::KEvent* deferral_event{};
    server_manager.ManageDeferral(&deferral_event);
    auto notifier = std::make_shared<SelectNotifier>(system, deferral_event);
    server_manager.SetDeferralCancelHandler(
        [weak_notifier = std::weak_ptr{notifier}](const HLERequestContext& ctx) {
            if (const auto locked_notifier = weak_notifier.lock()) {
                locked_notifier->Cancel(ctx);
            }
        });
    return notifier;
}

bool BSD_USA::DeferSocketWait(HLERequestContext& ctx, s32 fd, const FileDescriptor& descriptor,
                              u64 generation, bool send, SelectRequest& request) {
    if (Network::SocketOperationsCancelled()) {
        return false;
    }
    const Network::PollEvents events =
        send ? Network::PollEvents::Out : Network::PollEvents::RdNorm;
    request.file_descriptor_generation = generation;
    SelectWait wait{
        .entries = {SelectWait::Entry{
            .fd = fd,
            .socket = descriptor.socket,
            .generation = generation,
            .events = events,
            .emulated = descriptor.socket->EmulatedPoll(events).has_value(),
        }},
    };
    if (!select_notifier->Defer(ctx, request, wait)) {
        return false;
    }
    ctx.SetIsDeferred();
    return true;
}

void BSD_USA::AcceptWork::Execute(BSD_USA* bsd) {
    std::tie(ret, bsd_errno) = bsd->AcceptImpl(fd, write_buffer);
}

void BSD_USA::AcceptWork::Response(HLERequestContext& ctx) {
    if (write_buffer.size() > 0) {
        ctx.WriteBuffer(write_buffer);
    }

    IPC::ResponseBuilder rb{ctx, 5};
    rb.Push(ResultSuccess);
    rb.Push<s32>(ret);
    rb.PushEnum(bsd_errno);
    rb.Push<u32>(static_cast<u32>(write_buffer.size()));
}

void BSD_USA::ConnectWork::Execute(BSD_USA* bsd) {
    bsd_errno = bsd->ConnectImpl(fd, addr);
}

void BSD_USA::ConnectWork::Response(HLERequestContext& ctx) {
    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(bsd_errno == Errno::SUCCESS ? 0 : -1);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::RecvWork::Execute(BSD_USA* bsd) {
    std::tie(ret, bsd_errno) = bsd->RecvImpl(fd, flags, message);
}

void BSD_USA::RecvWork::Response(HLERequestContext& ctx) {
    ctx.WriteBuffer(message);

    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(ret);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::RecvFromWork::Execute(BSD_USA* bsd) {
    std::tie(ret, bsd_errno) = bsd->RecvFromImpl(fd, flags, message, addr);
}

void BSD_USA::RecvFromWork::Response(HLERequestContext& ctx) {
    ctx.WriteBuffer(message, 0);
    if (!addr.empty()) {
        ctx.WriteBuffer(addr, 1);
    }

    IPC::ResponseBuilder rb{ctx, 5};
    rb.Push(ResultSuccess);
    rb.Push<s32>(ret);
    rb.PushEnum(bsd_errno);
    rb.Push<u32>(static_cast<u32>(addr.size()));
}

void BSD_USA::SendWork::Execute(BSD_USA* bsd) {
    std::tie(ret, bsd_errno) = bsd->SendImpl(fd, flags, message);
}

void BSD_USA::SendWork::Response(HLERequestContext& ctx) {
    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(ret);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::SendToWork::Execute(BSD_USA* bsd) {
    std::tie(ret, bsd_errno) = bsd->SendToImpl(fd, flags, message, addr);
}

void BSD_USA::SendToWork::Response(HLERequestContext& ctx) {
    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(ret);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::RegisterClient(HLERequestContext& ctx) {
    LOG_WARNING(Service, "(STUBBED) called");

    IPC::ResponseBuilder rb{ctx, 3};

    rb.Push(ResultSuccess);
    rb.Push<s32>(0);
}

void BSD_USA::StartMonitoring(HLERequestContext& ctx) {
    LOG_WARNING(Service, "(STUBBED) called");

    IPC::ResponseBuilder rb{ctx, 2};

    rb.Push(ResultSuccess);
}

void BSD_USA::Socket(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const u32 domain = rp.Pop<u32>();
    const u32 type = rp.Pop<u32>();
    const u32 protocol = rp.Pop<u32>();

    LOG_DEBUG(Service, "called. domain={} type={} protocol={}", domain, type, protocol);

    const auto [fd, bsd_errno] = SocketImpl(Domain(domain), Type(type), Protocol(protocol));

    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(fd);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::SocketExempt(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const u32 domain = rp.Pop<u32>();
    const u32 type = rp.Pop<u32>();
    const u32 protocol = rp.Pop<u32>();

    LOG_DEBUG(Service, "called. domain={} type={} protocol={}", domain, type, protocol);

    auto [fd, bsd_errno] = SocketImpl(Domain(domain), Type(type), Protocol(protocol));
    if (bsd_errno == Errno::SUCCESS) {
        bsd_errno = ShutdownImpl(fd, 0);
    }

    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(fd);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::Select(HLERequestContext& ctx) {
    struct InputParameters {
        s32 nfds;
        u32 reserved;
        s64 timeout_seconds;
        s64 timeout_microseconds;
        u8 timeout_is_null;
    };
    static_assert(sizeof(InputParameters) == 0x20);

    const auto reply = [&ctx](s32 ret, Errno bsd_errno) {
        IPC::ResponseBuilder rb{ctx, 4};
        rb.Push(ResultSuccess);
        rb.Push<s32>(ret);
        rb.PushEnum(bsd_errno);
    };

    std::optional<SelectRequest> request = select_notifier->Take(ctx);
    if (!request) {
        IPC::RequestParser rp{ctx};
        const auto input = rp.PopRaw<InputParameters>();
        const bool timeout_is_null = input.timeout_is_null != 0;

        LOG_DEBUG(Service, "called. nfds={} timeout={}s+{}us null={}", input.nfds,
                  input.timeout_seconds, input.timeout_microseconds, timeout_is_null);

        if (input.nfds < 0) {
            reply(-1, Errno::INVAL);
            return;
        }
        request.emplace();
        request->can_end_early = true;
        request->nfds = (std::min)(static_cast<size_t>(input.nfds), MAX_FD);
        const size_t set_size = (request->nfds + 63) / 64 * 8;
        bool bad_descriptor = false;
        for (size_t set = 0; set < request->fd_sets.size(); ++set) {
            if (!ctx.CanReadBuffer(set)) {
                continue;
            }
            const std::span<const u8> buffer = ctx.ReadBuffer(set);
            const std::span<const u8> copied = buffer.first((std::min)(set_size, buffer.size()));
            request->fd_sets[set].assign(copied.begin(), copied.end());
            const size_t end = (std::min)(static_cast<size_t>(input.nfds), buffer.size() * 8);
            for (size_t fd = MAX_FD; fd < end && !bad_descriptor; ++fd) {
                bad_descriptor = FdIsSet(buffer, fd);
            }
        }
        if (bad_descriptor) {
            reply(-1, Errno::BADF);
            return;
        }
        if (!timeout_is_null) {
            if (input.timeout_seconds < 0 || input.timeout_microseconds < 0 ||
                input.timeout_microseconds >= 1'000'000) {
                reply(-1, Errno::INVAL);
                return;
            }
            if (input.timeout_seconds <= (std::numeric_limits<s32>::max)()) {
                request->deadline = SelectClock::now() +
                                    std::chrono::seconds{input.timeout_seconds} +
                                    std::chrono::microseconds{input.timeout_microseconds};
            }
        }
    }

    std::array<std::vector<u8>, 3> ready_sets;
    SelectWait wait;
    std::optional<std::pair<s32, Errno>> result = SelectImpl(*request, ready_sets, wait);
    if (!result) {
        if (select_notifier->Defer(ctx, *request, wait)) {
            ctx.SetIsDeferred();
            return;
        }
        result.emplace(-1, Errno::INTR);
    }
    const auto [ret, bsd_errno] = *result;

    if (ret >= 0) {
        for (size_t set = 0; set < ready_sets.size(); ++set) {
            const size_t size = ctx.CanWriteBuffer(set) ? (std::min)(ready_sets[set].size(),
                                                                     ctx.GetWriteBufferSize(set))
                    : 0;
            if (size > 0) {
                ctx.WriteBuffer(ready_sets[set].data(), size, set);
            }
        }
    }
    reply(ret, bsd_errno);
}

void BSD_USA::Poll(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 nfds = rp.Pop<s32>();
    const s32 timeout = rp.Pop<s32>();

    std::vector<u8> write_buffer(ctx.GetWriteBufferSize());
    const auto result = PollImpl(ctx, write_buffer, nfds, timeout);
    if (!result) {
        return;
    }
    const auto [ret, bsd_errno] = *result;
    if (ret >= 0) {
        ctx.WriteBuffer(write_buffer);
    }

    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(ret);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::Accept(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();

    LOG_DEBUG(Service, "called. fd={}", fd);

    ExecuteWork(ctx, AcceptWork{
                         .fd = fd,
                         .write_buffer = std::vector<u8>(ctx.GetWriteBufferSize()),
                     });
}

void BSD_USA::Bind(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();

    LOG_DEBUG(Service, "called. fd={} addrlen={}", fd, ctx.GetReadBufferSize());
    BuildErrnoResponse(ctx, BindImpl(fd, ctx.ReadBuffer()));
}

void BSD_USA::Connect(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();

    LOG_DEBUG(Service, "called. fd={} addrlen={}", fd, ctx.GetReadBufferSize());

    ExecuteWork(ctx, ConnectWork{
                         .fd = fd,
                         .addr = ctx.ReadBuffer(),
                     });
}

void BSD_USA::GetPeerName(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();

    LOG_DEBUG(Service, "called. fd={}", fd);

    std::vector<u8> write_buffer(ctx.GetWriteBufferSize());
    const Errno bsd_errno = GetPeerNameImpl(fd, write_buffer);
    if (bsd_errno == Errno::SUCCESS && !write_buffer.empty()) {
        ctx.WriteBuffer(write_buffer);
    }

    IPC::ResponseBuilder rb{ctx, 5};
    rb.Push(ResultSuccess);
    rb.Push<s32>(bsd_errno != Errno::SUCCESS ? -1 : 0);
    rb.PushEnum(bsd_errno);
    rb.Push<u32>(static_cast<u32>(write_buffer.size()));
}

void BSD_USA::GetSockName(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();

    LOG_DEBUG(Service, "called. fd={}", fd);

    std::vector<u8> write_buffer(ctx.GetWriteBufferSize());
    const Errno bsd_errno = GetSockNameImpl(fd, write_buffer);
    if (bsd_errno == Errno::SUCCESS && !write_buffer.empty()) {
        ctx.WriteBuffer(write_buffer);
    }

    IPC::ResponseBuilder rb{ctx, 5};
    rb.Push(ResultSuccess);
    rb.Push<s32>(bsd_errno != Errno::SUCCESS ? -1 : 0);
    rb.PushEnum(bsd_errno);
    rb.Push<u32>(static_cast<u32>(write_buffer.size()));
}

void BSD_USA::GetSockOpt(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();
    const u32 level = rp.Pop<u32>();
    const auto optname = static_cast<OptName>(rp.Pop<u32>());

    std::vector<u8> optval(ctx.GetWriteBufferSize());

    LOG_DEBUG(Service, "called. fd={} level={} optname={:#x} len={:#x}", fd, level, optname,
              optval.size());

    const Errno err = GetSockOptImpl(fd, level, optname, optval);

    if (err == Errno::SUCCESS && !optval.empty()) {
        ctx.WriteBuffer(optval);
    }

    IPC::ResponseBuilder rb{ctx, 5};
    rb.Push(ResultSuccess);
    rb.Push<s32>(err == Errno::SUCCESS ? 0 : -1);
    rb.PushEnum(err);
    rb.Push<u32>(static_cast<u32>(optval.size()));
}

void BSD_USA::Listen(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();
    const s32 backlog = rp.Pop<s32>();

    LOG_DEBUG(Service, "called. fd={} backlog={}", fd, backlog);

    BuildErrnoResponse(ctx, ListenImpl(fd, backlog));
}

void BSD_USA::Fcntl(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();
    const s32 cmd = rp.Pop<s32>();
    const s32 arg = rp.Pop<s32>();

    LOG_DEBUG(Service, "called. fd={} cmd={} arg={}", fd, cmd, arg);

    const auto [ret, bsd_errno] = FcntlImpl(fd, static_cast<FcntlCmd>(cmd), arg);

    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(ret);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::SetSockOpt(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};

    const s32 fd = rp.Pop<s32>();
    const u32 level = rp.Pop<u32>();
    const OptName optname = static_cast<OptName>(rp.Pop<u32>());
    const auto optval = ctx.ReadBuffer();

    LOG_DEBUG(Service, "called. fd={} level={} optname={:#x} optlen={}", fd, level,
              static_cast<u32>(optname), optval.size());

    BuildErrnoResponse(ctx, SetSockOptImpl(fd, level, optname, optval));
}

void BSD_USA::Shutdown(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};

    const s32 fd = rp.Pop<s32>();
    const s32 how = rp.Pop<s32>();

    LOG_DEBUG(Service, "called. fd={} how={}", fd, how);

    BuildErrnoResponse(ctx, ShutdownImpl(fd, how));
}

void BSD_USA::Recv(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};

    const s32 fd = rp.Pop<s32>();
    const u32 flags = rp.Pop<u32>();

    LOG_DEBUG(Service, "called. fd={} flags={:#x} len={}", fd, flags, ctx.GetWriteBufferSize());

    ExecuteWork(ctx, RecvWork{
                         .fd = fd,
                         .flags = flags,
                         .message = std::vector<u8>(ctx.GetWriteBufferSize()),
                     });
}

void BSD_USA::RecvFrom(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};

    const s32 fd = rp.Pop<s32>();
    const u32 flags = rp.Pop<u32>();

    LOG_DEBUG(Service, "called. fd={} flags={:#x} len={} addrlen={}", fd, flags,
              ctx.GetWriteBufferSize(0), ctx.GetWriteBufferSize(1));

    ExecuteWork(ctx, RecvFromWork{
                         .fd = fd,
                         .flags = flags,
                         .message = std::vector<u8>(ctx.GetWriteBufferSize(0)),
                         .addr = std::vector<u8>(ctx.GetWriteBufferSize(1)),
                     });
}

void BSD_USA::Send(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};

    const s32 fd = rp.Pop<s32>();
    const u32 flags = rp.Pop<u32>();

    LOG_DEBUG(Service, "called. fd={} flags={:#x} len={}", fd, flags, ctx.GetReadBufferSize());

    ExecuteWork(ctx, SendWork{
                         .fd = fd,
                         .flags = flags,
                         .message = ctx.ReadBuffer(),
                     });
}

void BSD_USA::SendTo(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();
    const u32 flags = rp.Pop<u32>();

    LOG_DEBUG(Service, "called. fd={} flags=0x{} len={} addrlen={}", fd, flags,
              ctx.GetReadBufferSize(0), ctx.GetReadBufferSize(1));

    ExecuteWork(ctx, SendToWork{
                         .fd = fd,
                         .flags = flags,
                         .message = ctx.ReadBuffer(0),
                         .addr = ctx.ReadBuffer(1),
                     });
}

void BSD_USA::RecvMMsg(HLERequestContext& ctx) {
    struct InputParameters {
        s32 fd;
        u32 vlen;
        u32 flags;
        u32 reserved;
        s64 timeout_seconds;
        s64 timeout_nanoseconds;
    };
    static_assert(sizeof(InputParameters) == 0x20);

    IPC::RequestParser rp{ctx};
    const auto input = rp.PopRaw<InputParameters>();

    std::vector<u8> messages = ReadMessages(ctx);

    LOG_DEBUG(Service, "called. fd={} vlen={} flags={:#x} timeout={}s+{}ns len={}", input.fd,
              input.vlen, input.flags, input.timeout_seconds, input.timeout_nanoseconds,
              messages.size());

    const auto result = RecvMMsgImpl(ctx, input.fd, input.vlen, input.flags, input.timeout_seconds,
                                     input.timeout_nanoseconds, messages);
    if (!result) {
        return;
    }
    const auto [ret, bsd_errno] = *result;
    if (ret > 0) {
        ctx.WriteBuffer(messages);
    }

    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(ret);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::SendMMsg(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();
    const u32 vlen = rp.Pop<u32>();
    const u32 flags = rp.Pop<u32>();

    std::vector<u8> messages = ReadMessages(ctx);

    LOG_DEBUG(Service, "called. fd={} vlen={} flags={:#x} len={}", fd, vlen, flags,
              messages.size());

    const auto result = SendMMsgImpl(ctx, fd, vlen, flags, messages);
    if (!result) {
        return;
    }
    const auto [ret, bsd_errno] = *result;
    if (ret > 0) {
        ctx.WriteBuffer(messages);
    }

    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(ret);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::Write(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();

    LOG_DEBUG(Service, "called. fd={} len={}", fd, ctx.GetReadBufferSize());

    const auto result = WriteImpl(ctx, fd, ctx.ReadBuffer());
    if (!result) {
        return;
    }
    const auto [ret, bsd_errno] = *result;

    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(ret);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::Read(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();

    LOG_DEBUG(Service, "called. fd={} len={}", fd, ctx.GetWriteBufferSize());

    std::vector<u8> message(ctx.GetWriteBufferSize());
    const auto result = ReadImpl(ctx, fd, message);
    if (!result) {
        return;
    }
    const auto [ret, bsd_errno] = *result;
    if (ret > 0) {
        ctx.WriteBuffer(message.data(), static_cast<size_t>(ret));
    }

    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(ret);
    rb.PushEnum(bsd_errno);
}

void BSD_USA::Close(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const s32 fd = rp.Pop<s32>();

    LOG_DEBUG(Service, "called. fd={}", fd);

    BuildErrnoResponse(ctx, CloseImpl(fd));
}

void BSD_USA::DuplicateSocket(HLERequestContext& ctx) {
    struct InputParameters {
        s32 fd;
        u64 reserved;
    };
    static_assert(sizeof(InputParameters) == 0x10);

    struct OutputParameters {
        s32 ret;
        Errno bsd_errno;
    };
    static_assert(sizeof(OutputParameters) == 0x8);

    IPC::RequestParser rp{ctx};
    auto input = rp.PopRaw<InputParameters>();

    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    if (is_user) {
        rb.PushRaw(OutputParameters{
            .ret = 0,
            .bsd_errno = Errno::INVAL,
        });
        return;
    }

    auto const res_v = DuplicateSocketImpl(input.fd);
    if (auto* res = std::get_if<s32>(&res_v)) {
        rb.PushRaw(OutputParameters{
            .ret = *res,
            .bsd_errno = Errno::SUCCESS,
        });
    } else {
        auto* err = std::get_if<Errno>(&res_v);
        rb.PushRaw(OutputParameters{
            .ret = 0,
            .bsd_errno = *err,
        });
    }
}

void BSD_USA::EventFd(HLERequestContext& ctx) {
    struct InputParameters {
        u32 flags;
        u64 initval;
    };
    static_assert(sizeof(InputParameters) == 0x10);

    IPC::RequestParser rp{ctx};
    const auto input = rp.PopRaw<InputParameters>();

    LOG_DEBUG(Service, "called. initval={} flags={:#x}", input.initval, input.flags);

    const auto [fd, bsd_errno] = EventFdImpl(input.initval, input.flags);

    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<s32>(fd);
    rb.PushEnum(bsd_errno);
}

template <typename Work>
void BSD_USA::ExecuteWork(HLERequestContext& ctx, Work work) {
    work.Execute(this);
    work.Response(ctx);
}

std::pair<s32, Errno> BSD_USA::SocketImpl(Domain domain, Type type, Protocol protocol) {
    if (domain != Domain::Unspecified && domain != Domain::INET) {
        return {-1, Errno::AFNOSUPPORT};
    }

    if (is_user && (type == Type::SEQPACKET || type == Type::RAW)) {
        if (type == Type::RAW && domain == Domain::INET && protocol == Protocol::ICMP) {
        } else {
            return {-1, Errno::INVAL};
        }
    }

    [[maybe_unused]] const bool unk_flag = (static_cast<u32>(type) & 0x20000000) != 0;
    UNIMPLEMENTED_IF_MSG(unk_flag, "Unknown flag in type");
    type = static_cast<Type>(static_cast<u32>(type) & ~0x20000000);

    if (Settings::values.airplane_mode.GetValue() && IsConnectionBased(type)) {
        LOG_ERROR(Service, "Airplane mode is enabled, cannot create socket");
        return {-1, Errno::NOTCONN};
    }

    std::shared_ptr<Network::SocketBase> socket;
    if (system.GetApplicationProcessProgramID() == MarioKartWorldProgramId &&
        domain == Domain::INET && type == Type::RAW && protocol == Protocol::ICMP) {
        socket = std::make_shared<Network::ProxySocket>();
    } else {
        socket = std::make_shared<Network::Socket>();
    }
    const auto initialize_error =
    socket->Initialize(Translate(domain), Translate(type), Translate(protocol));
    if (initialize_error != Network::Errno::SUCCESS) {
        return {-1, Translate(initialize_error)};
    }

    std::scoped_lock lock{file_descriptors_mutex};
    const s32 fd = FindFreeFileDescriptorHandle();
    if (fd < 0) {
        LOG_ERROR(Service, "No more file descriptors available");
        return {-1, Errno::MFILE};
    }

    file_descriptors[fd] = FileDescriptor{
        .socket = std::move(socket),
        .is_connection_based = IsConnectionBased(type),
        .domain = domain,
        .type = type,
        .protocol = protocol,
    };

    LOG_INFO(Service, "New socket fd={}", fd);

    return {fd, Errno::SUCCESS};
}

std::optional<std::pair<s32, Errno>> BSD_USA::PollImpl(HLERequestContext& ctx,
                                                       std::vector<u8>& write_buffer, s32 nfds,
                                                       s32 timeout) {
    using Outcome = std::pair<s32, Errno>;
    constexpr auto recheck_interval = std::chrono::milliseconds{50};
    constexpr PollEvents always_reported = PollEvents::Err | PollEvents::Hup | PollEvents::Nval;

    std::optional<SelectRequest> request = select_notifier->Take(ctx);
    if (!request) {
        LOG_DEBUG(Service, "called. nfds={} timeout={}", nfds, timeout);
        if (nfds <= 0) {
            return Outcome{-1, Errno::SUCCESS};
        }
        const size_t size = static_cast<size_t>(nfds) * sizeof(PollFD);
        const std::span<const u8> read_buffer = ctx.ReadBuffer();
        if (read_buffer.size() < size || write_buffer.size() < size) {
            return Outcome{-1, Errno::INVAL};
        }
        if (timeout < -1) {
            return Outcome{-1, Errno::INVAL};
        }
        request.emplace();
        request->can_end_early = true;
        request->pollfds.resize(static_cast<size_t>(nfds));
        std::memcpy(request->pollfds.data(), read_buffer.data(), size);
        if (timeout >= 0) {
            request->deadline = SelectClock::now() + std::chrono::milliseconds{timeout};
        }
    }
    std::vector<PollFD> fds = request->pollfds;

    SelectWait wait;
    bool recheck = false;
    std::vector<Network::PollFD> host_pollfds;
    std::vector<size_t> host_entries;
    std::vector<size_t> host_wait_entries;
    {
        std::scoped_lock lock{file_descriptors_mutex};
        for (size_t i = 0; i < fds.size(); ++i) {
            PollFD& pollfd = fds[i];
            pollfd.revents = PollEvents{};
            if (pollfd.fd < 0) {
                continue;
            }
            const FileDescriptor* const descriptor = FindOpenDescriptor(pollfd.fd);
            if (descriptor == nullptr) {
                LOG_TRACE(Service, "File descriptor handle={} is not open", pollfd.fd);
                pollfd.revents = PollEvents::Nval;
                continue;
            }
            const Network::PollEvents events = Translate(pollfd.events);
            SelectWait::Entry entry{
                .fd = pollfd.fd,
                .socket = descriptor->socket,
                .event_fd = descriptor->event_fd,
            };
            if (descriptor->event_fd) {
                const auto [version, readable, writable] = descriptor->event_fd->Readiness();
                entry.event_fd_version = version;
                Network::PollEvents revents{};
                if (readable) {
                    revents |= events & (Network::PollEvents::In | Network::PollEvents::RdNorm);
                }
                if (writable) {
                    revents |= events & Network::PollEvents::Out;
                }
                pollfd.revents = Translate(revents);
            } else if (const auto emulated = descriptor->socket->EmulatedPoll(events)) {
                entry.events = events;
                entry.emulated = true;
                pollfd.revents = Translate(*emulated);
            } else if (!descriptor->socket->IsOpened()) {
                LOG_TRACE(Service, "File descriptor handle={} has no host socket", pollfd.fd);
                pollfd.revents = PollEvents::Nval;
                continue;
            } else {
                entry.events = events;
                recheck |= False(events);
                host_entries.push_back(i);
                host_wait_entries.push_back(wait.entries.size());
                host_pollfds.push_back(Network::PollFD{
                    .socket = descriptor->socket.get(),
                    .events = events,
                    .revents = Network::PollEvents{},
                });
            }
            wait.entries.push_back(std::move(entry));
        }
        if (!host_pollfds.empty()) {
            const auto [polled, poll_errno] = Network::Poll(host_pollfds, 0);
            if (polled < 0) {
                return Outcome{-1, Network::SocketOperationsCancelled() ? Errno::INTR
                                                                         : Translate(poll_errno)};
            }
        }
    }
    for (size_t i = 0; i < host_pollfds.size(); ++i) {
        PollFD& pollfd = fds[host_entries[i]];
        const PollEvents reported = Translate(host_pollfds[i].revents);
        pollfd.revents = reported & (pollfd.events | always_reported);
        if (True(reported) && False(pollfd.revents)) {
            wait.entries[host_wait_entries[i]].events = Network::PollEvents{};
            recheck = true;
        }
    }

    const s32 count = static_cast<s32>(std::count_if(
        fds.begin(), fds.end(), [](const PollFD& pollfd) { return True(pollfd.revents); }));
    const auto now = SelectClock::now();
    if (count == 0 && now < request->deadline && !end_waits.load()) {
        if (Network::SocketOperationsCancelled()) {
            return Outcome{-1, Errno::INTR};
        }
        if (recheck) {
            wait.recheck = now + recheck_interval;
        }
        if (!select_notifier->Defer(ctx, *request, wait)) {
            return Outcome{-1, Errno::INTR};
        }
        ctx.SetIsDeferred();
        return std::nullopt;
    }

    write_buffer.resize(fds.size() * sizeof(PollFD));
    std::memcpy(write_buffer.data(), fds.data(), write_buffer.size());
    return Outcome{count, Errno::SUCCESS};
}

std::optional<std::pair<s32, Errno>> BSD_USA::SelectImpl(const SelectRequest& request,
                                                         std::array<std::vector<u8>, 3>& ready_sets,
                                                         SelectWait& wait) {
    using Outcome = std::pair<s32, Errno>;
    constexpr size_t read_set = 0;
    constexpr size_t write_set = 1;
    constexpr size_t except_set = 2;

    constexpr Network::PollEvents read_events =
        Network::PollEvents::RdNorm | Network::PollEvents::Hup | Network::PollEvents::Err;
    constexpr Network::PollEvents write_events =
        Network::PollEvents::Out | Network::PollEvents::Hup | Network::PollEvents::Err;
    constexpr Network::PollEvents except_events =
        Network::PollEvents::Pri | Network::PollEvents::Err;
    constexpr auto recheck_interval = std::chrono::milliseconds{50};

    std::vector<std::array<bool, 3>> wanted;
    std::vector<std::array<bool, 3>> ready;
    std::vector<Network::PollFD> host_pollfds;
    std::vector<size_t> host_entries;
    wait.entries.clear();
    {
        std::scoped_lock lock{file_descriptors_mutex};
        for (size_t fd = 0; fd < request.nfds; ++fd) {
            std::array<bool, 3> asked{};
            for (size_t set = 0; set < asked.size(); ++set) {
                asked[set] = FdIsSet(request.fd_sets[set], fd);
            }
            if (asked == std::array<bool, 3>{}) {
                continue;
            }
            const FileDescriptor* const descriptor = FindOpenDescriptor(static_cast<s32>(fd));
            if (descriptor == nullptr) {
                LOG_DEBUG(Service, "File descriptor handle={} is not open", fd);
                return Outcome{-1, Errno::BADF};
            }
            SelectWait::Entry entry{
                .fd = static_cast<s32>(fd),
                .socket = descriptor->socket,
                .event_fd = descriptor->event_fd,
            };
            std::array<bool, 3> found{};
            if (descriptor->event_fd) {
                const auto [version, readable, writable] = descriptor->event_fd->Readiness();
                entry.event_fd_version = version;
                found = {asked[read_set] && readable, asked[write_set] && writable, false};
            } else {
                if (asked[read_set]) {
                    entry.events |= Network::PollEvents::RdNorm;
                }
                if (asked[write_set]) {
                    entry.events |= Network::PollEvents::Out;
                }
                if (asked[except_set]) {
                    entry.events |= Network::PollEvents::Pri;
                }
                if (const auto emulated = descriptor->socket->EmulatedPoll(entry.events)) {
                    entry.emulated = true;
                    found = {True(*emulated & Network::PollEvents::RdNorm),
                             True(*emulated & Network::PollEvents::Out),
                             True(*emulated & Network::PollEvents::Pri)};
                } else if (!descriptor->socket->IsOpened()) {
                    LOG_DEBUG(Service, "File descriptor handle={} has no host socket", fd);
                    return Outcome{-1, Errno::BADF};
                } else {
                    host_entries.push_back(wait.entries.size());
                    host_pollfds.push_back(Network::PollFD{
                        .socket = descriptor->socket.get(),
                        .events = entry.events,
                        .revents = Network::PollEvents{},
                    });
                }
            }
            wanted.push_back(asked);
            ready.push_back(found);
            wait.entries.push_back(std::move(entry));
        }
        if (!host_pollfds.empty()) {
            const auto [polled, poll_errno] = Network::Poll(host_pollfds, 0);
            if (polled < 0) {
                return Outcome{-1, Network::SocketOperationsCancelled() ? Errno::INTR
                                                                         : Translate(poll_errno)};
            }
        }
    }

    const auto now = SelectClock::now();
    wait.recheck = SelectClock::time_point::max();
    for (size_t i = 0; i < host_pollfds.size(); ++i) {
        const size_t index = host_entries[i];
        const Network::PollEvents revents = host_pollfds[i].revents;
        if (True(revents & Network::PollEvents::Nval)) {
            return Outcome{-1, Errno::BADF};
        }
        ready[index] = {wanted[index][read_set] && True(revents & read_events),
                        wanted[index][write_set] && True(revents & write_events),
                        wanted[index][except_set] && True(revents & except_events)};
        if (True(revents) && ready[index] == std::array<bool, 3>{}) {
            wait.entries[index].events = Network::PollEvents{};
            wait.recheck = now + recheck_interval;
        }
    }

    s32 count = 0;
    for (const std::array<bool, 3>& found : ready) {
        count += static_cast<s32>(std::count(found.begin(), found.end(), true));
    }
    if (count == 0 && now < request.deadline && !end_waits.load()) {
        if (Network::SocketOperationsCancelled()) {
            return Outcome{-1, Errno::INTR};
        }
        return std::nullopt;
    }

    for (size_t set = 0; set < ready_sets.size(); ++set) {
        ready_sets[set].assign(request.fd_sets[set].size(), 0);
    }
    for (size_t index = 0; index < wait.entries.size(); ++index) {
        const size_t byte = static_cast<size_t>(wait.entries[index].fd) / 8;
        const u8 bit = static_cast<u8>(1U << (wait.entries[index].fd % 8));
        for (size_t set = 0; set < ready_sets.size(); ++set) {
            if (ready[index][set]) {
                ready_sets[set][byte] = static_cast<u8>(ready_sets[set][byte] | bit);
            }
        }
    }
    return Outcome{count, Errno::SUCCESS};
}

std::pair<s32, Errno> BSD_USA::AcceptImpl(s32 fd, std::vector<u8>& write_buffer) {
    auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return {-1, Errno::BADF};
    }

    auto [result, bsd_errno] = descriptor->socket->Accept();
    if (bsd_errno != Network::Errno::SUCCESS) {
        return {-1, Translate(bsd_errno)};
    }

    s32 new_fd;
    {
        std::scoped_lock lock{file_descriptors_mutex};
        new_fd = FindFreeFileDescriptorHandle();
        if (new_fd < 0) {
            LOG_ERROR(Service, "No more file descriptors available");
            return {-1, Errno::MFILE};
        }
        file_descriptors[new_fd] = FileDescriptor{
            .socket = std::move(result.socket),
            .is_connection_based = descriptor->is_connection_based,
            .domain = descriptor->domain,
            .type = descriptor->type,
            .protocol = descriptor->protocol,
            .receive_timeout = descriptor->receive_timeout,
            .send_timeout = descriptor->send_timeout,
        };
    }

    const SockAddrIn guest_addr_in = Translate(result.sockaddr_in);
    PutSockAddr(write_buffer, guest_addr_in);

    return {new_fd, Errno::SUCCESS};
}

Errno BSD_USA::BindImpl(s32 fd, std::span<const u8> addr) {
    const auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return Errno::BADF;
    }
    ASSERT(addr.size() >= 16);

    const auto addr_in = GetValue<SockAddrIn>(addr);
    const auto translated_addr = Translate(addr_in);
    auto socket = descriptor->socket;

    if (descriptor->domain == Domain::INET && descriptor->type == Type::DGRAM &&
        (descriptor->protocol == Protocol::IP || descriptor->protocol == Protocol::UDP) &&
        translated_addr.portno == 12345 && translated_addr.ip[0] != 127 &&
        descriptor->socket->GetFD() != static_cast<decltype(descriptor->socket->GetFD())>(-1) &&
        Network::GetRoomIPv4Address()) {
        auto proxy = std::make_shared<Network::ProxySocket>();
        const auto error =
            proxy->Initialize(Network::Domain::INET, Network::Type::DGRAM, Network::Protocol::UDP);
        if (error != Network::Errno::SUCCESS) {
            return Translate(error);
        }
        proxy->SetReuseAddr(descriptor->reuse_addr);
        proxy->SetReusePort(descriptor->reuse_port);
        proxy->SetBroadcast(descriptor->broadcast);
        proxy->SetRcvTimeo(descriptor->receive_timeout);
        proxy->SetSndTimeo(descriptor->send_timeout);
        proxy->SetNonBlock((descriptor->flags & Network::FLAG_O_NONBLOCK) != 0);
        {
            std::scoped_lock lock{file_descriptors_mutex};
            for (auto& entry : file_descriptors) {
                if (entry && entry->socket == descriptor->socket) {
                    entry->socket = proxy;
                }
            }
        }
        select_notifier->NotifyChange(descriptor->socket.get());
        descriptor->socket->Close();
        socket = std::move(proxy);
    }

    return Translate(socket->Bind(translated_addr));
}

Errno BSD_USA::ConnectImpl(s32 fd, std::span<const u8> addr) {
    const auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return Errno::BADF;
    }

    ASSERT(addr.size() >= 16);

    auto addr_in = GetValue<SockAddrIn>(addr);

    const Errno result = Translate(descriptor->socket->Connect(Translate(addr_in)));

    if (result == Errno::ISCONN) {
        LOG_DEBUG(Service, "returned ISCONN - socket already connected");
        return Errno::SUCCESS;
    }

    return result;
}

Errno BSD_USA::GetPeerNameImpl(s32 fd, std::vector<u8>& write_buffer) {
    const auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return Errno::BADF;
    }

    const auto [addr_in, bsd_errno] = descriptor->socket->GetPeerName();
    if (bsd_errno != Network::Errno::SUCCESS) {
        return Translate(bsd_errno);
    }
    PutSockAddr(write_buffer, Translate(addr_in));
    return Errno::SUCCESS;
}

Errno BSD_USA::GetSockNameImpl(s32 fd, std::vector<u8>& write_buffer) {
    const auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return Errno::BADF;
    }

    const auto [addr_in, bsd_errno] = descriptor->socket->GetSockName();
    if (bsd_errno != Network::Errno::SUCCESS) {
        return Translate(bsd_errno);
    }
    PutSockAddr(write_buffer, Translate(addr_in));
    return Errno::SUCCESS;
}

Errno BSD_USA::ListenImpl(s32 fd, s32 backlog) {
    const auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return Errno::BADF;
    }
    return Translate(descriptor->socket->Listen(backlog));
}

std::pair<s32, Errno> BSD_USA::FcntlImpl(s32 fd, FcntlCmd cmd, s32 arg) {
    const auto descriptor = CopyFileDescriptor(fd);
    if (!descriptor) {
        return {-1, Errno::BADF};
    }

    switch (cmd) {
    case FcntlCmd::GETFL:
        ASSERT(arg == 0);
        if (descriptor->event_fd) {
            return {descriptor->event_fd->status_flags.load(std::memory_order_relaxed),
                    Errno::SUCCESS};
        }
        return {descriptor->flags, Errno::SUCCESS};
    case FcntlCmd::SETFL: {
        if (descriptor->event_fd) {
            descriptor->event_fd->status_flags.store(arg, std::memory_order_relaxed);
            return {0, Errno::SUCCESS};
        }
        const bool enable = (arg & Network::FLAG_O_NONBLOCK) != 0;
        std::scoped_lock lock{file_descriptors_mutex};
        const Errno bsd_errno = Translate(descriptor->socket->SetNonBlock(enable));
        if (bsd_errno != Errno::SUCCESS) {
            return {-1, bsd_errno};
        }
        for (auto& entry : file_descriptors) {
            if (entry && entry->socket == descriptor->socket) {
                entry->flags = arg;
            }
        }
        return {0, Errno::SUCCESS};
    }
    default:
        UNIMPLEMENTED_MSG("Unimplemented cmd={}", cmd);
        return {-1, Errno::SUCCESS};
    }
}

Errno BSD_USA::GetSockOptImpl(s32 fd, u32 level, OptName optname, std::vector<u8>& optval) {
    const auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return Errno::BADF;
    }

    Network::SocketBase* const socket = descriptor->socket.get();

    const auto put_value = [&optval](const auto& value) {
        optval.resize((std::min)(optval.size(), sizeof(value)));
        PutValue(optval, value);
    };
    const auto put_flag = [&put_value](std::pair<bool, Network::Errno> result) {
        const auto [enabled, getsockopt_err] = result;
        if (getsockopt_err != Network::Errno::SUCCESS) {
            return Translate(getsockopt_err);
        }
        put_value(u32{enabled ? 1U : 0U});
        return Errno::SUCCESS;
    };

    if (level == static_cast<u32>(SocketLevel::TCP)) {
        switch (static_cast<TcpOptName>(optname)) {
        case TcpOptName::NODELAY:
            return put_flag(socket->GetNoDelay());
        default:
            UNIMPLEMENTED_MSG("Unimplemented TCP getsockopt optname={:#x}",
                              static_cast<u32>(optname));
            return Errno::SUCCESS;
        }
    }

    if (level != static_cast<u32>(SocketLevel::SOCKET)) {
        UNIMPLEMENTED_MSG("Unknown getsockopt level");
        return Errno::SUCCESS;
    }

    switch (optname) {
    case OptName::REUSEADDR:
        return put_flag(socket->GetReuseAddr());
    case OptName::ERROR_: {
        auto [pending_err, getsockopt_err] = socket->GetPendingError();
        if (getsockopt_err == Network::Errno::SUCCESS) {
            put_value(Translate(pending_err));
        }
        return Translate(getsockopt_err);
    }
    default:
        UNIMPLEMENTED_MSG("Unimplemented optname={}", optname);
        return Errno::SUCCESS;
    }
}

Errno BSD_USA::SetSockOptImpl(s32 fd, u32 level, OptName optname, std::span<const u8> optval) {
    auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return Errno::BADF;
    }

    Network::SocketBase* const socket = descriptor->socket.get();

    if (level == static_cast<u32>(SocketLevel::TCP) &&
        static_cast<TcpOptName>(optname) == TcpOptName::NODELAY) {
        if (optval.size() < sizeof(u32)) {
            return Errno::INVAL;
        }
        return Translate(socket->SetNoDelay(GetValue<u32>(optval) != 0));
    }

    if (level != static_cast<u32>(SocketLevel::SOCKET)) {
        LOG_WARNING(Service, "(STUBBED) setsockopt with level={}, optname={}", level, optname);
        return Errno::SUCCESS;
    }

    if (optname == OptName::LINGER) {
        if (optval.size() < sizeof(Linger)) {
            return Errno::INVAL;
        }
        auto linger = GetValue<Linger>(optval);
        ASSERT(linger.onoff == 0 || linger.onoff == 1);

        return Translate(socket->SetLinger(linger.onoff != 0, linger.linger));
    }

    if (optval.size() < sizeof(u32)) {
        return Errno::INVAL;
    }
    auto value = GetValue<u32>(optval);

    switch (optname) {
    case OptName::REUSEADDR:
        ASSERT(value == 0 || value == 1);
        descriptor->reuse_addr = value != 0;
        if (const auto error = Translate(socket->SetReuseAddr(descriptor->reuse_addr));
            error != Errno::SUCCESS) {
            return error;
        }
        break;
    case OptName::REUSEPORT:
        ASSERT(value == 0 || value == 1);
        descriptor->reuse_port = value != 0;
        if (const auto error = Translate(socket->SetReusePort(descriptor->reuse_port));
            error != Errno::SUCCESS) {
            const bool pending_room_socket =
                error == Errno::OPNOTSUPP &&
                system.GetApplicationProcessProgramID() == MarioKartWorldProgramId &&
                descriptor->domain == Domain::INET && descriptor->type == Type::DGRAM &&
                (descriptor->protocol == Protocol::IP || descriptor->protocol == Protocol::UDP) &&
                Network::GetRoomIPv4Address();
            if (!pending_room_socket) {
                return error;
            }
        }
        break;
    case OptName::KEEPALIVE:
        ASSERT(value == 0 || value == 1);
        return Translate(socket->SetKeepAlive(value != 0));
    case OptName::BROADCAST:
        ASSERT(value == 0 || value == 1);
        descriptor->broadcast = value != 0;
        if (const auto error = Translate(socket->SetBroadcast(descriptor->broadcast));
            error != Errno::SUCCESS) {
            return error;
        }
        break;
    case OptName::SNDBUF:
        return Translate(socket->SetSndBuf(value));
    case OptName::RCVBUF:
        return Translate(socket->SetRcvBuf(value));
    case OptName::SNDTIMEO:
    case OptName::RCVTIMEO: {
        if (optval.size() < 2 * sizeof(s64)) {
            return Errno::INVAL;
        }
        const s64 seconds = GetValue<s64>(optval);
        const s64 microseconds = GetValue<s64>(optval.subspan(sizeof(s64)));
        if (seconds < 0 || microseconds < 0 || microseconds >= 1'000'000) {
            return Errno::DOM;
        }
        constexpr s64 max_timeout_ms = (std::numeric_limits<u32>::max)();
        const u32 timeout_ms = static_cast<u32>(
            seconds >= max_timeout_ms / 1000
                ? max_timeout_ms
                : (std::min)(max_timeout_ms, seconds * 1000 + (microseconds + 999) / 1000));
        const bool receive = optname == OptName::RCVTIMEO;
        const Errno result =
            Translate(receive ? socket->SetRcvTimeo(timeout_ms) : socket->SetSndTimeo(timeout_ms));
        if (result == Errno::SUCCESS) {
            std::scoped_lock lock{file_descriptors_mutex};
            for (std::optional<FileDescriptor>& entry : file_descriptors) {
                if (entry && entry->socket == descriptor->socket) {
                    (receive ? entry->receive_timeout : entry->send_timeout) = timeout_ms;
                }
            }
        }
        return result;
    }
    case OptName::NOSIGPIPE:
        LOG_WARNING(Service, "(STUBBED) setting NOSIGPIPE to {}", value);
        return Errno::SUCCESS;
    default:
        UNIMPLEMENTED_MSG("Unimplemented optname={}", optname);
        return Errno::SUCCESS;
    }

    std::scoped_lock lock{file_descriptors_mutex};
    for (auto& entry : file_descriptors) {
        if (entry && entry->socket.get() == socket) {
            entry->reuse_addr = descriptor->reuse_addr;
            entry->reuse_port = descriptor->reuse_port;
            entry->broadcast = descriptor->broadcast;
        }
    }
    return Errno::SUCCESS;
}

Errno BSD_USA::ShutdownImpl(s32 fd, s32 how) {
    const auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return Errno::BADF;
    }
    const Network::ShutdownHow host_how = Translate(static_cast<ShutdownHow>(how));
    return Translate(descriptor->socket->Shutdown(host_how));
}

std::pair<s32, Errno> BSD_USA::RecvImpl(s32 fd, u32 flags, std::vector<u8>& message) {
    const auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return {-1, Errno::BADF};
    }

    return Translate(descriptor->socket->Recv(flags, message));
}

std::pair<s32, Errno> BSD_USA::RecvFromImpl(s32 fd, u32 flags, std::vector<u8>& message,
                                        std::vector<u8>& addr) {
    const auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return {-1, Errno::BADF};
    }

    Network::SockAddrIn addr_in{};
    Network::SockAddrIn* p_addr_in = nullptr;
    if (descriptor->is_connection_based) {
        addr.clear();
    } else {
        p_addr_in = &addr_in;
    }

    const auto [ret, bsd_errno] =
        Translate(descriptor->socket->RecvFrom(flags, message, p_addr_in));

    if (p_addr_in) {
        if (ret < 0) {
            addr.clear();
        } else {
            PutSockAddr(addr, Translate(addr_in));
        }
    }

    return {ret, bsd_errno};
}

std::pair<s32, Errno> BSD_USA::SendImpl(s32 fd, u32 flags, std::span<const u8> message) {
    const auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return {-1, Errno::BADF};
    }
    return Translate(descriptor->socket->Send(message, flags));
}

std::pair<s32, Errno> BSD_USA::SendToImpl(s32 fd, u32 flags, std::span<const u8> message,
                                      std::span<const u8> addr) {
    const auto descriptor = CopyDescriptor(fd);
    if (!descriptor) {
        return {-1, Errno::BADF};
    }

    Network::SockAddrIn addr_in;
    Network::SockAddrIn* p_addr_in = nullptr;
    if (!addr.empty()) {
        ASSERT(addr.size() >= 16);
        auto guest_addr_in = GetValue<SockAddrIn>(addr);
        addr_in = Translate(guest_addr_in);
        p_addr_in = &addr_in;
    }

    return Translate(descriptor->socket->SendTo(flags, message, p_addr_in));
}

std::optional<std::pair<s32, Errno>> BSD_USA::RecvMMsgImpl(HLERequestContext& ctx, s32 fd, u32 vlen,
                                                           u32 flags, s64 timeout_seconds,
                                                           s64 timeout_nanoseconds,
                                                           std::vector<u8>& messages) {
    std::optional<SelectRequest> retried = select_notifier->Take(ctx);
    if (vlen == 0) {
        return std::pair<s32, Errno>{0, Errno::SUCCESS};
    }
    if (timeout_seconds < 0 || timeout_nanoseconds < 0 || timeout_nanoseconds > 999'999'999) {
        return std::pair<s32, Errno>{-1, Errno::INVAL};
    }

    u32 received = retried ? retried->messages_done : 0;
    std::vector<u8> reply = retried ? std::move(retried->reply) : std::vector<u8>{};
    const auto finish = [&received, &reply, &messages](Errno bsd_errno) -> std::pair<s32, Errno> {
        if (received == 0) {
            return {-1, bsd_errno};
        }
        messages = std::move(reply);
        return {static_cast<s32>(received), Errno::SUCCESS};
    };

    u64 generation = 0;
    const auto descriptor = CopyFileDescriptor(fd, &generation);
    if (!descriptor || !descriptor->socket ||
        (retried && generation != retried->file_descriptor_generation)) {
        return finish(Errno::BADF);
    }

    using Network::FLAG_MSG_DONTWAIT;
    using Network::FLAG_MSG_PEEK;
    if ((flags & ~(FLAG_MSG_PEEK | FLAG_MSG_DONTWAIT | FLAG_MSG_WAITFORONE)) != 0) {
        LOG_WARNING(Service, "RecvMMsg flags={:#x} are not supported, fd={}", flags, fd);
        return finish(Errno::OPNOTSUPP);
    }

    struct Message {
        SerializedMessage fields;
        std::vector<std::span<u8>> iovs;
        size_t capacity = 0;
    };
    MessageParser parser{messages};
    if (!parser.Take(1)) {
        return finish(Errno::INVAL);
    }
    std::vector<Message> parsed;
    for (u32 index = 0; index < vlen; ++index) {
        Message& message = parsed.emplace_back();
        const auto fields = parser.TakeMessage(message.iovs);
        if (!fields) {
            return finish(Errno::INVAL);
        }
        message.fields = *fields;
        for (const std::span<u8> iov : message.iovs) {
            message.capacity += iov.size();
        }
    }

    if (reply.empty()) {
        reply.reserve(messages.size());
        reply.push_back(messages.front());
    }
    const auto append = [&reply](const void* bytes, size_t size) {
        const u8* const begin = static_cast<const u8*>(bytes);
        reply.insert(reply.end(), begin, begin + size);
    };

    const int receive_flags = static_cast<int>((flags & FLAG_MSG_PEEK) | FLAG_MSG_DONTWAIT);
    const bool blocking = IsBlocking(fd, *descriptor);
    std::vector<u8> scattered;
    const std::pair<s32, Errno> result = [&]() -> std::pair<s32, Errno> {
        for (; received < vlen; ++received) {
            const Message& message = parsed[received];
            std::span<u8> data;
            if (message.iovs.size() == 1) {
                data = message.iovs.front();
            } else {
                scattered.resize(message.capacity);
                data = scattered;
            }

            Network::SockAddrIn source{};
            u32 msg_flags = 0;
            const auto [ret, recv_errno] = Translate(descriptor->socket->RecvMsg(
                receive_flags, data, descriptor->is_connection_based ? nullptr : &source,
                msg_flags));
            if (ret < 0) {
                return {-1, recv_errno};
            }

            if (message.iovs.size() > 1) {
                size_t copied = 0;
                for (const std::span<u8> iov : message.iovs) {
                    if (copied == static_cast<size_t>(ret)) {
                        break;
                    }
                    const size_t count = (std::min)(iov.size(), static_cast<size_t>(ret) - copied);
                    std::memcpy(iov.data(), scattered.data() + copied, count);
                    copied += count;
                }
            }

            SockAddrIn guest_source{};
            u32 name_size = 0;
            if (!descriptor->is_connection_based) {
                guest_source = Translate(source);
                name_size = static_cast<u32>(
                    (std::min)(message.fields.name.size(), static_cast<size_t>(guest_source.len)));
            }
            append(&name_size, sizeof(name_size));
            append(&guest_source, name_size);

            const u32 iov_count = static_cast<u32>(message.iovs.size());
            append(&iov_count, sizeof(iov_count));
            for (const std::span<u8> iov : message.iovs) {
                const u64 iov_size = iov.size();
                append(&iov_size, sizeof(iov_size));
                append(iov.data(), iov.size());
            }

            const std::array<u32, 3> trailer{0, msg_flags, static_cast<u32>(ret)};
            append(trailer.data(), sizeof(trailer));
        }
        return {static_cast<s32>(received), Errno::SUCCESS};
    }();
    if (result.second != Errno::AGAIN) {
        return finish(result.second);
    }

    const bool timed = timeout_seconds != 0 || timeout_nanoseconds != 0;
    const bool socket_waits = blocking && (flags & FLAG_MSG_DONTWAIT) == 0;
    const bool may_wait =
        received == 0 ? timed || socket_waits : socket_waits && (flags & FLAG_MSG_WAITFORONE) == 0;
    if (!may_wait) {
        return finish(Errno::AGAIN);
    }
    SelectClock::time_point deadline;
    if (retried && retried->messages_done == received) {
        deadline = retried->deadline;
    } else if (received == 0 && timed) {
        const auto now = SelectClock::now();
        const auto max_seconds =
            std::chrono::duration_cast<std::chrono::seconds>(SelectClock::time_point::max() - now)
                                     .count() -
                                 1;
        deadline = timeout_seconds >= max_seconds
                       ? SelectClock::time_point::max()
                       : now + std::chrono::duration_cast<SelectClock::duration>(
                                   std::chrono::seconds{timeout_seconds} +
                                   std::chrono::nanoseconds{timeout_nanoseconds});
    } else {
        deadline = TimeoutDeadline(descriptor->receive_timeout);
    }
    if (SelectClock::now() >= deadline) {
        if (received == 0 && timed) {
            return std::pair<s32, Errno>{0, Errno::SUCCESS};
        }
        return finish(Errno::AGAIN);
    }
    SelectRequest request{
        .deadline = deadline,
        .messages_done = received,
        .reply = std::move(reply),
    };
    if (!DeferSocketWait(ctx, fd, *descriptor, generation, false, request)) {
        reply = std::move(request.reply);
        return finish(Errno::INTR);
    }
    return std::nullopt;
}

std::optional<std::pair<s32, Errno>> BSD_USA::SendMMsgImpl(HLERequestContext& ctx, s32 fd, u32 vlen,
                                                           u32 flags, std::vector<u8>& messages) {
    const std::optional<SelectRequest> retried = select_notifier->Take(ctx);
    if (vlen == 0) {
        return std::pair<s32, Errno>{0, Errno::SUCCESS};
    }
    const u32 done = retried ? retried->messages_done : 0;
    size_t offset = retried ? retried->message_offset : 0;

    u64 generation = 0;
    const auto descriptor = CopyFileDescriptor(fd, &generation);
    const bool closed = !descriptor || !descriptor->socket ||
                        (retried && generation != retried->file_descriptor_generation);
    if (closed && done == 0) {
        return std::pair<s32, Errno>{-1, Errno::BADF};
    }

    using Network::FLAG_MSG_DONTWAIT;
    if ((flags & ~(FLAG_MSG_DONTWAIT | FLAG_MSG_NOSIGNAL)) != 0) {
        LOG_WARNING(Service, "SendMMsg flags={:#x} are not supported, fd={}", flags, fd);
        return std::pair<s32, Errno>{-1, Errno::OPNOTSUPP};
    }

    u32 sent = 0;
    const auto fail = [&sent](Errno bsd_errno) -> std::pair<s32, Errno> {
        if (sent > 0) {
            return {static_cast<s32>(sent), Errno::SUCCESS};
        }
        return {-1, bsd_errno};
    };

    MessageParser parser{messages};
    if (!parser.Take(1)) {
        return fail(Errno::INVAL);
    }
    std::vector<std::span<u8>> iovs;
    for (; sent < done; ++sent) {
        const auto fields = parser.TakeMessage(iovs);
        if (!fields) {
            return fail(Errno::INVAL);
        }
        size_t size = 0;
        for (const std::span<u8> iov : iovs) {
            size += iov.size();
        }
        PutValue(fields->msg_len, static_cast<u32>(size));
    }
    if (closed) {
        return fail(Errno::BADF);
    }

    const auto check = [](const SerializedMessage& message) {
        if (!message.control.empty()) {
            return Errno::OPNOTSUPP;
        }
        if (message.name.empty()) {
            return Errno::SUCCESS;
        }
        if (message.name.size() < 16 || message.name.size() > sizeof(SockAddrIn)) {
            return Errno::INVAL;
        }
        if (static_cast<Domain>(GetValue<SockAddrIn>(message.name).family) != Domain::INET) {
            return Errno::AFNOSUPPORT;
        }
        return Errno::SUCCESS;
    };

    const bool blocking = IsBlocking(fd, *descriptor);
    std::vector<u8> gathered;
    std::span<u8> msg_len;
    const std::pair<s32, Errno> result = [&]() -> std::pair<s32, Errno> {
        for (; sent < vlen; ++sent, offset = 0) {
            const auto fields = parser.TakeMessage(iovs);
            if (!fields) {
                return {-1, Errno::INVAL};
            }
            if (const Errno check_errno = check(*fields); check_errno != Errno::SUCCESS) {
                if (check_errno == Errno::OPNOTSUPP) {
                    LOG_WARNING(Service, "SendMMsg control data is not supported, fd={} size={}",
                                fd, fields->control.size());
                }
                return {-1, check_errno};
            }
            msg_len = fields->msg_len;

            std::span<const u8> data;
            if (iovs.size() == 1) {
                data = iovs.front();
            } else {
                gathered.clear();
                for (const std::span<u8> iov : iovs) {
                    gathered.insert(gathered.end(), iov.begin(), iov.end());
                }
                data = gathered;
            }
            offset = (std::min)(offset, data.size());
            const std::span<const u8> rest = data.subspan(offset);
            const auto [ret, send_errno] = [&] {
                if (fields->name.empty()) {
                    return Translate(descriptor->socket->Send(rest, FLAG_MSG_DONTWAIT));
                }
                const Network::SockAddrIn addr_in = Translate(GetValue<SockAddrIn>(fields->name));
                return Translate(descriptor->socket->SendTo(FLAG_MSG_DONTWAIT, rest, &addr_in));
            }();
            if (ret < 0) {
                return {-1, send_errno};
            }
            offset += static_cast<size_t>(ret);
            PutValue(msg_len, static_cast<u32>(offset));
            if (offset < data.size()) {
                if (ret > 0 && descriptor->is_connection_based) {
                    return {-1, Errno::AGAIN};
                }
                ++sent;
                return {static_cast<s32>(sent), Errno::SUCCESS};
            }
        }
        return {static_cast<s32>(sent), Errno::SUCCESS};
    }();
    if (result.second != Errno::AGAIN) {
        return result.second == Errno::SUCCESS ? result : fail(result.second);
    }

    const auto end_wait = [&](Errno bsd_errno) -> std::pair<s32, Errno> {
        if (offset > 0) {
            PutValue(msg_len, static_cast<u32>(offset));
            ++sent;
        }
        return fail(bsd_errno);
    };
    if (!blocking || (flags & FLAG_MSG_DONTWAIT) != 0) {
        return end_wait(Errno::AGAIN);
    }
    const SelectClock::time_point deadline =
        retried && retried->messages_done == sent && retried->message_offset == offset
            ? retried->deadline
            : TimeoutDeadline(descriptor->send_timeout);
    if (SelectClock::now() >= deadline) {
        return end_wait(Errno::AGAIN);
    }
    SelectRequest request{
        .deadline = deadline,
        .messages_done = sent,
        .message_offset = offset,
    };
    if (!DeferSocketWait(ctx, fd, *descriptor, generation, true, request)) {
        return end_wait(Errno::INTR);
    }
    return std::nullopt;
}

template <typename Operation>
std::optional<std::pair<s32, Errno>> BSD_USA::EventFdIoImpl(HLERequestContext& ctx, s32 fd,
                                                            const FileDescriptor& descriptor,
                                                            u64 generation, Operation operation) {
    u64 blocked_version = 0;
    const std::pair<s32, Errno> result = operation(blocked_version);
    if (result.second == Errno::SUCCESS) {
        select_notifier->NotifyChange();
        return result;
    }
    if (result.second != Errno::AGAIN || descriptor.event_fd->IsNonBlocking()) {
        return result;
    }
    SelectRequest request{
        .file_descriptor_generation = generation,
    };
    SelectWait wait{
        .entries = {SelectWait::Entry{
            .fd = fd,
            .socket = descriptor.socket,
            .event_fd = descriptor.event_fd,
            .event_fd_version = blocked_version,
            .generation = generation,
        }},
    };
    if (!select_notifier->Defer(ctx, request, wait)) {
        return std::pair<s32, Errno>{-1, Errno::INTR};
    }
    ctx.SetIsDeferred();
    return std::nullopt;
}

std::optional<std::pair<s32, Errno>> BSD_USA::ReadImpl(HLERequestContext& ctx, s32 fd,
                                                       std::vector<u8>& message) {
    const std::optional<SelectRequest> retried = select_notifier->Take(ctx);
    u64 generation = 0;
    const auto descriptor = CopyFileDescriptor(fd, &generation);
    if (!descriptor || (retried && generation != retried->file_descriptor_generation)) {
        return std::pair<s32, Errno>{-1, Errno::BADF};
    }
    if (descriptor->event_fd) {
        return EventFdIoImpl(ctx, fd, *descriptor, generation, [&](u64& blocked_version) {
            return descriptor->event_fd->Read(message, blocked_version);
        });
    }
    const bool blocking = IsBlocking(fd, *descriptor);
    const std::pair<s32, Errno> result =
        Translate(descriptor->socket->Recv(Network::FLAG_MSG_DONTWAIT, message));
    if (!blocking || result.second != Errno::AGAIN) {
        return result;
    }
    SelectRequest request{
        .deadline = retried ? retried->deadline : TimeoutDeadline(descriptor->receive_timeout),
    };
    if (SelectClock::now() >= request.deadline) {
        return result;
    }
    if (!DeferSocketWait(ctx, fd, *descriptor, generation, false, request)) {
        return std::pair<s32, Errno>{-1, Errno::INTR};
    }
    return std::nullopt;
}

std::optional<std::pair<s32, Errno>> BSD_USA::WriteImpl(HLERequestContext& ctx, s32 fd,
                                                        std::span<const u8> message) {
    const std::optional<SelectRequest> retried = select_notifier->Take(ctx);
    u64 generation = 0;
    const auto descriptor = CopyFileDescriptor(fd, &generation);
    if (!descriptor || (retried && generation != retried->file_descriptor_generation)) {
        return std::pair<s32, Errno>{-1, Errno::BADF};
    }
    if (descriptor->event_fd) {
        return EventFdIoImpl(ctx, fd, *descriptor, generation, [&](u64& blocked_version) {
            return descriptor->event_fd->Write(message, blocked_version);
        });
    }
    return Translate(descriptor->socket->Send(message, 0));
}

std::pair<s32, Errno> BSD_USA::EventFdImpl(u64 initval, u32 flags) {
    if (initval > EventFdState::MAX_COUNTER) {
        return {-1, Errno::INVAL};
    }
    constexpr u32 known_flags = EventFdState::FLAG_SEMAPHORE | EventFdState::FLAG_NONBLOCK;
    if ((flags & ~known_flags) != 0) {
        LOG_WARNING(Service, "Ignoring unknown eventfd flags={:#x}", flags & ~known_flags);
    }

    auto state = std::make_shared<EventFdState>();
    state->counter = initval;
    state->semaphore = (flags & EventFdState::FLAG_SEMAPHORE) != 0;
    if ((flags & EventFdState::FLAG_NONBLOCK) != 0) {
        state->status_flags.store(static_cast<s32>(Network::FLAG_O_NONBLOCK),
                                  std::memory_order_relaxed);
    }

    std::scoped_lock lock{file_descriptors_mutex};
    const s32 fd = FindFreeFileDescriptorHandle();
    if (fd < 0) {
        LOG_ERROR(Service, "No more file descriptors available");
        return {-1, Errno::MFILE};
    }
    file_descriptors[fd] = FileDescriptor{
        .event_fd = std::move(state),
    };

    LOG_INFO(Service, "New eventfd fd={}", fd);
    return {fd, Errno::SUCCESS};
}

Errno BSD_USA::CloseImpl(s32 fd) {
    FileDescriptor descriptor;
    bool event_fd_shared = false;
    {
        std::scoped_lock lock{file_descriptors_mutex};
        if (!IsFileDescriptorValid(fd)) {
            return Errno::BADF;
        }
        descriptor = std::move(*file_descriptors[fd]);
        file_descriptors[fd].reset();
        ++file_descriptor_generations[fd];
        if (descriptor.event_fd) {
            descriptor.event_fd->DescriptorClosed();
        }
        for (std::optional<FileDescriptor>& other : file_descriptors) {
            if (!other) {
                continue;
            }
            if (descriptor.event_fd) {
                event_fd_shared |= other->event_fd == descriptor.event_fd;
            } else if (descriptor.socket && other->socket == descriptor.socket) {
                other->socket_closed = true;
            }
        }
    }

    if (descriptor.event_fd) {
        LOG_INFO(Service, "Close eventfd fd={}", fd);
        select_notifier->NotifyChange();
        if (!event_fd_shared) {
            descriptor.event_fd->Close();
        }
        return Errno::SUCCESS;
    }
    if (!descriptor.socket) {
        LOG_WARNING(Service, "Close fd={}, which had no socket", fd);
        return Errno::SUCCESS;
    }

    LOG_INFO(Service, "Close socket fd={}", fd);
    select_notifier->NotifyChange(descriptor.socket.get());
    if (descriptor.socket_closed) {
        return Errno::SUCCESS;
    }
    return Translate(descriptor.socket->Close());
}

std::variant<s32, Errno> BSD_USA::DuplicateSocketImpl(s32 fd) {
    std::scoped_lock lock{file_descriptors_mutex};
    const FileDescriptor* const descriptor = FindOpenDescriptor(fd);
    if (descriptor == nullptr) {
        return Errno::BADF;
    }

    const s32 new_fd = FindFreeFileDescriptorHandle();
    if (new_fd < 0) {
        LOG_ERROR(Service, "No more file descriptors available");
        return Errno::MFILE;
    }

    file_descriptors[new_fd] = *descriptor;
    return new_fd;
}

std::optional<std::shared_ptr<Network::SocketBase>> BSD_USA::GetSocket(s32 fd) {
    if (auto descriptor = CopyDescriptor(fd)) {
        return std::move(descriptor->socket);
    }
    return std::nullopt;
}

const BSD_USA::FileDescriptor* BSD_USA::FindOpenDescriptor(s32 fd) noexcept {
    if (fd < 0 || fd >= static_cast<s32>(MAX_FD) || !file_descriptors[fd]) {
        return nullptr;
    }
    const FileDescriptor& descriptor = *file_descriptors[fd];
    const bool open = descriptor.event_fd || (descriptor.socket && !descriptor.socket_closed);
    return open ? &descriptor : nullptr;
}

std::optional<BSD_USA::FileDescriptor> BSD_USA::CopyFileDescriptor(s32 fd, u64* generation) {
    std::scoped_lock lock{file_descriptors_mutex};
    if (!IsFileDescriptorValid(fd)) {
        return std::nullopt;
    }
    const FileDescriptor* const descriptor = FindOpenDescriptor(fd);
    if (descriptor == nullptr) {
        LOG_WARNING(Service, "File descriptor handle={} is not open", fd);
        return std::nullopt;
    }
    if (generation != nullptr) {
        *generation = file_descriptor_generations[fd];
    }
    return *descriptor;
}

std::optional<BSD_USA::FileDescriptor> BSD_USA::CopyDescriptor(s32 fd) {
    auto descriptor = CopyFileDescriptor(fd);
    if (descriptor && !descriptor->socket) {
        LOG_ERROR(Service, "File descriptor handle={} is an eventfd, not a socket", fd);
        return std::nullopt;
    }
    return descriptor;
}

s32 BSD_USA::FindFreeFileDescriptorHandle() noexcept {
    for (s32 fd = 0; fd < static_cast<s32>(file_descriptors.size()); ++fd) {
        if (!file_descriptors[fd]) {
            return fd;
        }
    }
    return -1;
}

bool BSD_USA::IsBlocking(s32 fd, const FileDescriptor& descriptor) {
    std::scoped_lock lock{file_descriptors_mutex};
    const auto& entry = file_descriptors[fd];
    const s32 current_flags =
        entry && entry->socket == descriptor.socket ? entry->flags : descriptor.flags;
    return (current_flags & Network::FLAG_O_NONBLOCK) == 0;
}

bool BSD_USA::IsFileDescriptorValid(s32 fd) const noexcept {
    if (fd >= static_cast<s32>(MAX_FD) || fd < 0) {
        LOG_ERROR(Service, "Invalid file descriptor handle={}", fd);
        return false;
    }
    if (!file_descriptors[fd]) {
        LOG_ERROR(Service, "File descriptor handle={} is not allocated", fd);
        return false;
    }
    return true;
}

void BSD_USA::BuildErrnoResponse(HLERequestContext& ctx, Errno bsd_errno) const noexcept {
    IPC::ResponseBuilder rb{ctx, 4};

    rb.Push(ResultSuccess);
    rb.Push<s32>(bsd_errno == Errno::SUCCESS ? 0 : -1);
    rb.PushEnum(bsd_errno);
}

bool BSD_USA::OnProxyPacketReceived(const Network::ProxyPacket& packet) {
    std::array<std::shared_ptr<Network::SocketBase>, MAX_FD> sockets{};
    size_t num_sockets = 0;
    {
        std::scoped_lock lock{file_descriptors_mutex};
        for (const auto& descriptor : file_descriptors) {
            if (!descriptor.has_value() || !descriptor->socket) {
                continue;
            }
            const auto sockets_end = sockets.begin() + num_sockets;
            if (std::find(sockets.begin(), sockets_end, descriptor->socket) == sockets_end &&
                descriptor->socket->AcceptsProxyPacket(packet)) {
                sockets[num_sockets++] = descriptor->socket;
            }
        }
    }
    if (num_sockets == 0) {
        return false;
    }

    auto data = Common::Compression::TryDecompressDataZSTD(packet.data, MAX_ROOM_PACKET_SIZE);
    if (!data) {
        LOG_WARNING(Service, "Dropped a room packet with an invalid or oversized payload");
        return false;
    }
    const Network::ProxyPacket decompressed{
        .local_endpoint = packet.local_endpoint,
        .remote_endpoint = packet.remote_endpoint,
        .protocol = packet.protocol,
        .broadcast = packet.broadcast,
        .data = std::move(*data),
    };
    for (size_t i = 0; i < num_sockets; ++i) {
        sockets[i]->HandleProxyPacket(decompressed);
    }
    return true;
}

BSD_USA::BSD_USA(Core::System& system_, const char* name, bool is_user_,
                 std::shared_ptr<SelectNotifier> select_notifier_)
    : ServiceFramework{system_, name}, select_notifier{std::move(select_notifier_)},
      is_user{is_user_} {
    // clang-format off
    static const HandlerBinding functions[] = {
        {0, &BSD_USA::RegisterClient},
        {1, &BSD_USA::StartMonitoring},
        {2, &BSD_USA::Socket},
        {3, &BSD_USA::SocketExempt},
        {4, &BSD_USA::StubReplyZeroed},
        {5, &BSD_USA::Select},
        {6, &BSD_USA::Poll},
        {7, &BSD_USA::StubReplyZeroed},
        {8, &BSD_USA::Recv},
        {9, &BSD_USA::RecvFrom},
        {10, &BSD_USA::Send},
        {11, &BSD_USA::SendTo},
        {12, &BSD_USA::Accept},
        {13, &BSD_USA::Bind},
        {14, &BSD_USA::Connect},
        {15, &BSD_USA::GetPeerName},
        {16, &BSD_USA::GetSockName},
        {17, &BSD_USA::GetSockOpt},
        {18, &BSD_USA::Listen},
        {19, &BSD_USA::StubReplyZeroed},
        {20, &BSD_USA::Fcntl},
        {21, &BSD_USA::SetSockOpt},
        {22, &BSD_USA::Shutdown},
        {23, &BSD_USA::StubReplyZeroed},
        {24, &BSD_USA::Write},
        {25, &BSD_USA::Read},
        {26, &BSD_USA::Close},
        {27, &BSD_USA::DuplicateSocket},
        {28, &BSD_USA::StubReplyZeroed},
        {29, &BSD_USA::RecvMMsg},
        {30, &BSD_USA::SendMMsg},
        {31, &BSD_USA::EventFd},
        {32, &BSD_USA::StubReplyZeroed},
        {33, &BSD_USA::StubReplyZeroed},
        {34, &BSD_USA::StubReplyZeroed},
        {35, &BSD_USA::StubReplyZeroed},
        {36, &BSD_USA::RegisterClient},
        {37, &BSD_USA::StubReplyZeroed},
        {38, &BSD_USA::StubReplyZeroed},
        {39, &BSD_USA::StubReplyZeroed},
        {40, &BSD_USA::StubReplyZeroed},
        {41, &BSD_USA::StubReplyEvent},
        {42, &BSD_USA::StubReplyZeroed},
        {43, &BSD_USA::StubReplyZeroed},
        {200, &BSD_USA::StubReplyZeroed},
        {201, &BSD_USA::StubReplyZeroed},
        {44, &BSD_USA::StubReplyZeroed},
    };
    // clang-format on

    RegisterHandlers(Xspe::nn::socket::sf::IClient, functions);

    std::scoped_lock lock{proxy_binding_mutex};
    if (proxy_binding_count++ != 0) {
        return;
    }
    if (auto room_member = Network::GetRoomMember().lock()) {
        proxy_packet_received = room_member->BindOnProxyPacketReceived(
            [notifier = select_notifier.get()](const Network::ProxyPacket& packet) {
                if (OnProxyPacketReceived(packet)) {
                    notifier->NotifyChange();
                }
            });
    } else {
        LOG_ERROR(Service, "Network isn't initialized");
    }
}

BSD_USA::~BSD_USA() {
    std::scoped_lock lock{proxy_binding_mutex};
    if (--proxy_binding_count != 0) {
        return;
    }
    if (auto room_member = Network::GetRoomMember().lock()) {
        room_member->Unbind(proxy_packet_received);
    }
    proxy_packet_received.reset();
}

std::unique_lock<std::mutex> BSD_USA::LockService() noexcept {
    return {};
}

BSDCFG::~BSDCFG() = default;

BSD_NU::~BSD_NU() = default;

}

namespace Service::Sockets {

#include "core/hle/results/sockets_cpp.inc"

enum class ServerEnvironmentType : u8 {
    Dd,
    Lp,
    Sd,
    Sp,
    Dp,
};

struct EnvironmentIdentifier {
    std::array<u8, 8> identifier;
};
XSPE_LAYOUT(EnvironmentIdentifier, Service::Xspe::nn::nsd::EnvironmentIdentifier);

static std::string ResolveImpl(const std::string& fqdn_in) {
    LOG_WARNING(Service, "(STUBBED) called, fqdn_in={}", fqdn_in);
    return fqdn_in;
}

static Result ResolveCommon(const std::string& fqdn_in, std::array<char, 0x100>& fqdn_out) {
    const auto res = ResolveImpl(fqdn_in);
    if (res.size() >= fqdn_out.size()) {
        return ResultOverflow;
    }
    std::memcpy(fqdn_out.data(), res.c_str(), res.size() + 1);
    return ResultSuccess;
}

void NSD::SetChangeEnvironmentIdentifierDisabled(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const bool disabled = rp.Pop<bool>();

    LOG_WARNING(Service, "(STUBBED) called, disabled={}", disabled);

    IPC::ResponseBuilder rb{ctx, 2};
    rb.Push(ResultSuccess);
}

void NSD::Resolve(HLERequestContext& ctx) {
    const std::string fqdn_in = Common::StringFromBuffer(ctx.ReadBuffer(0));

    std::array<char, 0x100> fqdn_out{};
    const Result res = ResolveCommon(fqdn_in, fqdn_out);

    ctx.WriteBuffer(fqdn_out);
    IPC::ResponseBuilder rb{ctx, 2};
    rb.Push(res);
}

void NSD::ResolveEx(HLERequestContext& ctx) {
    const std::string fqdn_in = Common::StringFromBuffer(ctx.ReadBuffer(0));

    std::array<char, 0x100> fqdn_out;
    const Result res = ResolveCommon(fqdn_in, fqdn_out);

    if (res.IsError()) {
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(res);
        return;
    }

    ctx.WriteBuffer(fqdn_out);
    IPC::ResponseBuilder rb{ctx, 3};
    rb.Push(ResultSuccess);
    rb.Push(ResultSuccess);
}

void NSD::GetEnvironmentIdentifier(HLERequestContext& ctx) {
    constexpr EnvironmentIdentifier lp1 = {
        .identifier = {'l', 'p', '1', '\0', '\0', '\0', '\0', '\0'}};
    ctx.WriteBuffer(lp1);

    IPC::ResponseBuilder rb{ctx, 2};
    rb.Push(ResultSuccess);
}

void NSD::GetApplicationServerEnvironmentType(HLERequestContext& ctx) {
    IPC::ResponseBuilder rb{ctx, 3};
    rb.Push(ResultSuccess);
    rb.Push(static_cast<u32>(ServerEnvironmentType::Lp));
}

NSD::~NSD() = default;

}

namespace Service::Sockets {

SFDNSRES::~SFDNSRES() = default;

enum class NetDbError : s32 {
    Internal = -1,
    Success = 0,
    HostNotFound = 1,
    TryAgain = 2,
    NoRecovery = 3,
    NoData = 4,
};

static const constexpr std::array blockedDomains = {
    "srv.nintendo.net",
    "nintendo.es",
    "nintendowifi.net",
    "nintendo-europe.com",
    "nintendo.com.hk",
    "nintendo.com.au",
    "nintendo.co.kr",
    "nintendo.co.uk",
    "nintendo.co.jp",
    "nintendo.co.nz",
    "nintendo.co.za",
    "nintendo.com",
    "nintendo.jp",
    "nintendo.tw",
    "nintendo.at",
    "nintendo.be",
    "nintendo.dk",
    "nintendo.de",
    "nintendo.fi",
    "nintendo.fr",
    "nintendo.gr",
    "nintendo.hu",
    "nintendo.it",
    "nintendo.nl",
    "nintendo.no",
    "nintendo.pt",
    "nintendo.ru",
    "nintendo.ch",
    "nintendo.se",
    "nintendoswitch.com.cn",
    "nintendoswitch.com",
    "sun.hac.lp1.d4c.nintendo.net",
    "phoenix-api.wbagora.com",
    "battle.net",
    "microsoft.com",
    "mojang.com",
    "xboxlive.com",
    "api.epicgames.dev",
    "minecraftservices.com",
    "508223012e5a5ff19f30a391b2bdadc0.my.2k.com",
};

static bool IsBlockedHost(const std::string& host) {
    return std::any_of(
        blockedDomains.begin(), blockedDomains.end(),
        [&host](const std::string& domain) { return host.find(domain) != std::string::npos; });
}

static NetDbError GetAddrInfoErrorToNetDbError(GetAddrInfoError result) {
    switch (result) {
    case GetAddrInfoError::SUCCESS:
        return NetDbError::Success;
    case GetAddrInfoError::AGAIN:
        return NetDbError::TryAgain;
    case GetAddrInfoError::NODATA:
        return NetDbError::HostNotFound;
    case GetAddrInfoError::SERVICE:
        return NetDbError::Success;
    default:
        return NetDbError::HostNotFound;
    }
}

static Errno GetAddrInfoErrorToErrno(GetAddrInfoError result) {
    switch (result) {
    case GetAddrInfoError::SUCCESS:
        return Errno::SUCCESS;
    case GetAddrInfoError::AGAIN:
        return Errno::SUCCESS;
    case GetAddrInfoError::NODATA:
        return Errno::SUCCESS;
    case GetAddrInfoError::SERVICE:
        return Errno::INVAL;
    default:
        return Errno::SUCCESS;
    }
}

template <typename T>
static void Append(std::vector<u8>& vec, T t) {
    const size_t offset = vec.size();
    vec.resize(offset + sizeof(T));
    std::memcpy(vec.data() + offset, &t, sizeof(T));
}

static void AppendNulTerminated(std::vector<u8>& vec, std::string_view str) {
    const size_t offset = vec.size();
    vec.resize(offset + str.size() + 1);
    std::memmove(vec.data() + offset, str.data(), str.size());
}

static std::vector<u8> SerializeAddrInfoAsHostEnt(const std::vector<Network::AddrInfo>& vec,
                                                  std::string_view host) {

    std::vector<u8> data;
    AppendNulTerminated(data, host);

    Append<u32_be>(data, 0);
    Append<u16_be>(data, static_cast<u16>(Domain::INET));
    Append<u16_be>(data, sizeof(Network::IPv4Address));
    size_t count = vec.size();
    ASSERT(count <= UINT32_MAX);
    Append<u32_be>(data, static_cast<uint32_t>(count));
    for (const Network::AddrInfo& addrinfo : vec) {
        Append<u32_le>(data, Network::IPv4AddressToInteger(addrinfo.addr.ip));

        LOG_INFO(Service, "Resolved host '{}' to IPv4 address {}", host,
                 Network::IPv4AddressToString(addrinfo.addr.ip));
    }
    return data;
}

static std::pair<u32, GetAddrInfoError> GetHostByNameRequestImpl(HLERequestContext& ctx) {
    struct InputParameters {
        u8 use_nsd_resolve;
        u32 cancel_handle;
        u64 process_id;
    };
    static_assert(sizeof(InputParameters) == 0x10);

    IPC::RequestParser rp{ctx};
    const auto parameters = rp.PopRaw<InputParameters>();

    LOG_WARNING(
        Service,
        "called with ignored parameters: use_nsd_resolve={}, cancel_handle={}, process_id={}",
        parameters.use_nsd_resolve, parameters.cancel_handle, parameters.process_id);

    const auto host_buffer = ctx.ReadBuffer(0);
    const std::string host = Common::StringFromBuffer(host_buffer);

    if (IsBlockedHost(host)) {
        LOG_WARNING(Network, "Resolution of hostname {} requested, returning EAI_AGAIN", host);
        return {0, GetAddrInfoError::AGAIN};
    }

    auto res_v = Network::GetAddressInfo(host,  std::nullopt);
    if (auto* res = std::get_if<std::vector<Network::AddrInfo>>(&res_v)) {
        const std::vector<u8> data = SerializeAddrInfoAsHostEnt(*res, host);
        const u32 data_size = u32(data.size());
        ctx.WriteBuffer(data, 0);
        return {data_size, GetAddrInfoError::SUCCESS};
    }
    auto* err = std::get_if<Network::GetAddrInfoError>(&res_v);
    return {0, Translate(*err)};
}

void SFDNSRES::GetHostByNameRequest(HLERequestContext& ctx) {
    auto [data_size, emu_gai_err] = GetHostByNameRequestImpl(ctx);

    struct OutputParameters {
        NetDbError netdb_error;
        Errno bsd_errno;
        u32 data_size;
    };
    static_assert(sizeof(OutputParameters) == 0xc);

    IPC::ResponseBuilder rb{ctx, 5};
    rb.Push(ResultSuccess);
    rb.PushRaw(OutputParameters{
        .netdb_error = GetAddrInfoErrorToNetDbError(emu_gai_err),
        .bsd_errno = GetAddrInfoErrorToErrno(emu_gai_err),
        .data_size = data_size,
    });
}

void SFDNSRES::GetHostByNameRequestWithOptions(HLERequestContext& ctx) {
    auto [data_size, emu_gai_err] = GetHostByNameRequestImpl(ctx);

    struct OutputParameters {
        u32 data_size;
        NetDbError netdb_error;
        Errno bsd_errno;
    };
    static_assert(sizeof(OutputParameters) == 0xc);

    IPC::ResponseBuilder rb{ctx, 5};
    rb.Push(ResultSuccess);
    rb.PushRaw(OutputParameters{
        .data_size = data_size,
        .netdb_error = GetAddrInfoErrorToNetDbError(emu_gai_err),
        .bsd_errno = GetAddrInfoErrorToErrno(emu_gai_err),
    });
}

static std::vector<u8> SerializeAddrInfo(const std::vector<Network::AddrInfo>& vec,
                                         std::string_view host) {
    // Adapted from libnx: https://github.com/switchbrew/libnx/blob/c5a9a909a91657a9818a3b7e18c9b91ff0cbb6e3/nx/source/runtime/resolver.c#L190
    std::vector<u8> data;

    for (const Network::AddrInfo& addrinfo : vec) {
        Append<u32_be>(data, 0xBEEFCAFE);
        Append<u32_be>(data, 0);
        Append<u32_be>(data, static_cast<u32>(Translate(addrinfo.family)));
        Append<u32_be>(data, static_cast<u32>(Translate(addrinfo.socket_type)));
        Append<u32_be>(data, static_cast<u32>(Translate(addrinfo.protocol)));
        Append<u32_be>(data, 16);

        Append<u16_be>(data, static_cast<u16>(Translate(addrinfo.addr.family)));
        Append<u16_le>(data, addrinfo.addr.portno);
        Append<u32_le>(data, Network::IPv4AddressToInteger(addrinfo.addr.ip));
        data.resize(data.size() + 8, 0);

        if (addrinfo.canon_name.has_value()) {
            AppendNulTerminated(data, *addrinfo.canon_name);
        } else {
            data.push_back(0);
        }

        LOG_INFO(Service, "Resolved host '{}' to IPv4 address {}", host,
                 Network::IPv4AddressToString(addrinfo.addr.ip));
    }

    data.resize(data.size() + 4, 0);

    return data;
}

static std::pair<u32, GetAddrInfoError> GetAddrInfoRequestImpl(HLERequestContext& ctx) {
    struct InputParameters {
        u8 use_nsd_resolve;
        u32 cancel_handle;
        u64 process_id;
    };
    static_assert(sizeof(InputParameters) == 0x10);

    IPC::RequestParser rp{ctx};
    const auto parameters = rp.PopRaw<InputParameters>();

    LOG_WARNING(
        Service,
        "called with ignored parameters: use_nsd_resolve={}, cancel_handle={}, process_id={}",
        parameters.use_nsd_resolve, parameters.cancel_handle, parameters.process_id);


    const auto host_buffer = ctx.ReadBuffer(0);
    const std::string host = Common::StringFromBuffer(host_buffer);

    if (IsBlockedHost(host)) {
        LOG_WARNING(Network, "Resolution of hostname {} requested, returning EAI_AGAIN", host);
        return {0, GetAddrInfoError::AGAIN};
    }

    std::optional<std::string> service = std::nullopt;
    if (ctx.CanReadBuffer(1)) {
        const std::span<const u8> service_buffer = ctx.ReadBuffer(1);
        service = Common::StringFromBuffer(service_buffer);
    }


    auto res_v = Network::GetAddressInfo(host, service);
    if (auto* res = std::get_if<std::vector<Network::AddrInfo>>(&res_v)) {
        const std::vector<u8> data = SerializeAddrInfo(*res, host);
        const u32 data_size = u32(data.size());
        ctx.WriteBuffer(data, 0);
        return {data_size, GetAddrInfoError::SUCCESS};
    }
    auto* err = std::get_if<Network::GetAddrInfoError>(&res_v);
    return {0, Translate(*err)};
}

void SFDNSRES::GetAddrInfoRequest(HLERequestContext& ctx) {
    auto [data_size, emu_gai_err] = GetAddrInfoRequestImpl(ctx);

    struct OutputParameters {
        Errno bsd_errno;
        GetAddrInfoError gai_error;
        u32 data_size;
    };
    static_assert(sizeof(OutputParameters) == 0xc);

    IPC::ResponseBuilder rb{ctx, 5};
    rb.Push(ResultSuccess);
    rb.PushRaw(OutputParameters{
        .bsd_errno = GetAddrInfoErrorToErrno(emu_gai_err),
        .gai_error = emu_gai_err,
        .data_size = data_size,
    });
}

void SFDNSRES::GetGaiStringErrorRequest(HLERequestContext& ctx) {
    struct InputParameters {
        GetAddrInfoError gai_errno;
    };
    IPC::RequestParser rp{ctx};
    auto input = rp.PopRaw<InputParameters>();

    const std::string result = Translate(input.gai_errno);
    ctx.WriteBuffer(result);

    IPC::ResponseBuilder rb{ctx, 2};
    rb.Push(ResultSuccess);
}

void SFDNSRES::GetAddrInfoRequestWithOptions(HLERequestContext& ctx) {
    auto [data_size, emu_gai_err] = GetAddrInfoRequestImpl(ctx);

    struct OutputParameters {
        u32 data_size;
        GetAddrInfoError gai_error;
        NetDbError netdb_error;
        Errno bsd_errno;
    };
    static_assert(sizeof(OutputParameters) == 0x10);

    IPC::ResponseBuilder rb{ctx, 6};
    rb.Push(ResultSuccess);
    rb.PushRaw(OutputParameters{
        .data_size = data_size,
        .gai_error = emu_gai_err,
        .netdb_error = GetAddrInfoErrorToNetDbError(emu_gai_err),
        .bsd_errno = GetAddrInfoErrorToErrno(emu_gai_err),
    });
}

void SFDNSRES::ResolverSetOptionRequest(HLERequestContext& ctx) {
    LOG_WARNING(Service, "(STUBBED) called");

    IPC::ResponseBuilder rb{ctx, 3};

    rb.Push(ResultSuccess);
    rb.Push<s32>(0);
}


DNS_PRIV::~DNS_PRIV() = default;


}

namespace Service::Sockets {

Errno Translate(Network::Errno value) {
    switch (value) {
    case Network::Errno::SUCCESS:
        return Errno::SUCCESS;
    case Network::Errno::BADF:
        return Errno::BADF;
    case Network::Errno::AGAIN:
        return Errno::AGAIN;
    case Network::Errno::INVAL:
        return Errno::INVAL;
    case Network::Errno::MFILE:
        return Errno::MFILE;
    case Network::Errno::PIPE:
        return Errno::PIPE;
    case Network::Errno::CONNREFUSED:
        return Errno::CONNREFUSED;
    case Network::Errno::NOTCONN:
        return Errno::NOTCONN;
    case Network::Errno::TIMEDOUT:
        return Errno::TIMEDOUT;
    case Network::Errno::MSGSIZE:
        return Errno::MSGSIZE;
    case Network::Errno::NETDOWN:
        return Errno::NETDOWN;
    case Network::Errno::NETUNREACH:
        return Errno::NETUNREACH;
    case Network::Errno::HOSTUNREACH:
        return Errno::HOSTUNREACH;
    case Network::Errno::CONNABORTED:
        return Errno::CONNABORTED;
    case Network::Errno::CONNRESET:
        return Errno::CONNRESET;
    case Network::Errno::INPROGRESS:
        return Errno::INPROGRESS;
    case Network::Errno::ISCONN:
        return Errno::ISCONN;
    case Network::Errno::OPNOTSUPP:
        return Errno::OPNOTSUPP;
    case Network::Errno::OTHER:
        return Errno::ACCES;
    default:
        UNIMPLEMENTED_MSG("Unimplemented errno={}", value);
        return Errno::SUCCESS;
    }
}

std::pair<s32, Errno> Translate(std::pair<s32, Network::Errno> value) {
    return {value.first, Translate(value.second)};
}

GetAddrInfoError Translate(Network::GetAddrInfoError error) {
    switch (error) {
    case Network::GetAddrInfoError::SUCCESS:
        return GetAddrInfoError::SUCCESS;
    case Network::GetAddrInfoError::ADDRFAMILY:
        return GetAddrInfoError::ADDRFAMILY;
    case Network::GetAddrInfoError::AGAIN:
        return GetAddrInfoError::AGAIN;
    case Network::GetAddrInfoError::BADFLAGS:
        return GetAddrInfoError::BADFLAGS;
    case Network::GetAddrInfoError::FAIL:
        return GetAddrInfoError::FAIL;
    case Network::GetAddrInfoError::FAMILY:
        return GetAddrInfoError::FAMILY;
    case Network::GetAddrInfoError::MEMORY:
        return GetAddrInfoError::MEMORY;
    case Network::GetAddrInfoError::NODATA:
        return GetAddrInfoError::NODATA;
    case Network::GetAddrInfoError::NONAME:
        return GetAddrInfoError::NONAME;
    case Network::GetAddrInfoError::SERVICE:
        return GetAddrInfoError::SERVICE;
    case Network::GetAddrInfoError::SOCKTYPE:
        return GetAddrInfoError::SOCKTYPE;
    case Network::GetAddrInfoError::SYSTEM:
        return GetAddrInfoError::SYSTEM;
    case Network::GetAddrInfoError::BADHINTS:
        return GetAddrInfoError::BADHINTS;
    case Network::GetAddrInfoError::PROTOCOL:
        return GetAddrInfoError::PROTOCOL;
    case Network::GetAddrInfoError::OVERFLOW_:
        return GetAddrInfoError::OVERFLOW_;
    case Network::GetAddrInfoError::OTHER:
        return GetAddrInfoError::OTHER;
    default:
        UNIMPLEMENTED_MSG("Unimplemented GetAddrInfoError={}", error);
        return GetAddrInfoError::OTHER;
    }
}

const char* Translate(GetAddrInfoError error) {
    switch (error) {
    case GetAddrInfoError::SUCCESS:
        return "Success";
    case GetAddrInfoError::ADDRFAMILY:
        return "Address family for hostname not supported";
    case GetAddrInfoError::AGAIN:
        return "Temporary failure in name resolution";
    case GetAddrInfoError::BADFLAGS:
        return "Invalid value for ai_flags";
    case GetAddrInfoError::FAIL:
        return "Non-recoverable failure in name resolution";
    case GetAddrInfoError::FAMILY:
        return "ai_family not supported";
    case GetAddrInfoError::MEMORY:
        return "Memory allocation failure";
    case GetAddrInfoError::NODATA:
        return "No address associated with hostname";
    case GetAddrInfoError::NONAME:
        return "hostname nor servname provided, or not known";
    case GetAddrInfoError::SERVICE:
        return "servname not supported for ai_socktype";
    case GetAddrInfoError::SOCKTYPE:
        return "ai_socktype not supported";
    case GetAddrInfoError::SYSTEM:
        return "System error returned in errno";
    case GetAddrInfoError::BADHINTS:
        return "Invalid value for hints";
    case GetAddrInfoError::PROTOCOL:
        return "Resolved protocol is unknown";
    case GetAddrInfoError::OVERFLOW_:
        return "Argument buffer overflow";
    default:
        return "Unknown error";
    }
}

Network::Domain Translate(Domain domain) {
    switch (domain) {
    case Domain::Unspecified:
        return Network::Domain::Unspecified;
    case Domain::INET:
        return Network::Domain::INET;
    default:
        UNIMPLEMENTED_MSG("Unimplemented domain={}", domain);
        return {};
    }
}

Domain Translate(Network::Domain domain) {
    switch (domain) {
    case Network::Domain::Unspecified:
        return Domain::Unspecified;
    case Network::Domain::INET:
        return Domain::INET;
    default:
        UNIMPLEMENTED_MSG("Unimplemented domain={}", domain);
        return {};
    }
}

Network::Type Translate(Type type) {
    switch (type) {
    case Type::Unspecified:
        return Network::Type::Unspecified;
    case Type::STREAM:
        return Network::Type::STREAM;
    case Type::DGRAM:
        return Network::Type::DGRAM;
    case Type::RAW:
        return Network::Type::RAW;
    case Type::SEQPACKET:
        return Network::Type::SEQPACKET;
    default:
        UNIMPLEMENTED_MSG("Unimplemented type={}", type);
        return Network::Type{};
    }
}

Type Translate(Network::Type type) {
    switch (type) {
    case Network::Type::Unspecified:
        return Type::Unspecified;
    case Network::Type::STREAM:
        return Type::STREAM;
    case Network::Type::DGRAM:
        return Type::DGRAM;
    case Network::Type::RAW:
        return Type::RAW;
    case Network::Type::SEQPACKET:
        return Type::SEQPACKET;
    default:
        UNIMPLEMENTED_MSG("Unimplemented type={}", type);
        return Type{};
    }
}

#define NETWORK_PROTOCOL_TRANSLATE_LIST \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(ICMP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(TCP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(UDP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IPV6) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(RAW) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IGMP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(GGP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IPV4) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(ST) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(EGP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(PIGP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(RCCMON) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(NVPII) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(PUP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(ARGUS) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(EMCON) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(XNET) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(CHAOS) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(MUX) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(MEAS) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(HMP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(PRM) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IDP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(TRUNK1) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(TRUNK2) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(LEAF1) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(LEAF2) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(RDP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IRTP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(TP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(BLT) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(NSP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(INP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(DCCP) \
     \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IDPR) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(XTP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(DDP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(CMTP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(TPXX) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IL) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(SDRP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(ROUTING) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(FRAGMENT) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IDRP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(RSVP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(GRE) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(MHRP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(BHA) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(ESP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(AH) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(INLSP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(SWIPE) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(NHRP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(MOBILE) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(TLSP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(SKIP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(ICMPV6) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(NONE) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(DSTOPTS) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(AHIP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(CFTP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(HELLO) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(SATEXPAK) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(KRYPTOLAN) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(RVD) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IPPC) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(ADFS) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(SATMON) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(VISA) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IPCV) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(CPNX) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(CPHB) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(WSN) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(PVP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(BRSATMON) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(ND) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(WBMON) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(WBEXPAK) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(EON) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(VMTP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(SVMTP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(VINES) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(TTP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IGP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(DGP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(TCF) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IGRP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(OSPFIGP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(SRPC) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(LARP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(MTP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(AX25) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IPEIP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(MICP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(SCCSP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(ETHERIP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(ENCAP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(APES) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(GMTP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(IPCOMP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(SCTP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(MH) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(UDPLITE) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(HIP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(SHIM6) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(PIM) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(CARP) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(PGM) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(MPLS) \
    NETWORK_PROTOCOL_TRANSLATE_ELEM(PFSYNC)
[[nodiscard]] Network::Protocol Translate(Protocol protocol) {
    switch (protocol) {
#define NETWORK_PROTOCOL_TRANSLATE_ELEM(name)                                                      \
    case Protocol::name:                                                                           \
        return Network::Protocol::name;
    NETWORK_PROTOCOL_TRANSLATE_LIST
#undef NETWORK_PROTOCOL_TRANSLATE_ELEM
    default:
        UNIMPLEMENTED_MSG("Unimplemented protocol={}", protocol);
        return {};
    }
}
[[nodiscard]] Protocol Translate(Network::Protocol protocol) {
    switch (protocol) {
#define NETWORK_PROTOCOL_TRANSLATE_ELEM(name)                                                      \
    case Network::Protocol::name:                                                                  \
        return Protocol::name;
    NETWORK_PROTOCOL_TRANSLATE_LIST
#undef NETWORK_PROTOCOL_TRANSLATE_ELEM
    default:
        UNIMPLEMENTED_MSG("Unimplemented protocol={}", protocol);
        return {};
    }
}
#undef NETWORK_PROTOCOL_TRANSLATE_LIST

Network::PollEvents Translate(PollEvents flags) {
    Network::PollEvents result{};
    const auto translate = [&result, &flags](PollEvents from, Network::PollEvents to) {
        if (True(flags & from)) {
            flags &= ~from;
            result |= to;
        }
    };
    translate(PollEvents::In, Network::PollEvents::In);
    translate(PollEvents::Pri, Network::PollEvents::Pri);
    translate(PollEvents::Out, Network::PollEvents::Out);
    translate(PollEvents::Err, Network::PollEvents::Err);
    translate(PollEvents::Hup, Network::PollEvents::Hup);
    translate(PollEvents::Nval, Network::PollEvents::Nval);
    translate(PollEvents::RdNorm, Network::PollEvents::RdNorm);
    translate(PollEvents::RdBand, Network::PollEvents::RdBand);
    translate(PollEvents::WrBand, Network::PollEvents::WrBand);

    UNIMPLEMENTED_IF_MSG((u16)flags != 0, "Unimplemented flags={}", (u16)flags);
    return result;
}

PollEvents Translate(Network::PollEvents flags) {
    PollEvents result{};
    const auto translate = [&result, &flags](Network::PollEvents from, PollEvents to) {
        if (True(flags & from)) {
            flags &= ~from;
            result |= to;
        }
    };

    translate(Network::PollEvents::In, PollEvents::In);
    translate(Network::PollEvents::Pri, PollEvents::Pri);
    translate(Network::PollEvents::Out, PollEvents::Out);
    translate(Network::PollEvents::Err, PollEvents::Err);
    translate(Network::PollEvents::Hup, PollEvents::Hup);
    translate(Network::PollEvents::Nval, PollEvents::Nval);
    translate(Network::PollEvents::RdNorm, PollEvents::RdNorm);
    translate(Network::PollEvents::RdBand, PollEvents::RdBand);
    translate(Network::PollEvents::WrBand, PollEvents::WrBand);

    UNIMPLEMENTED_IF_MSG((u16)flags != 0, "Unimplemented flags={}", (u16)flags);
    return result;
}

Network::SockAddrIn Translate(SockAddrIn value) {
    return {
        .family = Translate(Domain(value.family)),
        .ip = value.ip,
        .portno = static_cast<u16>(value.portno >> 8 | value.portno << 8),
    };
}

SockAddrIn Translate(Network::SockAddrIn value) {
    return {
        .len = 16,
        .family = static_cast<u8>(Translate(value.family)),
        .portno = static_cast<u16>(value.portno >> 8 | value.portno << 8),
        .ip = value.ip,
        .zeroes = {},
    };
}

Network::ShutdownHow Translate(ShutdownHow how) {
    switch (how) {
    case ShutdownHow::RD:
        return Network::ShutdownHow::RD;
    case ShutdownHow::WR:
        return Network::ShutdownHow::WR;
    case ShutdownHow::RDWR:
        return Network::ShutdownHow::RDWR;
    default:
        UNIMPLEMENTED_MSG("Unimplemented how={}", how);
        return {};
    }
}

}

#include "core/hle/service/sockets_ctors.inc"
