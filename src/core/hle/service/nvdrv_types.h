// SPDX-FileCopyrightText: 2021 yuzu Emulator Project
// SPDX-FileCopyrightText: 2021 Skyline Team and Contributors
// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: 2022 yuzu Emulator Project
// SPDX-FileCopyrightText: 2022 Skyline Team and Contributors
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <compare>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "common/bit_field.h"
#include "common/common_types.h"
#include "common/container/unordered_map.h"
#include "common/logging.h"
#include "core/device_memory_manager.h"
#include "core/savestate/enabled.h"

namespace Service::Nvidia {

constexpr u32 MaxSyncPoints = 192;
constexpr u32 MaxNvEvents = 64;
using DeviceFD = s32;

constexpr DeviceFD INVALID_NVDRV_FD = -1;

struct NvFence {
    s32 id;
    u32 value;
};
static_assert(sizeof(NvFence) == 8, "NvFence has wrong size");

#undef Success
#undef BadValue

enum class NvResult : u32 {
    Success = 0x0,
    NotImplemented = 0x1,
    NotSupported = 0x2,
    NotInitialized = 0x3,
    BadParameter = 0x4,
    Timeout = 0x5,
    InsufficientMemory = 0x6,
    ReadOnlyAttribute = 0x7,
    InvalidState = 0x8,
    InvalidAddress = 0x9,
    InvalidSize = 0xA,
    BadValue = 0xB,
    AlreadyAllocated = 0xD,
    Busy = 0xE,
    ResourceError = 0xF,
    CountMismatch = 0x10,
    OverFlow = 0x11,
    InsufficientTransferMemory = 0x1000,
    InsufficientVideoMemory = 0x10000,
    BadSurfaceColorScheme = 0x10001,
    InvalidSurface = 0x10002,
    SurfaceNotSupported = 0x10003,
    DispInitFailed = 0x20000,
    DispAlreadyAttached = 0x20001,
    DispTooManyDisplays = 0x20002,
    DispNoDisplaysAttached = 0x20003,
    DispModeNotSupported = 0x20004,
    DispNotFound = 0x20005,
    DispAttachDisallowed = 0x20006,
    DispTypeNotSupported = 0x20007,
    DispAuthenticationFailed = 0x20008,
    DispNotAttached = 0x20009,
    DispSamePwrState = 0x2000A,
    DispEdidFailure = 0x2000B,
    DispDsiReadAckError = 0x2000C,
    DispDsiReadInvalidResp = 0x2000D,
    FileWriteFailed = 0x30000,
    FileReadFailed = 0x30001,
    EndOfFile = 0x30002,
    FileOperationFailed = 0x30003,
    DirOperationFailed = 0x30004,
    EndOfDirList = 0x30005,
    ConfigVarNotFound = 0x30006,
    InvalidConfigVar = 0x30007,
    LibraryNotFound = 0x30008,
    SymbolNotFound = 0x30009,
    MemoryMapFailed = 0x3000A,
    IoctlFailed = 0x3000F,
    AccessDenied = 0x30010,
    DeviceNotFound = 0x30011,
    KernelDriverNotFound = 0x30012,
    FileNotFound = 0x30013,
    PathAlreadyExists = 0x30014,
    ModuleNotPresent = 0xA000E,
};

enum class EventState {
    Available = 0,
    Waiting = 1,
    Cancelling = 2,
    Signalling = 3,
    Signalled = 4,
    Cancelled = 5,
};

union Ioctl {
    u32_le raw;
    BitField<0, 8, u32> cmd;
    BitField<8, 8, u32> group;
    BitField<16, 14, u32> length;
    BitField<30, 1, u32> is_in;
    BitField<31, 1, u32> is_out;
};

}

namespace Kernel {
class KProcess;
}

namespace Tegra::Host1x {
class Host1x;
}

namespace Service::Nvidia::NvCore {

class HeapMapper;
class NvMap;
class SyncpointManager;

struct ContainerImpl;

struct SessionId {
    size_t id;
};

struct Session {
    Session(SessionId id_, Kernel::KProcess* process_, Core::Asid asid_);
    ~Session();

    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Session(Session&&) = default;
    Session& operator=(Session&&) = default;

