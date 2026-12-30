// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#pragma once

#include <array>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

#include "common/common_funcs.h"
#include "common/common_types.h"
#include "common/socket_types.h"
#include "core/hle/service/service.h"
#include "core/internal_network/network.h"
#include "network/network.h"

namespace Core {
class System;
}

namespace Service::Sockets {

enum class Errno : u32 {
    SUCCESS = 0,
    INTR = 4,
    BADF = 9,
    AGAIN = 11,
    INVAL = 22,
    MFILE = 24,
    PIPE = 32,
    ACCES = 13,
    DOM = 33,
    MSGSIZE = 90,
    NETDOWN = 100,
    NETUNREACH = 101,
    OPNOTSUPP = 95,
    AFNOSUPPORT = 97,
    CONNABORTED = 103,
    CONNRESET = 104,
    NOTCONN = 107,
    TIMEDOUT = 110,
    CONNREFUSED = 111,
    HOSTUNREACH = 113,
    INPROGRESS = 115,
    ISCONN = 106,
};

enum class GetAddrInfoError : s32 {
    SUCCESS = 0,
    ADDRFAMILY = 1,
    AGAIN = 2,
    BADFLAGS = 3,
    FAIL = 4,
    FAMILY = 5,
    MEMORY = 6,
    NODATA = 7,
    NONAME = 8,
    SERVICE = 9,
    SOCKTYPE = 10,
    SYSTEM = 11,
    BADHINTS = 12,
    PROTOCOL = 13,
    OVERFLOW_ = 14,
    OTHER = 15,
};

enum class Domain : u32 {
    Unspecified = 0,
    INET = 2,
};

enum class Type : u32 {
    Unspecified = 0,
    STREAM = 1,
    DGRAM = 2,
    RAW = 3,
    SEQPACKET = 5,
};

enum class Protocol : u32 {
    IP = 0,
    ICMP = 1,
    TCP = 6,
    UDP = 17,
    IPV6 = 41,
    RAW = 255,
    HOPOPTS = 0,
    IGMP = 2,
    GGP = 3,
    IPV4 = 4,
    ST = 7,
    EGP = 8,
    PIGP = 9,
    RCCMON = 10,
    NVPII = 11,
    PUP = 12,
    ARGUS = 13,
    EMCON = 14,
    XNET = 15,
    CHAOS = 16,
    MUX = 18,
    MEAS = 19,
    HMP = 20,
    PRM = 21,
    IDP = 22,
    TRUNK1 = 23,
    TRUNK2 = 24,
    LEAF1 = 25,
    LEAF2 = 26,
    RDP = 27,
    IRTP = 28,
    TP = 29,
    BLT = 30,
    NSP = 31,
    INP = 32,
    DCCP = 33,
    IDPR = 35,
    XTP = 36,
    DDP = 37,
    CMTP = 38,
    TPXX = 39,
    IL = 40,
    SDRP = 42,
    ROUTING = 43,
    FRAGMENT = 44,
    IDRP = 45,
    RSVP = 46,
    GRE = 47,
    MHRP = 48,
    BHA = 49,
    ESP = 50,
    AH = 51,
    INLSP = 52,
    SWIPE = 53,
    NHRP = 54,
    MOBILE = 55,
    TLSP = 56,
    SKIP = 57,
    ICMPV6 = 58,
    NONE = 59,
    DSTOPTS = 60,
    AHIP = 61,
    CFTP = 62,
    HELLO = 63,
    SATEXPAK = 64,
    KRYPTOLAN = 65,
    RVD = 66,
    IPPC = 67,
    ADFS = 68,
    SATMON = 69,
    VISA = 70,
    IPCV = 71,
    CPNX = 72,
    CPHB = 73,
    WSN = 74,
    PVP = 75,
    BRSATMON = 76,
    ND = 77,
    WBMON = 78,
    WBEXPAK = 79,
    EON = 80,
    VMTP = 81,
    SVMTP = 82,
    VINES = 83,
    TTP = 84,
    IGP = 85,
    DGP = 86,
    TCF = 87,
    IGRP = 88,
    OSPFIGP = 89,
    SRPC = 90,
    LARP = 91,
    MTP = 92,
    AX25 = 93,
    IPEIP = 94,
    MICP = 95,
    SCCSP = 96,
    ETHERIP = 97,
    ENCAP = 98,
    APES = 99,
    GMTP = 100,
    IPCOMP = 108,
    SCTP = 132,
    MH = 135,
    UDPLITE = 136,
    HIP = 139,
    SHIM6 = 140,
    PIM = 103,
    CARP = 112,
    PGM = 113,
    MPLS = 137,
    PFSYNC = 240,
};

enum class SocketLevel : u32 {
    IP = 0,
    TCP = 6,
    SOCKET = 0xffff,
};

enum class OptName : u32 {
    REUSEADDR = 0x4,
    REUSEPORT = 0x200,
    KEEPALIVE = 0x8,
    BROADCAST = 0x20,
    LINGER = 0x80,
    SNDBUF = 0x1001,
    RCVBUF = 0x1002,
    SNDTIMEO = 0x1005,
    RCVTIMEO = 0x1006,
    ERROR_ = 0x1007,
    NOSIGPIPE = 0x800,
    ACCEPTFILTER = 0x1000,
    BINTIME = 0x2000,
    NO_OFFLOAD = 0x4000,
    NO_DDP = 0x8000,
};

enum class TcpOptName : u32 {
    NODELAY = 0x1,
};

enum class ShutdownHow : s32 {
    RD = 0,
    WR = 1,
    RDWR = 2,
};

enum class FcntlCmd : s32 {
    GETFL = 3,
    SETFL = 4,
};

struct SockAddrIn {
    u8 len;
    u8 family;
    u16 portno;
    std::array<u8, 4> ip;
    std::array<u8, 248> zeroes;
};
static_assert(sizeof(SockAddrIn) == 0x100);

enum class PollEvents : u16 {
    In = 1 << 0,
    Pri = 1 << 1,
    Out = 1 << 2,
    Err = 1 << 3,
    Hup = 1 << 4,
    Nval = 1 << 5,
    RdNorm = 1 << 6,
    RdBand = 1 << 7,
    WrBand = 1 << 8,
};

DECLARE_ENUM_FLAG_OPERATORS(PollEvents);

struct PollFD {
    s32 fd;
    PollEvents events;
    PollEvents revents;
};

struct Linger {
    u32 onoff;
    u32 linger;
};

void LoopProcess(Core::System& system);

}

namespace Core {
class System;
}

namespace Service {
class ServerManager;
}

namespace Network {
class SocketBase;
class Socket;
}

namespace Service::Sockets {

void EndSocketWaits(bool end);

class BSD_USA final : public ServiceFramework<BSD_USA> {
public:
    class SelectNotifier;

    static std::shared_ptr<SelectNotifier> CreateSelectNotifier(Core::System& system,
                                                                ServerManager& server_manager);

    explicit BSD_USA(Core::System& system_, const char* name, bool is_user,
                     std::shared_ptr<SelectNotifier> select_notifier);
    ~BSD_USA() override;

    std::variant<s32, Errno> DuplicateSocketImpl(s32 fd);
    Errno CloseImpl(s32 fd);
    std::optional<std::shared_ptr<Network::SocketBase>> GetSocket(s32 fd);

private:
    static constexpr size_t MAX_FD = 128;
    static constexpr size_t MAX_ROOM_PACKET_SIZE = 0x10000;

    struct EventFdState;

    struct FileDescriptor {
        std::shared_ptr<Network::SocketBase> socket;
        std::shared_ptr<EventFdState> event_fd;
        s32 flags = 0;
        bool is_connection_based = false;
        Domain domain{};
        Type type{};
        Protocol protocol{};
        bool socket_closed = false;
        u32 receive_timeout = 0;
        u32 send_timeout = 0;
        bool reuse_addr = false;
        bool reuse_port = false;
        bool broadcast = false;
    };

    struct SelectRequest;
    struct SelectWait;

    struct AcceptWork {
        void Execute(BSD_USA* bsd);
        void Response(HLERequestContext& ctx);

        s32 fd;
        std::vector<u8> write_buffer;
        s32 ret{};
        Errno bsd_errno{};
    };

    struct ConnectWork {
        void Execute(BSD_USA* bsd);
        void Response(HLERequestContext& ctx);

        s32 fd;
        std::span<const u8> addr;
        Errno bsd_errno{};
    };

    struct RecvWork {
        void Execute(BSD_USA* bsd);
        void Response(HLERequestContext& ctx);

        s32 fd;
        u32 flags;
        std::vector<u8> message;
        s32 ret{};
        Errno bsd_errno{};
    };

    struct RecvFromWork {
        void Execute(BSD_USA* bsd);
        void Response(HLERequestContext& ctx);

        s32 fd;
        u32 flags;
        std::vector<u8> message;
        std::vector<u8> addr;
        s32 ret{};
        Errno bsd_errno{};
    };