    SessionId id;
    Kernel::KProcess* process;
    Core::Asid asid;
    bool has_preallocated_area{};
    std::unique_ptr<HeapMapper> mapper{};
    bool is_active{};
    s32 ref_count{};
};

class Container {
public:
    explicit Container(Tegra::Host1x::Host1x& host1x);
    ~Container();

    SessionId OpenSession(Kernel::KProcess* process);
    void CloseSession(SessionId id);

    Session* GetSession(SessionId id);

    NvMap& GetNvMapFile();

    const NvMap& GetNvMapFile() const;

    SyncpointManager& GetSyncpointManager();

    const SyncpointManager& GetSyncpointManager() const;

    struct Host1xDeviceFileData {
        std::deque<u32> syncpts_accumulated{};
    };

    Host1xDeviceFileData& Host1xDeviceFile();

    const Host1xDeviceFileData& Host1xDeviceFile() const;

private:
    std::unique_ptr<ContainerImpl> impl;
};

}

namespace Tegra::Host1x {
class Host1x;
}

namespace Service::Nvidia::NvCore {

enum class ChannelType : u32 {
    MsEnc = 0,
    VIC = 1,
    GPU = 2,
    NvDec = 3,
    Display = 4,
    NvJpg = 5,
    TSec = 6,
    Max = 7
};

class SyncpointManager final {
public:
    explicit SyncpointManager(Tegra::Host1x::Host1x& host1x);
    ~SyncpointManager();

    bool IsSyncpointAllocated(u32 id) const;

    u32 AllocateSyncpoint(bool client_managed);

    bool HasSyncpointExpired(u32 id, u32 threshold) const;

    bool IsFenceSignalled(NvFence fence) const {
        return HasSyncpointExpired(fence.id, fence.value);
    }

    u32 IncrementSyncpointMaxExt(u32 id, u32 amount);

    u32 ReadSyncpointMinValue(u32 id);

    u32 UpdateMin(u32 id);

    void FreeSyncpoint(u32 id);

    NvFence GetSyncpointFence(u32 id);

    struct SavedSyncpoint {
        u32 counter_min;
        u32 counter_max;
        u8 interface_managed;
        u8 reserved;
        u8 pad[2];
    };
    static constexpr std::size_t NumSyncpoints = 192;
    std::array<SavedSyncpoint, NumSyncpoints> CaptureTable();
    void RestoreTable(const std::array<SavedSyncpoint, NumSyncpoints>& table);

    static constexpr std::array<u32, static_cast<u32>(ChannelType::Max)> channel_syncpoints{
        0x0,
        0xC,
        0x0,
        0x36,
        0x0,
        0x37,
        0x0,
    };

private:
    u32 ReserveSyncpoint(u32 id, bool client_managed);

    u32 FindFreeSyncpoint();

    struct SyncpointInfo {
        std::atomic<u32> counter_min;
        std::atomic<u32> counter_max;
        bool interface_managed;
        bool reserved;
    };

    static constexpr std::size_t SyncpointCount{NumSyncpoints};
    std::array<SyncpointInfo, SyncpointCount> syncpoints{};
    std::mutex reservation_lock;

    Tegra::Host1x::Host1x& host1x;
};

}

namespace Core {
class System;
}

namespace Kernel {
class KEvent;
}

namespace Service::Nvidia::Devices {

class nvdevice {
public:
    explicit nvdevice(Core::System& system_) : system{system_} {}
    virtual ~nvdevice() = default;

    virtual NvResult Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                            std::span<u8> output) = 0;

    virtual NvResult Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                            std::span<const u8> inline_input, std::span<u8> output) = 0;

    virtual NvResult Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input,
                            std::span<u8> output, std::span<u8> inline_output) = 0;

    virtual void OnOpen(NvCore::SessionId session_id, DeviceFD fd) = 0;

    virtual void OnClose(DeviceFD fd) = 0;

    virtual Kernel::KEvent* QueryEvent(u32 event_id) {
        return nullptr;
    }

    virtual std::optional<u32> GetChannelSyncpoint() const {
        return std::nullopt;
    }
    virtual bool SetChannelSyncpoint(u32 id) {
        (void)id;
        return false;
    }