    struct SendWork {
        void Execute(BSD_USA* bsd);
        void Response(HLERequestContext& ctx);

        s32 fd;
        u32 flags;
        std::span<const u8> message;
        s32 ret{};
        Errno bsd_errno{};
    };

    struct SendToWork {
        void Execute(BSD_USA* bsd);
        void Response(HLERequestContext& ctx);

        s32 fd;
        u32 flags;
        std::span<const u8> message;
        std::span<const u8> addr;
        s32 ret{};
        Errno bsd_errno{};
    };

    void RegisterClient(HLERequestContext& ctx);
    void StartMonitoring(HLERequestContext& ctx);
    void Socket(HLERequestContext& ctx);
    void SocketExempt(HLERequestContext& ctx);
    void Select(HLERequestContext& ctx);
    void Poll(HLERequestContext& ctx);
    void Accept(HLERequestContext& ctx);
    void Bind(HLERequestContext& ctx);
    void Connect(HLERequestContext& ctx);
    void GetPeerName(HLERequestContext& ctx);
    void GetSockName(HLERequestContext& ctx);
    void GetSockOpt(HLERequestContext& ctx);
    void Listen(HLERequestContext& ctx);
    void Fcntl(HLERequestContext& ctx);
    void SetSockOpt(HLERequestContext& ctx);
    void Shutdown(HLERequestContext& ctx);
    void Recv(HLERequestContext& ctx);
    void RecvFrom(HLERequestContext& ctx);
    void Send(HLERequestContext& ctx);
    void SendTo(HLERequestContext& ctx);
    void RecvMMsg(HLERequestContext& ctx);
    void SendMMsg(HLERequestContext& ctx);
    void Write(HLERequestContext& ctx);
    void Read(HLERequestContext& ctx);
    void Close(HLERequestContext& ctx);
    void DuplicateSocket(HLERequestContext& ctx);
    void EventFd(HLERequestContext& ctx);

    template <typename Work>
    void ExecuteWork(HLERequestContext& ctx, Work work);

    std::pair<s32, Errno> SocketImpl(Domain domain, Type type, Protocol protocol);
    std::optional<std::pair<s32, Errno>> PollImpl(HLERequestContext& ctx,
                                                  std::vector<u8>& write_buffer, s32 nfds,
                                                  s32 timeout);
    std::optional<std::pair<s32, Errno>> SelectImpl(const SelectRequest& request,
                                                    std::array<std::vector<u8>, 3>& ready_sets,
                                                    SelectWait& wait);
    std::pair<s32, Errno> AcceptImpl(s32 fd, std::vector<u8>& write_buffer);
    Errno BindImpl(s32 fd, std::span<const u8> addr);
    Errno ConnectImpl(s32 fd, std::span<const u8> addr);
    Errno GetPeerNameImpl(s32 fd, std::vector<u8>& write_buffer);
    Errno GetSockNameImpl(s32 fd, std::vector<u8>& write_buffer);
    Errno ListenImpl(s32 fd, s32 backlog);
    std::pair<s32, Errno> FcntlImpl(s32 fd, FcntlCmd cmd, s32 arg);
    Errno GetSockOptImpl(s32 fd, u32 level, OptName optname, std::vector<u8>& optval);
    Errno SetSockOptImpl(s32 fd, u32 level, OptName optname, std::span<const u8> optval);
    Errno ShutdownImpl(s32 fd, s32 how);
    std::pair<s32, Errno> RecvImpl(s32 fd, u32 flags, std::vector<u8>& message);
    std::pair<s32, Errno> RecvFromImpl(s32 fd, u32 flags, std::vector<u8>& message,
                                       std::vector<u8>& addr);
    std::pair<s32, Errno> SendImpl(s32 fd, u32 flags, std::span<const u8> message);
    std::pair<s32, Errno> SendToImpl(s32 fd, u32 flags, std::span<const u8> message,
                                     std::span<const u8> addr);
    std::optional<std::pair<s32, Errno>> RecvMMsgImpl(HLERequestContext& ctx, s32 fd, u32 vlen,
                                                      u32 flags, s64 timeout_seconds,
                                                      s64 timeout_nanoseconds,
                                                      std::vector<u8>& messages);
    std::optional<std::pair<s32, Errno>> SendMMsgImpl(HLERequestContext& ctx, s32 fd, u32 vlen,
                                                      u32 flags, std::vector<u8>& messages);
    std::optional<std::pair<s32, Errno>> ReadImpl(HLERequestContext& ctx, s32 fd,
                                                  std::vector<u8>& message);
    std::optional<std::pair<s32, Errno>> WriteImpl(HLERequestContext& ctx, s32 fd,
                                                   std::span<const u8> message);
    template <typename Operation>
    std::optional<std::pair<s32, Errno>> EventFdIoImpl(HLERequestContext& ctx, s32 fd,
                                                       const FileDescriptor& descriptor,
                                                       u64 generation, Operation operation);
    std::pair<s32, Errno> EventFdImpl(u64 initval, u32 flags);