protected:
    Core::System& system;
};

}

namespace Service::Nvidia::Devices {

inline std::atomic<bool> g_nx2_driver{false};

inline NvResult Nx2UnknownIoctl(const char* device, Ioctl command, std::span<const u8> input,
                                std::span<u8> output) {
    LOG_WARNING(Service_NVDRV, "(STUBBED) Switch 2 {} ioctl={:08X} group={:01X} command={:02X} in={:#x}",
                device, command.raw, command.group, command.cmd, input.size());
    std::fill(output.begin(), output.end(), u8{0});
    std::copy_n(input.begin(), std::min(input.size(), output.size()), output.begin());
    return NvResult::Success;
}

class Nx2GpuMemoryRegistry {
public:
    using Listener = std::function<bool(u64 gpu_address, u64 cpu_address, u64 size)>;
    using UnmapListener = std::function<void(u64 gpu_address, u64 size)>;
    using ReleaseListener = std::function<void(u64 cpu_address, u64 size)>;
    using SparseListener = std::function<bool(u64 gpu_address, u64 size, bool create)>;
    using BackListener = std::function<bool(u64 gpu_address, u64 cpu_address, u64 size)>;
    using TileListener = std::function<bool(u64 gpu_address, u64 cpu_address, u64 size)>;

    static Nx2GpuMemoryRegistry& Get() {
        static Nx2GpuMemoryRegistry registry;
        return registry;
    }

    void Register(u64 address, u64 size) {
        MapAt(address, address, size);
    }

    void MapAt(u64 gpu_address, u64 cpu_address, u64 size) {
        std::scoped_lock lk{mutex};
        TrimMappings(gpu_address, size);
        mappings.push_back({gpu_address, cpu_address, size});
        for (auto& [owner, listener] : listeners) {
            if (!listener.map(gpu_address, cpu_address, size)) {
                MarkUnsaveableLocked("GPU mapping listener rejected a live update");
            }
        }
    }

    void Unmap(u64 gpu_address, u64 size) {
        std::scoped_lock lk{mutex};
        TrimMappings(gpu_address, size);
        for (auto& [owner, listener] : listeners) {
            listener.unmap(gpu_address, size);
        }
    }

    void Unregister(u64 address, u64 size) {
        Unmap(address, size);
        ReleaseBacking(address, size);
    }

    void ReleaseBacking(u64 cpu_address, u64 size) {
        {
            std::scoped_lock lk{device_mutex};
            device_ranges.erase(cpu_address);
        }
        std::scoped_lock lk{mutex};
        for (auto& [owner, listener] : listeners) {
            if (listener.release) {
                listener.release(cpu_address, size);
            }
        }
    }

    void CreateSparse(u64 gpu_address, u64 size) {
        std::scoped_lock lk{mutex};
        sparse_regions[gpu_address] = size;
        for (auto& [owner, listener] : listeners) {
            if (listener.sparse && !listener.sparse(gpu_address, size, true)) {
                MarkUnsaveableLocked("GPU sparse listener rejected a live create");
            }
        }
    }

    void DestroySparse(u64 gpu_address, u64 size) {
        std::scoped_lock lk{mutex};
        sparse_regions.erase(gpu_address);
        if (Core::SaveState::Enabled()) {
            TrimSparsePages(gpu_address, size);
        }
        for (auto& [owner, listener] : listeners) {
            if (listener.sparse) {
                listener.sparse(gpu_address, size, false);
            }
        }
    }

    void BackSparse(u64 gpu_address, u64 cpu_address, u64 size) {
        std::scoped_lock lk{mutex};
        if (Core::SaveState::Enabled()) {
            TrimSparsePages(gpu_address, size);
            if (cpu_address != 0 && size != 0) {
                sparse_pages[gpu_address] = {cpu_address, size, true};
            }
        }
        for (auto& [owner, listener] : listeners) {
            if (listener.back && !listener.back(gpu_address, cpu_address, size)) {
                MarkUnsaveableLocked("GPU sparse backing listener rejected a live update");
            }
        }
    }