    s32 FindFreeFileDescriptorHandle() noexcept;
    bool IsFileDescriptorValid(s32 fd) const noexcept;
    static const FileDescriptor* FindOpenDescriptor(s32 fd) noexcept;
    std::optional<FileDescriptor> CopyFileDescriptor(s32 fd, u64* generation = nullptr);
    std::optional<FileDescriptor> CopyDescriptor(s32 fd);
    static bool IsBlocking(s32 fd, const FileDescriptor& descriptor);
    bool DeferSocketWait(HLERequestContext& ctx, s32 fd, const FileDescriptor& descriptor,
                         u64 generation, bool send, SelectRequest& request);

    void BuildErrnoResponse(HLERequestContext& ctx, Errno bsd_errno) const noexcept;

    static inline std::array<std::optional<FileDescriptor>, MAX_FD> file_descriptors{};
    static inline std::array<u64, MAX_FD> file_descriptor_generations{};
    static inline std::mutex file_descriptors_mutex;

    std::shared_ptr<SelectNotifier> select_notifier;

    static bool OnProxyPacketReceived(const Network::ProxyPacket& packet);

    static inline Network::RoomMember::CallbackHandle<Network::ProxyPacket> proxy_packet_received;
    static inline std::mutex proxy_binding_mutex;
    static inline size_t proxy_binding_count = 0;

protected:
    std::unique_lock<std::mutex> LockService() noexcept override;
    bool is_user = false;
};

class BSDCFG final : public ServiceFramework<BSDCFG> {
public:
    explicit BSDCFG(Core::System& system_, const char *name);
    ~BSDCFG() override;
};

class BSD_NU final : public ServiceFramework<BSD_NU> {
public:
    explicit BSD_NU(Core::System& system_);
    ~BSD_NU() override;
};

}

namespace Core {
class System;
}

namespace Service::Sockets {

class NSD final : public ServiceFramework<NSD> {
public:
    explicit NSD(Core::System& system_, const char* name);
    ~NSD() override;

private:
    void SetChangeEnvironmentIdentifierDisabled(HLERequestContext& ctx);
    void Resolve(HLERequestContext& ctx);
    void ResolveEx(HLERequestContext& ctx);
    void GetEnvironmentIdentifier(HLERequestContext& ctx);
    void GetApplicationServerEnvironmentType(HLERequestContext& ctx);
};

}

namespace Core {
class System;
}

namespace Service::Sockets {

class SFDNSRES final : public ServiceFramework<SFDNSRES> {
public:
    explicit SFDNSRES(Core::System& system_);
    ~SFDNSRES() override;

private:
    void GetHostByNameRequest(HLERequestContext& ctx);
    void GetGaiStringErrorRequest(HLERequestContext& ctx);
    void GetHostByNameRequestWithOptions(HLERequestContext& ctx);
    void GetAddrInfoRequest(HLERequestContext& ctx);
    void GetAddrInfoRequestWithOptions(HLERequestContext& ctx);
    void ResolverSetOptionRequest(HLERequestContext& ctx);
};

class DNS_PRIV final : public ServiceFramework<DNS_PRIV> {
public:
    explicit DNS_PRIV(Core::System& system_);
    ~DNS_PRIV() override;
};

}

namespace Service::Sockets {

Errno Translate(Network::Errno value);

std::pair<s32, Errno> Translate(std::pair<s32, Network::Errno> value);

GetAddrInfoError Translate(Network::GetAddrInfoError value);

const char* Translate(GetAddrInfoError value);

Network::Domain Translate(Domain domain);

Domain Translate(Network::Domain domain);

Network::Type Translate(Type type);

Type Translate(Network::Type type);

Network::Protocol Translate(Protocol protocol);

Protocol Translate(Network::Protocol protocol);

Network::PollEvents Translate(PollEvents flags);

PollEvents Translate(Network::PollEvents flags);

Network::SockAddrIn Translate(SockAddrIn value);

SockAddrIn Translate(Network::SockAddrIn value);

Network::ShutdownHow Translate(ShutdownHow how);

}