    void MapSparseTile(u64 gpu_address, u64 cpu_address, u64 size) {
        std::scoped_lock lk{mutex};
        if (Core::SaveState::Enabled()) {
            TrimSparsePages(gpu_address, size);
            if (cpu_address != 0 && size != 0) {
                sparse_pages[gpu_address] = {cpu_address, size, false};
            }
        }
        for (auto& [owner, listener] : listeners) {
            if (listener.tile && !listener.tile(gpu_address, cpu_address, size)) {
                MarkUnsaveableLocked("GPU sparse tile listener rejected a live update");
            }
        }
    }

    [[nodiscard]] bool AddListener(const void* owner, Listener listener,
                                   UnmapListener unmap_listener,
                                   ReleaseListener release_listener = {},
                                   SparseListener sparse_listener = {},
                                   BackListener back_listener = {},
                                   TileListener tile_listener = {}) {
        std::scoped_lock lk{mutex};
        const bool strict = Core::SaveState::Enabled();
        for (const auto& m : mappings) {
            if (!listener(m.gpu_address, m.cpu_address, m.size) && strict) {
                return false;
            }
        }
        if (sparse_listener) {
            for (const auto& [gpu_address, size] : sparse_regions) {
                if (!sparse_listener(gpu_address, size, true) && strict) {
                    return false;
                }
            }
        }
        for (const auto& [gpu_address, page] : sparse_pages) {
            if (page.back && back_listener) {
                if (!back_listener(gpu_address, page.cpu_address, page.size) && strict) {
                    return false;
                }
            } else if (!page.back && tile_listener) {
                if (!tile_listener(gpu_address, page.cpu_address, page.size) && strict) {
                    return false;
                }
            }
        }
        listeners.insert_or_assign(owner, Listeners{std::move(listener), std::move(unmap_listener),
                                                    std::move(release_listener),
                                                    std::move(sparse_listener),
                                                    std::move(back_listener),
                                                    std::move(tile_listener)});
        return true;
    }

    void RemoveListener(const void* owner) {
        std::scoped_lock lk{mutex};
        listeners.erase(owner);
    }

    struct SavedMapping {
        u64 gpu_address;
        u64 cpu_address;
        u64 size;
    };
    std::vector<SavedMapping> SnapshotMappings() {
        std::scoped_lock lk{mutex};
        std::vector<SavedMapping> out;
        out.reserve(mappings.size());
        for (const auto& m : mappings) {
            out.push_back({m.gpu_address, m.cpu_address, m.size});
        }
        return out;
    }
    bool HasSparseRegions() {
        std::scoped_lock lk{mutex};
        return !sparse_regions.empty();
    }
    struct SavedSparseRegion {
        u64 gpu_address;
        u64 size;
    };
    struct SavedSparsePage {
        u64 gpu_address;
        u64 cpu_address;
        u64 size;
        u8 back;
        u8 reserved[7];
    };
    void SnapshotSparse(std::vector<SavedSparseRegion>& regions,
                        std::vector<SavedSparsePage>& pages) {
        std::scoped_lock lk{mutex};
        regions.clear();
        pages.clear();
        for (const auto& [gpu_address, size] : sparse_regions) {
            regions.push_back({gpu_address, size});
        }
        for (const auto& [gpu_address, page] : sparse_pages) {
            pages.push_back({gpu_address, page.cpu_address, page.size, page.back ? u8{1} : u8{0}, {}});
        }
    }
    bool RestoreMappings(const std::vector<SavedMapping>& saved,
                         const std::vector<SavedSparseRegion>& saved_regions = {},
                         const std::vector<SavedSparsePage>& saved_pages = {}) {
        std::scoped_lock lk{mutex};
        if (!mappings.empty() || !sparse_regions.empty() || !sparse_pages.empty() ||
            !listeners.empty()) {
            return false;
        }
        for (const auto& m : saved) {
            mappings.push_back({m.gpu_address, m.cpu_address, m.size});
        }
        for (const auto& r : saved_regions) {
            sparse_regions[r.gpu_address] = r.size;
        }
        for (const auto& p : saved_pages) {
            sparse_pages[p.gpu_address] = {p.cpu_address, p.size, p.back != 0};
        }
        return true;
    }
    [[nodiscard]] bool HasSaveStateError(std::string& reason) {
        std::scoped_lock lk{mutex};
        if (!unsaveable) {
            return false;
        }
        reason = unsaveable_reason;
        return true;
    }
    bool IsPristine() {
        std::scoped_lock lk{mutex};
        return mappings.empty() && sparse_regions.empty() && sparse_pages.empty() &&
               listeners.empty() && !unsaveable;
    }

    void Reset() {
        {
            std::scoped_lock lk{device_mutex};
            device_ranges.clear();
            shared_ranges.clear();
        }
        std::scoped_lock lk{mutex};
        mappings.clear();
        sparse_regions.clear();
        sparse_pages.clear();
        unsaveable = false;
        unsaveable_reason.clear();
    }

    u64 AcquireDeviceRange(size_t asid, u64 cpu_address, u64 size,
                           const std::function<u64()>& allocate) {
        std::scoped_lock lk{device_mutex};
        const SharedRangeKey key{asid, cpu_address, size};
        if (const auto it = shared_ranges.find(key); it != shared_ranges.end()) {
            ++it->second.references;
            return it->second.device_address;
        }
        const u64 device_address = allocate();
        if (device_address != 0) {
            shared_ranges.emplace(key, SharedRange{device_address, 1});
        }
        return device_address;
    }

    bool ReleaseDeviceRange(size_t asid, u64 cpu_address, u64 size) {
        std::scoped_lock lk{device_mutex};
        const auto it = shared_ranges.find(SharedRangeKey{asid, cpu_address, size});
        if (it == shared_ranges.end() || --it->second.references != 0) {
            return false;
        }
        const u64 freed_address = it->second.device_address;
        shared_ranges.erase(it);
        if (const auto dev = device_ranges.find(cpu_address);
            dev != device_ranges.end() && dev->second.second == freed_address) {
            device_ranges.erase(dev);
        }
        return true;
    }

    void ForgetDeviceRanges(size_t asid) {
        std::scoped_lock lk{device_mutex};
        std::erase_if(shared_ranges, [asid](const auto& entry) { return entry.first.asid == asid; });
    }

    void ForgetDeviceRange(u64 cpu_address, u64 device_address) {
        std::scoped_lock lk{device_mutex};
        if (const auto dev = device_ranges.find(cpu_address);
            dev != device_ranges.end() && dev->second.second == device_address) {
            device_ranges.erase(dev);
        }
    }

    void RecordDeviceRange(u64 cpu_address, u64 size, u64 device_address) {
        std::scoped_lock lk{device_mutex};
        device_ranges[cpu_address] = {size, device_address};
    }

    std::optional<u64> DeviceAddressOf(u64 cpu_address, u64 size = 1) {
        std::scoped_lock lk{device_mutex};
        if (size == 0) {
            return std::nullopt;
        }
        auto it = device_ranges.upper_bound(cpu_address);
        while (it != device_ranges.begin()) {
            --it;
            const auto& [start, range] = *it;
            const u64 offset = cpu_address - start;
            if (offset < range.first && size <= range.first - offset) {
                return range.second + offset;
            }
        }
        return std::nullopt;
    }

private:
    std::mutex device_mutex;
    std::map<u64, std::pair<u64, u64>> device_ranges;

    struct SharedRangeKey {
        size_t asid;
        u64 cpu_address;
        u64 size;
        auto operator<=>(const SharedRangeKey&) const = default;
    };
    struct SharedRange {
        u64 device_address;
        u32 references;
    };
    std::map<SharedRangeKey, SharedRange> shared_ranges;

    struct Mapping {
        u64 gpu_address;
        u64 cpu_address;
        u64 size;
    };

    struct Listeners {
        Listener map;
        UnmapListener unmap;
        ReleaseListener release;
        SparseListener sparse;
        BackListener back;
        TileListener tile;
    };

    void TrimMappings(u64 gpu_address, u64 size) {
        const u64 end = gpu_address + size;
        std::vector<Mapping> kept;
        kept.reserve(mappings.size() + 1);
        for (const auto& m : mappings) {
            const u64 m_end = m.gpu_address + m.size;
            if (m_end <= gpu_address || m.gpu_address >= end) {
                kept.push_back(m);
                continue;
            }
            if (m.gpu_address < gpu_address) {
                kept.push_back({m.gpu_address, m.cpu_address, gpu_address - m.gpu_address});
            }
            if (m_end > end) {
                kept.push_back({end, m.cpu_address + (end - m.gpu_address), m_end - end});
            }
        }
        mappings = std::move(kept);
    }

    std::mutex mutex;
    std::vector<Mapping> mappings;
    std::map<u64, u64> sparse_regions;
    struct SparsePage {
        u64 cpu_address;
        u64 size;
        bool back;
    };
    std::map<u64, SparsePage> sparse_pages;

    void TrimSparsePages(u64 gpu_address, u64 size) {
        if (size == 0 || sparse_pages.empty()) {
            return;
        }
        const u64 end = gpu_address + size;
        auto it = sparse_pages.lower_bound(gpu_address);
        if (it != sparse_pages.begin()) {
            const auto prev = std::prev(it);
            if (prev->first + prev->second.size > gpu_address) {
                it = prev;
            }
        }
        while (it != sparse_pages.end() && it->first < end) {
            const u64 start = it->first;
            const SparsePage page = it->second;
            const u64 page_end = start + page.size;
            it = sparse_pages.erase(it);
            if (start < gpu_address) {
                sparse_pages[start] = {page.cpu_address, gpu_address - start, page.back};
            }
            if (page_end > end) {
                sparse_pages[end] = {page.cpu_address + (end - start), page_end - end, page.back};
                break;
            }
        }
    }
    void MarkUnsaveableLocked(std::string reason) {
        if (unsaveable) {
            return;
        }
        unsaveable = true;
        unsaveable_reason = std::move(reason);
        LOG_WARNING(Service_NVDRV,
                    "Save states: GPU memory registry diverged from a listener ({}); saving is "
                    "refused until reset",
                    unsaveable_reason);
    }

    std::map<const void*, Listeners> listeners;
    bool unsaveable{false};
    std::string unsaveable_reason;
};

class nx2_stub_device final : public nvdevice {
public:
    explicit nx2_stub_device(Core::System& system_, std::string name_)
        : nvdevice{system_}, name{std::move(name_)} {}

    NvResult Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                    std::span<u8> output) override {
        return Stub(fd, command, input, output, {});
    }
    NvResult Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                    std::span<const u8> inline_input, std::span<u8> output) override {
        return Stub(fd, command, input, output, {});
    }
    NvResult Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input, std::span<u8> output,
                    std::span<u8> inline_output) override {
        return Stub(fd, command, input, output, inline_output);
    }

    void OnOpen(NvCore::SessionId session_id, DeviceFD fd) override {
        LOG_WARNING(Service_NVDRV, "(STUBBED) {} opened as fd {}", name, fd);
    }
    void OnClose(DeviceFD fd) override {}

private:
    NvResult Stub(DeviceFD fd, Ioctl command, std::span<const u8> input, std::span<u8> output,
                  std::span<u8> inline_output) {
        LOG_WARNING(Service_NVDRV, "(STUBBED) {} fd={} ioctl={:08X} group={:01X} command={:02X} in={:#x}",
                    name, fd, command.raw, command.group, command.cmd, input.size());
        std::fill(output.begin(), output.end(), u8{0});
        std::copy_n(input.begin(), std::min(input.size(), output.size()), output.begin());
        std::fill(inline_output.begin(), inline_output.end(), u8{0});
        return NvResult::Success;
    }

    std::string name;
};

}
