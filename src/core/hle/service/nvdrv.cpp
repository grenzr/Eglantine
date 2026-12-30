// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: 2021 yuzu Emulator Project
// SPDX-FileCopyrightText: 2021 Skyline Team and Contributors
// SPDX-FileCopyrightText: 2022 yuzu Emulator Project
// SPDX-FileCopyrightText: 2022 Skyline Team and Contributors
// SPDX-FileCopyrightText: 2023 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <boost/container/small_vector.hpp>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fmt/format.h>
#include <fmt/ranges.h>
#include <functional>
#include <iterator>
#include <limits>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "audio_core/audio_core.h"
#include "common/adpf.h"
#include "common/alignment.h"
#include "common/assert.h"
#include "common/common_types.h"
#include "common/frame_stats.h"
#include "common/logging.h"
#include "common/range_sets.h"
#include "common/range_sets.inc"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "common/string_util.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/debugger/det_log.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/kernel/k_page_table.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_readable_event.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/nvdrv.h"
#include "core/hle/service/nvdrv_types.h"
#include "core/hle/service/nvnflinger.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/xspe/eglantine.h"
#include "core/hle/service/xspe/nns.h"
#include "core/hle/service/xspe/nv.h"
#include "core/memory.h"
#include "core/perf_stats.h"
#include "core/savestate/enabled.h"
#include "frontend_common/firmware_manager.h"
#include "video_core/control.h"
#include "video_core/gpu.h"
#include "video_core/host1x/host1x.h"
#include "video_core/memory_manager.h"
#include "video_core/nx2.h"
#include "video_core/nx2_gpu_latency.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_base.h"

namespace Service::Nvidia {

EventInterface::EventInterface(Module& module_) : module{module_}, guard{}, on_signal{} {}

EventInterface::~EventInterface() = default;

Kernel::KEvent* EventInterface::CreateEvent(std::string name) {
    Kernel::KEvent* new_event = module.service_context.CreateEvent(std::move(name));
    return new_event;
}

void EventInterface::FreeEvent(Kernel::KEvent* event) {
    module.service_context.CloseEvent(event);
}

class NVGEM_C final : public ServiceFramework<NVGEM_C> {
public:
    explicit NVGEM_C(Core::System& system_);
};

class NVGEM_CD final : public ServiceFramework<NVGEM_CD> {
public:
    explicit NVGEM_CD(Core::System& system_);
};

class NVDBG_D final : public ServiceFramework<NVDBG_D> {
public:
    explicit NVDBG_D(Core::System& system_);
};

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);
    auto module = std::make_shared<Module>(system);
    server_manager->RegisterNamedService("nvdrv", std::make_shared<NVDRV>(system, module, "nvdrv"));

    const auto NvdrvInterfaceFactoryForApplets = [&, module] {
        return std::make_shared<NVDRV>(system, module, "nvdrv:a");
    };

    server_manager->RegisterNamedService("nvdrv:a", NvdrvInterfaceFactoryForApplets);
    server_manager->RegisterNamedService("nvdrv:s", std::make_shared<NVDRV>(system, module, "nvdrv:s"));
    server_manager->RegisterNamedService("nvdrv:t", std::make_shared<NVDRV>(system, module, "nvdrv:t"));
    server_manager->RegisterNamedService("nvmemp", std::make_shared<NVMEMP>(system));
    server_manager->RegisterNamedService("nvgem:c", std::make_shared<NVGEM_C>(system));
    server_manager->RegisterNamedService("nvgem:cd", std::make_shared<NVGEM_CD>(system));
    if (FirmwareManager::GetFirmwareVersion(system).first.major >= 10) {
        server_manager->RegisterNamedService("nvdbg:d", std::make_shared<NVDBG_D>(system));
    }
    ServerManager::RunServer(std::move(server_manager));
}

Module::Module(Core::System& system)
    : container{system.Host1x()}, service_context{system, "nvdrv"}, events_interface{*this} {
    Devices::Nx2GpuMemoryRegistry::Get().Reset();
    Tegra::Nx2ClearSemaphoreRegions();
    Tegra::Nx2ClearSparseRegions();
    Tegra::Nx2ClearGpuWrittenPages();
    Tegra::Nx2ClearAsyncReports();
    Devices::g_nx2_driver = false;
    Tegra::g_nx2_ampere = false;
    Core::g_nx2_present_count = 0;
    VideoCommon::Nx2GpuLatency::Reset();
    nx2_stub_builder = [this, &system](DeviceFD fd, const std::string& name) {
        auto device = std::make_shared<Devices::nx2_stub_device>(system, name);
        open_files.emplace(fd, device);
        return std::static_pointer_cast<Devices::nvdevice>(device);
    };
    builders["/dev/nvhost-as-gpu"] = [this, &system](DeviceFD fd) {
        auto device = std::make_shared<Devices::nvhost_as_gpu>(system, *this, container);
        return open_files.emplace(fd, std::move(device)).first;
    };
    builders["/dev/nvhost-gpu"] = [this, &system](DeviceFD fd) {
        auto device = std::make_shared<Devices::nvhost_gpu>(system, events_interface, container);
        return open_files.emplace(fd, std::move(device)).first;
    };
    builders["/dev/nvhost-ctrl-gpu"] = [this, &system](DeviceFD fd) {
        auto device = std::make_shared<Devices::nvhost_ctrl_gpu>(system, events_interface);
        return open_files.emplace(fd, std::move(device)).first;
    };
    builders["/dev/nvmap"] = [this, &system](DeviceFD fd) {
        auto device = std::make_shared<Devices::nvmap>(system, container);
        return open_files.emplace(fd, std::move(device)).first;
    };
    builders["/dev/nvdisp_disp0"] = [this, &system](DeviceFD fd) {
        auto device = std::make_shared<Devices::nvdisp_disp0>(system, container);
        return open_files.emplace(fd, std::move(device)).first;
    };
    builders["/dev/nvhost-ctrl"] = [this, &system](DeviceFD fd) {
        auto device = std::make_shared<Devices::nvhost_ctrl>(system, events_interface, container);
        return open_files.emplace(fd, std::move(device)).first;
    };
    builders["/dev/nvhost-nvdec"] = [this, &system](DeviceFD fd) {
        auto device = std::make_shared<Devices::nvhost_nvdec>(system, container);
        return open_files.emplace(fd, std::move(device)).first;
    };
    builders["/dev/nvhost-nvjpg"] = [this, &system](DeviceFD fd) {
        auto device = std::make_shared<Devices::nvhost_nvjpg>(system);
        return open_files.emplace(fd, std::move(device)).first;
    };
    builders["/dev/nvhost-vic"] = [this, &system](DeviceFD fd) {
        auto device = std::make_shared<Devices::nvhost_vic>(system, container);
        return open_files.emplace(fd, std::move(device)).first;
    };
}

Module::~Module() {}

namespace {
JournalDevice JournalDeviceOf(const ::Common::unordered_map<DeviceFD, JournalDevice>& devices,
                              DeviceFD fd) {
    const auto it = devices.find(fd);
    return it != devices.end() ? it->second : JournalDevice::Other;
}
}

bool Module::ReplayIoctlJournal(std::span<const IoctlJournal::Entry> entries, std::string& error) {
    const auto read_u32 = [](const std::vector<u8>& bytes, size_t offset) {
        u32 value{};
        if (offset + sizeof(value) <= bytes.size()) {
            std::memcpy(&value, bytes.data() + offset, sizeof(value));
        }
        return value;
    };
    const auto read_u64 = [](const std::vector<u8>& bytes, size_t offset) {
        u64 value{};
        if (offset + sizeof(value) <= bytes.size()) {
            std::memcpy(&value, bytes.data() + offset, sizeof(value));
        }
        return value;
    };
    for (size_t index = 0; index < entries.size(); ++index) {
        const auto& entry = entries[index];
        const auto device = static_cast<JournalDevice>(entry.device);
        DeviceFD fd = entry.fd;
        if (fd < 0 && device == JournalDevice::Nvmap) {
            std::scoped_lock lk{journal_devices_mutex};
            for (const auto& [open_fd, kind] : journal_devices) {
                if (kind == JournalDevice::Nvmap) {
                    fd = open_fd;
                    break;
                }
            }
        }
        if (GetJournalDevice(fd) != device) {
            error = fmt::format("entry {}: fd {} is not open as device kind {}", index, entry.fd,
                                entry.device);
            return false;
        }
        Ioctl command{};
        command.raw = entry.command;
        if (!IoctlJournal::IsRecordable(device, command, entry.kind)) {
            error = fmt::format("entry {}: fd {} ioctl {:08X} is not one the journal records",
                                index, entry.fd, entry.command);
            return false;
        }
        if ((entry.kind != 3 && entry.inline_output_size != 0) ||
            entry.inline_output_size > IoctlJournal::MaxInlineOutputSize) {
            error = fmt::format("entry {}: invalid inline output size {}", index,
                                entry.inline_output_size);
            return false;
        }
        const bool nvmap_create = device == JournalDevice::Nvmap && command.group == 0x1 &&
                                  command.cmd == 0x1;
        if (nvmap_create) {
            const u32 handle = read_u32(entry.output, 4);
            auto& nvmap = container.GetNvMapFile();
            if (nvmap.GetHandle(handle)) {
                error = fmt::format("entry {}: nvmap handle {:#x} already exists", index, handle);
                return false;
            }
            nvmap.SetNextHandleIdForSaveState(handle);
        }
        if (device == JournalDevice::AsGpu && command.group == 'A' &&
            (command.cmd == 0x2 || command.cmd == 0x6)) {
            const u32 flags = read_u32(entry.input, command.cmd == 0x2 ? 8 : 0);
            const bool fixed = (flags & 1) != 0;
            const bool remap = command.cmd == 0x6 && (flags & (1u << 8)) != 0;
            if (!fixed && !remap) {
                const u64 offset = read_u64(entry.output, command.cmd == 0x2 ? 16 : 32);
                GetDevice<Devices::nvhost_as_gpu>(fd)->ForceNextOffsetForSaveState(offset);
            }
        }
        if (device == JournalDevice::AsGpu && entry.kind == 1 && command.group == 'A' &&
            command.cmd == 0x1) {
            const s32 channel_fd = static_cast<s32>(read_u32(entry.input, 0));
            if (GetJournalDevice(channel_fd) != JournalDevice::Gpu) {
                LOG_WARNING(Service_NVDRV,
                            "Save state: nvdrv journal entry {} binds fd {} to an address space, "
                            "but that channel was closed before the save; skipped",
                            index, channel_fd);
                continue;
            }
        }
        std::vector<u8> output(entry.output);
        std::vector<u8> inline_output(entry.inline_output_size);
        NvResult result{};
        switch (entry.kind) {
        case 1:
            result = Ioctl1(fd, command, entry.input, output);
            break;
        case 2:
            result = Ioctl2(fd, command, entry.input, entry.inline_input, output);
            break;
        case 3:
            result = Ioctl3(fd, command, entry.input, output, inline_output);
            break;
        default:
            error = fmt::format("entry {}: bad ioctl variant {}", index, entry.kind);
            return false;
        }
        if (device == JournalDevice::AsGpu) {
            GetDevice<Devices::nvhost_as_gpu>(fd)->ForceNextOffsetForSaveState(std::nullopt);
        }
        if (result != NvResult::Success) {
            error = fmt::format("entry {}: fd {} ioctl {:08X} returned {}", index, fd,
                                entry.command, static_cast<u32>(result));
            return false;
        }
        if (entry.compare_output != 0 && output != entry.output) {
            error = fmt::format("entry {}: fd {} ioctl {:08X} gave a different output than saved",
                                index, fd, entry.command);
            return false;
        }
    }
    return true;
}

JournalDevice Module::JournalKind(DeviceFD fd) const {
    std::scoped_lock lk{journal_devices_mutex};
    return JournalDeviceOf(journal_devices, fd);
}

std::optional<JournalDevice> Module::GetJournalDevice(DeviceFD fd) const {
    if (!open_files.contains(fd)) {
        return std::nullopt;
    }
    return JournalKind(fd);
}

bool Module::HasOpenJournalDevice(JournalDevice device) const {
    std::scoped_lock lk{journal_devices_mutex};
    for (const auto& [fd, kind] : journal_devices) {
        if (kind == device && open_files.contains(fd)) {
            return true;
        }
    }
    return false;
}

NvResult Module::VerifyFD(DeviceFD fd) const {
    if (fd < 0) {
        LOG_ERROR(Service_NVDRV, "Invalid DeviceFD={}!", fd);
        return NvResult::InvalidState;
    }

    if (open_files.find(fd) == open_files.end()) {
        LOG_ERROR(Service_NVDRV, "Could not find DeviceFD={}!", fd);
        return NvResult::NotImplemented;
    }

    return NvResult::Success;
}

DeviceFD Module::Open(const std::string& device_name, NvCore::SessionId session_id) {
    auto it = builders.find(device_name);
    if (it == builders.end() && device_name.starts_with("/dev/nvhost-")) {
        LOG_WARNING(Service_NVDRV, "Opening unknown device {} as a Switch 2 stub", device_name);
        const DeviceFD fd = next_fd++;
        auto device = nx2_stub_builder(fd, device_name);
        if (Core::SaveState::Enabled()) {
            std::scoped_lock lk{journal_devices_mutex};
            journal_devices[fd] = JournalDevice::Stub;
        }
        device->OnOpen(session_id, fd);
        return fd;
    }
    if (it == builders.end()) {
        LOG_ERROR(Service_NVDRV, "Trying to open unknown device {}", device_name);
        return INVALID_NVDRV_FD;
    }

    const DeviceFD fd = next_fd++;
    auto& builder = it->second;
    auto device = builder(fd)->second;
    if (Core::SaveState::Enabled()) {
        std::scoped_lock lk{journal_devices_mutex};
        journal_devices[fd] = IoctlJournal::DeviceFor(device_name);
    }

    device->OnOpen(session_id, fd);

    return fd;
}

NvResult Module::Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                        std::span<u8> output) {
    if (fd < 0) {
        LOG_ERROR(Service_NVDRV, "Invalid DeviceFD={}!", fd);
        return NvResult::InvalidState;
    }

    const auto itr = open_files.find(fd);

    if (itr == open_files.end()) {
        LOG_ERROR(Service_NVDRV, "Could not find DeviceFD={}!", fd);
        return NvResult::NotImplemented;
    }

    const NvResult result = itr->second->Ioctl1(fd, command, input, output);
    if (Core::SaveState::Enabled()) {
        journal.Record(fd, JournalKind(fd), command, 1, input, {}, output, 0, result);
    }
    return result;
}

NvResult Module::Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                        std::span<const u8> inline_input, std::span<u8> output) {
    if (fd < 0) {
        LOG_ERROR(Service_NVDRV, "Invalid DeviceFD={}!", fd);
        return NvResult::InvalidState;
    }

    const auto itr = open_files.find(fd);

    if (itr == open_files.end()) {
        LOG_ERROR(Service_NVDRV, "Could not find DeviceFD={}!", fd);
        return NvResult::NotImplemented;
    }

    const NvResult result = itr->second->Ioctl2(fd, command, input, inline_input, output);
    if (Core::SaveState::Enabled()) {
        journal.Record(fd, JournalKind(fd), command, 2, input, inline_input, output, 0, result);
    }
    return result;
}

NvResult Module::Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input, std::span<u8> output,
                        std::span<u8> inline_output) {
    if (fd < 0) {
        LOG_ERROR(Service_NVDRV, "Invalid DeviceFD={}!", fd);
        return NvResult::InvalidState;
    }

    const auto itr = open_files.find(fd);

    if (itr == open_files.end()) {
        LOG_ERROR(Service_NVDRV, "Could not find DeviceFD={}!", fd);
        return NvResult::NotImplemented;
    }

    const NvResult result = itr->second->Ioctl3(fd, command, input, output, inline_output);
    if (Core::SaveState::Enabled()) {
        journal.Record(fd, JournalKind(fd), command, 3, input, {}, output, inline_output.size(), result);
    }
    return result;
}

NvResult Module::Close(DeviceFD fd) {
    if (fd < 0) {
        LOG_ERROR(Service_NVDRV, "Invalid DeviceFD={}!", fd);
        return NvResult::InvalidState;
    }

    const auto itr = open_files.find(fd);

    if (itr == open_files.end()) {
        LOG_ERROR(Service_NVDRV, "Could not find DeviceFD={}!", fd);
        return NvResult::NotImplemented;
    }

    itr->second->OnClose(fd);
    if (Core::SaveState::Enabled()) {
        journal.OnClose(fd, JournalKind(fd));
        std::scoped_lock lk{journal_devices_mutex};
        journal_devices.erase(fd);
    }

    open_files.erase(itr);

    return NvResult::Success;
}

NvResult Module::QueryEvent(DeviceFD fd, u32 event_id, Kernel::KEvent*& event) {
    if (fd < 0) {
        LOG_ERROR(Service_NVDRV, "Invalid DeviceFD={}!", fd);
        return NvResult::InvalidState;
    }

    const auto itr = open_files.find(fd);

    if (itr == open_files.end()) {
        LOG_ERROR(Service_NVDRV, "Could not find DeviceFD={}!", fd);
        return NvResult::NotImplemented;
    }

    event = itr->second->QueryEvent(event_id);
    if (!event) {
        return NvResult::BadParameter;
    }
    return NvResult::Success;
}

}

namespace Service::Nvidia::NvCore {

Session::Session(SessionId id_, Kernel::KProcess* process_, Core::Asid asid_)
    : id{id_}, process{process_}, asid{asid_}, has_preallocated_area{}, mapper{}, is_active{} {}

Session::~Session() = default;

struct ContainerImpl {
    explicit ContainerImpl(Container& core, Tegra::Host1x::Host1x& host1x_)
        : host1x{host1x_}, file{core, host1x_}, manager{host1x_}, device_file_data{} {}
    Tegra::Host1x::Host1x& host1x;
    NvMap file;
    SyncpointManager manager;
    Container::Host1xDeviceFileData device_file_data;
    std::deque<Session> sessions;
    size_t new_ids{};
    std::deque<size_t> id_pool;
    std::mutex session_guard;
};

Container::Container(Tegra::Host1x::Host1x& host1x_) {
    impl = std::make_unique<ContainerImpl>(*this, host1x_);
}

Container::~Container() = default;

SessionId Container::OpenSession(Kernel::KProcess* process) {
    using namespace Common::Literals;

    std::scoped_lock lk(impl->session_guard);
    for (auto& session : impl->sessions) {
        if (!session.is_active) {
            continue;
        }
        if (session.process == process) {
            session.ref_count++;
            return session.id;
        }
    }
    size_t new_id{};
    auto* memory_interface = &process->GetMemory();
    auto& smmu = impl->host1x.MemoryManager();
    auto asid = smmu.RegisterProcess(memory_interface);
    if (!impl->id_pool.empty()) {
        new_id = impl->id_pool.front();
        impl->id_pool.pop_front();
        impl->sessions[new_id] = Session{SessionId{new_id}, process, asid};
    } else {
        new_id = impl->new_ids++;
        impl->sessions.emplace_back(SessionId{new_id}, process, asid);
    }
    auto& session = impl->sessions[new_id];
    session.is_active = true;
    session.ref_count = 1;
    if (process->IsApplication()) {
        auto& page_table = process->GetPageTable().GetBasePageTable();
        auto heap_start = page_table.GetHeapRegionStart();

        Kernel::KProcessAddress cur_addr = heap_start;
        size_t region_size = 0;
        VAddr region_start = 0;
        while (true) {
            Kernel::KMemoryInfo mem_info{};
            Kernel::Svc::PageInfo page_info{};
            R_ASSERT(page_table.QueryInfo(std::addressof(mem_info), std::addressof(page_info),
                                          cur_addr));
            auto svc_mem_info = mem_info.GetSvcMemoryInfo();

            if (svc_mem_info.state == Kernel::Svc::MemoryState::Normal) {
                if (region_start + region_size == svc_mem_info.base_address) {
                    region_size += svc_mem_info.size;
                } else if (svc_mem_info.size > region_size) {
                    region_size = svc_mem_info.size;
                    region_start = svc_mem_info.base_address;
                }
            }

            const uintptr_t next_address = svc_mem_info.base_address + svc_mem_info.size;
            if (next_address <= GetInteger(cur_addr)) {
                break;
            }

            cur_addr = next_address;
        }
        session.has_preallocated_area = false;
        auto start_region = region_size >= 32_MiB ? smmu.Allocate(region_size) : 0;
        if (start_region != 0) {
            session.mapper = std::make_unique<HeapMapper>(region_start, start_region, region_size,
                                                          asid, impl->host1x);
            smmu.TrackContinuity(start_region, region_start, region_size, asid);
            session.has_preallocated_area = true;
            LOG_DEBUG(Debug, "Preallocation created!");
        }
    }
    return SessionId{new_id};
}

void Container::CloseSession(SessionId session_id) {
    std::scoped_lock lk(impl->session_guard);
    auto& session = impl->sessions[session_id.id];
    if (--session.ref_count > 0) {
        return;
    }
    impl->file.UnmapAllHandles(session_id);
    auto& smmu = impl->host1x.MemoryManager();
    if (session.has_preallocated_area) {
        const DAddr region_start = session.mapper->GetRegionStart();
        const size_t region_size = session.mapper->GetRegionSize();
        session.mapper.reset();
        smmu.Free(region_start, region_size);
        session.has_preallocated_area = false;
    }
    session.is_active = false;
    Devices::Nx2GpuMemoryRegistry::Get().ForgetDeviceRanges(session.asid.id);
    smmu.UnregisterProcess(impl->sessions[session_id.id].asid);
    impl->id_pool.emplace_front(session_id.id);
}

Session* Container::GetSession(SessionId session_id) {
    std::atomic_thread_fence(std::memory_order_acquire);
    return &impl->sessions[session_id.id];
}

NvMap& Container::GetNvMapFile() {
    return impl->file;
}

const NvMap& Container::GetNvMapFile() const {
    return impl->file;
}

Container::Host1xDeviceFileData& Container::Host1xDeviceFile() {
    return impl->device_file_data;
}

const Container::Host1xDeviceFileData& Container::Host1xDeviceFile() const {
    return impl->device_file_data;
}

SyncpointManager& Container::GetSyncpointManager() {
    return impl->manager;
}

const SyncpointManager& Container::GetSyncpointManager() const {
    return impl->manager;
}

}

namespace Service::Nvidia::NvCore {

struct HeapMapper::HeapMapperInternal {
    HeapMapperInternal(Tegra::Host1x::Host1x& host1x) : m_device_memory{host1x.MemoryManager()} {}
    ~HeapMapperInternal() = default;

    Common::RangeSet<VAddr> m_temporary_set;
    Common::OverlapRangeSet<VAddr> m_mapped_ranges;
    Tegra::MaxwellDeviceMemoryManager& m_device_memory;
    std::mutex m_guard;
};

HeapMapper::HeapMapper(VAddr start_vaddress, DAddr start_daddress, size_t size, Core::Asid asid,
                       Tegra::Host1x::Host1x& host1x)
    : m_vaddress{start_vaddress}, m_daddress{start_daddress}, m_size{size}, m_asid{asid} {
    m_internal = std::make_unique<HeapMapperInternal>(host1x);
}

HeapMapper::~HeapMapper() {
    m_internal->m_mapped_ranges.ForEach([this](VAddr start_addr, VAddr end_addr, s32 count) {
        const size_t sub_size = end_addr - start_addr;
        const size_t offset = start_addr - m_vaddress;
        m_internal->m_device_memory.Unmap(m_daddress + offset, sub_size);
    });
}

DAddr HeapMapper::Map(VAddr start, size_t size) {
    std::scoped_lock lk(m_internal->m_guard);
    m_internal->m_temporary_set.Clear();
    m_internal->m_temporary_set.Add(start, size);

    m_internal->m_mapped_ranges.ForEachInRange(
        start, size, [this](VAddr start_addr, VAddr end_addr, s32) {
            m_internal->m_temporary_set.Subtract(start_addr, end_addr - start_addr);
        });

    m_internal->m_temporary_set.ForEach([this](VAddr start_addr, VAddr end_addr) {
        const size_t sub_size = end_addr - start_addr;
        const size_t offset = start_addr - m_vaddress;
        m_internal->m_device_memory.Map(m_daddress + offset, m_vaddress + offset, sub_size, m_asid);
    });

    m_internal->m_mapped_ranges.Add(start, size);
    m_internal->m_temporary_set.Clear();
    return m_daddress + static_cast<DAddr>(start - m_vaddress);
}

void HeapMapper::Unmap(VAddr start, size_t size) {
    std::scoped_lock lk(m_internal->m_guard);

    m_internal->m_mapped_ranges.Subtract(start, size, [this](VAddr start_addr, VAddr end_addr) {
        const size_t sub_size = end_addr - start_addr;
        const size_t offset = start_addr - m_vaddress;
        m_internal->m_device_memory.Unmap(m_daddress + offset, sub_size);
    });
}

}

using Core::Memory::YUZU_PAGESIZE;
constexpr size_t BIG_PAGE_SIZE = YUZU_PAGESIZE * 16;

namespace Service::Nvidia::NvCore {
NvMap::Handle::Handle(u64 size_, Id id_)
    : size(size_), aligned_size(size), orig_size(size), id(id_) {
    flags.raw = 0;
}

NvResult NvMap::Handle::Alloc(Flags pFlags, u32 pAlign, u8 pKind, u64 pAddress,
                              NvCore::SessionId pSessionId) {
    std::scoped_lock lock(mutex);
    if (allocated) {
        return NvResult::AccessDenied;
    }

    flags = pFlags;
    kind = pKind;
    align = pAlign < YUZU_PAGESIZE ? YUZU_PAGESIZE : pAlign;
    session_id = pSessionId;

    if (pAddress) {
        flags.keep_uncached_after_free.Assign(0);
    } else {
        LOG_CRITICAL(Service_NVDRV,
                     "Mapping nvmap handles without a CPU side address is unimplemented!");
    }

    size = Common::AlignUp(size, YUZU_PAGESIZE);
    aligned_size = Common::AlignUp(size, align);
    address = pAddress;
    allocated = true;

    return NvResult::Success;
}

NvResult NvMap::Handle::Duplicate(bool internal_session) {
    std::scoped_lock lock(mutex);
    if (!allocated) [[unlikely]] {
        return NvResult::BadValue;
    }

    if (internal_session) {
        internal_dupes++;
    } else {
        dupes++;
    }

    return NvResult::Success;
}

NvMap::NvMap(Container& core_, Tegra::Host1x::Host1x& host1x_) : host1x{host1x_}, core{core_} {}

void NvMap::AddHandle(std::shared_ptr<Handle> handle_description) {
    std::scoped_lock lock(handles_lock);

    handles.emplace(handle_description->id, std::move(handle_description));
}

void NvMap::UnmapHandle(Handle& handle_description) {
    if (handle_description.unmap_queue_entry) {
        unmap_queue.erase(*handle_description.unmap_queue_entry);
        handle_description.unmap_queue_entry.reset();
    }

    if (handle_description.pin_virt_address) {
        host1x.gmmu_manager.Unmap(static_cast<GPUVAddr>(handle_description.pin_virt_address),
                            handle_description.aligned_size);
        host1x.Allocator().Free(handle_description.pin_virt_address,
                                static_cast<u32>(handle_description.aligned_size));
        handle_description.pin_virt_address = 0;
    }

    const size_t map_size = handle_description.aligned_size;
    if (!handle_description.in_heap) {
        auto& smmu = host1x.MemoryManager();
        size_t aligned_up = Common::AlignUp(map_size, BIG_PAGE_SIZE);
        smmu.Unmap(handle_description.d_address, map_size);
        smmu.Free(handle_description.d_address, static_cast<size_t>(aligned_up));
        handle_description.d_address = 0;
        return;
    }
    const VAddr vaddress = handle_description.address;
    auto* session = core.GetSession(handle_description.session_id);
    session->mapper->Unmap(vaddress, map_size);
    handle_description.d_address = 0;
    handle_description.in_heap = false;
}

bool NvMap::TryRemoveHandle(const Handle& handle_description) {
    if (handle_description.dupes == 0 && handle_description.internal_dupes == 0) {
        std::scoped_lock lock(handles_lock);

        auto it{handles.find(handle_description.id)};
        if (it != handles.end()) {
            handles.erase(it);
        }

        return true;
    } else {
        return false;
    }
}

NvResult NvMap::CreateHandle(u64 size, std::shared_ptr<NvMap::Handle>& result_out) {
    if (!size) [[unlikely]] {
        return NvResult::BadValue;
    }

    u32 id{next_handle_id.fetch_add(HandleIdIncrement, std::memory_order_relaxed)};
    auto handle_description{std::make_shared<Handle>(size, id)};
    AddHandle(handle_description);

    result_out = handle_description;
    return NvResult::Success;
}

std::shared_ptr<NvMap::Handle> NvMap::GetHandle(Handle::Id handle) {
    std::scoped_lock lock(handles_lock);
    const auto entry = handles.find(handle);
    return entry != handles.end() ? entry->second : nullptr;
}

DAddr NvMap::GetHandleAddress(Handle::Id handle) {
    std::scoped_lock lock(handles_lock);
    const auto entry = handles.find(handle);
    return entry != handles.end() ? entry->second->d_address : 0;
}

DAddr NvMap::PinHandle(NvMap::Handle::Id handle, bool low_area_pin) {
    auto handle_description{GetHandle(handle)};
    if (!handle_description) [[unlikely]] {
        return 0;
    }

    std::scoped_lock lock(handle_description->mutex);
    const auto map_low_area = [&] {
        if (handle_description->pin_virt_address == 0) {
            u32 address = host1x.Allocator().Allocate(u32(handle_description->aligned_size));
            host1x.gmmu_manager.Map(GPUVAddr(address), handle_description->d_address, handle_description->aligned_size);
            handle_description->pin_virt_address = address;
        }
    };
    if (!handle_description->pins) {
        {
            std::scoped_lock queueLock(unmap_queue_lock);
            if (handle_description->unmap_queue_entry) {
                unmap_queue.erase(*handle_description->unmap_queue_entry);
                handle_description->unmap_queue_entry.reset();

                if (low_area_pin) {
                    map_low_area();
                    handle_description->pins++;
                    return static_cast<DAddr>(handle_description->pin_virt_address);
                }

                handle_description->pins++;
                return handle_description->d_address;
            }
        }

        using namespace std::placeholders;
        DAddr address{};
        auto& smmu = host1x.MemoryManager();
        auto* session = core.GetSession(handle_description->session_id);
        const VAddr vaddress = handle_description->address;
        const size_t map_size = handle_description->aligned_size;
        if (session->has_preallocated_area && session->mapper->IsInBounds(vaddress, map_size)) {
            handle_description->d_address = session->mapper->Map(vaddress, map_size);
            handle_description->in_heap = true;
        } else {
            size_t aligned_up = Common::AlignUp(map_size, BIG_PAGE_SIZE);
            while ((address = smmu.Allocate(aligned_up)) == 0) {
                std::scoped_lock queueLock(unmap_queue_lock);
                if (auto freeHandleDesc{unmap_queue.front()}) {
                    std::scoped_lock freeLock(freeHandleDesc->mutex);
                    if (handle_description->d_address)
                        UnmapHandle(*freeHandleDesc);
                } else {
                    LOG_CRITICAL(Service_NVDRV, "Ran out of SMMU address space!");
                }
            }

            handle_description->d_address = address;
            smmu.Map(address, vaddress, map_size, session->asid, true);
            handle_description->in_heap = false;
        }
    }

    if (low_area_pin) {
        map_low_area();
    }

    handle_description->pins++;
    if (low_area_pin) {
        return static_cast<DAddr>(handle_description->pin_virt_address);
    }
    return handle_description->d_address;
}

void NvMap::UnpinHandle(Handle::Id handle) {
    auto handle_description{GetHandle(handle)};
    if (!handle_description) {
        return;
    }

    std::scoped_lock lock(handle_description->mutex);
    const auto result = handle_description->DropPin();
    if (result == Handle::UnpinResult::Imbalanced) {
        LOG_WARNING(Service_NVDRV, "Pin count imbalance detected!");
    } else if (result == Handle::UnpinResult::LastPin) {
        std::scoped_lock queueLock(unmap_queue_lock);

        unmap_queue.push_back(handle_description);
        handle_description->unmap_queue_entry = std::prev(unmap_queue.end());
    }
}

void NvMap::DuplicateHandle(Handle::Id handle, bool internal_session) {
    auto handle_description{GetHandle(handle)};
    if (!handle_description) {
        LOG_CRITICAL(Service_NVDRV, "Unregistered handle!");
        return;
    }

    auto result = handle_description->Duplicate(internal_session);
    if (result != NvResult::Success) {
        LOG_CRITICAL(Service_NVDRV, "Could not duplicate handle!");
    }
}

std::optional<NvMap::FreeInfo> NvMap::FreeHandle(Handle::Id handle, bool internal_session) {
    std::weak_ptr<Handle> hWeak{GetHandle(handle)};
    FreeInfo freeInfo;

    if (auto handle_description = hWeak.lock()) {
        std::scoped_lock lock(handle_description->mutex);

        if (internal_session) {
            if (--handle_description->internal_dupes < 0)
                LOG_WARNING(Service_NVDRV, "Internal duplicate count imbalance detected!");
        } else {
            if (--handle_description->dupes < 0) {
                LOG_WARNING(Service_NVDRV, "User duplicate count imbalance detected!");
            } else if (handle_description->dupes == 0) {
                if (handle_description->d_address) {
                    std::scoped_lock queueLock(unmap_queue_lock);
                    UnmapHandle(*handle_description);
                }

                handle_description->pins = 0;
            }
        }

        if (TryRemoveHandle(*handle_description)) {
            LOG_DEBUG(Service_NVDRV, "Removed nvmap handle: {}", handle);
        } else {
            LOG_DEBUG(Service_NVDRV,
                      "Tried to free nvmap handle: {} but didn't as it still has duplicates",
                      handle);
        }

        freeInfo = {
            .address = handle_description->address,
            .size = handle_description->size,
            .was_uncached = handle_description->flags.map_uncached.Value() != 0,
            .can_unlock = true,
        };
    } else {
        return std::nullopt;
    }

    if (!hWeak.expired()) {
        LOG_DEBUG(Service_NVDRV, "nvmap handle: {} wasn't freed as it is still in use", handle);
        freeInfo.can_unlock = false;
    }

    return freeInfo;
}

void NvMap::UnmapAllHandles(NvCore::SessionId session_id) {
    auto handles_copy = [&] {
        std::scoped_lock lk{handles_lock};
        return handles;
    }();

    for (auto& [id, handle] : handles_copy) {
        {
            std::scoped_lock lk{handle->mutex};
            if (handle->session_id.id != session_id.id || handle->dupes <= 0) {
                continue;
            }
        }
        FreeHandle(id, false);
    }
}

}

namespace Service::Nvidia::NvCore {

SyncpointManager::SyncpointManager(Tegra::Host1x::Host1x& host1x_) : host1x{host1x_} {
    constexpr u32 VBlank0SyncpointId{26};
    constexpr u32 VBlank1SyncpointId{27};

    ReserveSyncpoint(VBlank0SyncpointId, true);
    ReserveSyncpoint(VBlank1SyncpointId, true);

    for (u32 syncpoint_id : channel_syncpoints) {
        if (syncpoint_id) {
            ReserveSyncpoint(syncpoint_id, false);
        }
    }
}

SyncpointManager::~SyncpointManager() = default;

u32 SyncpointManager::ReserveSyncpoint(u32 id, bool client_managed) {
    auto& syncpoint = syncpoints.at(id);

    if (syncpoint.reserved) {
        ASSERT_MSG(false, "Requested syncpoint is in use");
        return 0;
    }

    syncpoint.reserved = true;
    syncpoint.interface_managed = client_managed;

    return id;
}

u32 SyncpointManager::FindFreeSyncpoint() {
    for (u32 i{1}; i < syncpoints.size(); i++) {
        if (!syncpoints[i].reserved) {
            return i;
        }
    }
    ASSERT_MSG(false, "Failed to find a free syncpoint!");
    return 0;
}

u32 SyncpointManager::AllocateSyncpoint(bool client_managed) {
    std::lock_guard lock(reservation_lock);
    return ReserveSyncpoint(FindFreeSyncpoint(), client_managed);
}

void SyncpointManager::FreeSyncpoint(u32 id) {
    std::lock_guard lock(reservation_lock);
    auto& syncpoint = syncpoints.at(id);
    ASSERT(syncpoint.reserved);
    syncpoint.reserved = false;
}

bool SyncpointManager::IsSyncpointAllocated(u32 id) const {
    return (id < SyncpointCount) && syncpoints[id].reserved;
}

bool SyncpointManager::HasSyncpointExpired(u32 id, u32 threshold) const {
    const SyncpointInfo& syncpoint{syncpoints.at(id)};

    if (!syncpoint.reserved) {
        ASSERT(false);
        return false;
    }

    if (syncpoint.interface_managed) {
        return static_cast<s32>(syncpoint.counter_min - threshold) >= 0;
    } else {
        return (syncpoint.counter_max - threshold) >= (syncpoint.counter_min - threshold);
    }
}

u32 SyncpointManager::IncrementSyncpointMaxExt(u32 id, u32 amount) {
    auto& syncpoint = syncpoints.at(id);

    if (!syncpoint.reserved) {
        ASSERT(false);
        return 0;
    }

    return syncpoint.counter_max += amount;
}

u32 SyncpointManager::ReadSyncpointMinValue(u32 id) {
    auto& syncpoint = syncpoints.at(id);

    if (!syncpoint.reserved) {
        ASSERT(false);
        return 0;
    }

    return syncpoint.counter_min;
}

u32 SyncpointManager::UpdateMin(u32 id) {
    auto& syncpoint = syncpoints.at(id);

    if (!syncpoint.reserved) {
        ASSERT(false);
        return 0;
    }

    syncpoint.counter_min = host1x.GetSyncpointManager().GetHostSyncpointValue(id);
    return syncpoint.counter_min;
}

std::array<SyncpointManager::SavedSyncpoint, SyncpointManager::NumSyncpoints>
SyncpointManager::CaptureTable() {
    std::lock_guard lock(reservation_lock);
    std::array<SavedSyncpoint, NumSyncpoints> table{};
    for (std::size_t i = 0; i < NumSyncpoints; ++i) {
        table[i] = SavedSyncpoint{
            .counter_min = syncpoints[i].counter_min.load(),
            .counter_max = syncpoints[i].counter_max.load(),
            .interface_managed = static_cast<u8>(syncpoints[i].interface_managed ? 1 : 0),
            .reserved = static_cast<u8>(syncpoints[i].reserved ? 1 : 0),
            .pad = {},
        };
    }
    return table;
}

void SyncpointManager::RestoreTable(const std::array<SavedSyncpoint, NumSyncpoints>& table) {
    std::lock_guard lock(reservation_lock);
    for (std::size_t i = 0; i < NumSyncpoints; ++i) {
        syncpoints[i].counter_min = table[i].counter_min;
        syncpoints[i].counter_max = table[i].counter_max;
        syncpoints[i].interface_managed = table[i].interface_managed != 0;
        syncpoints[i].reserved = table[i].reserved != 0;
    }
}

NvFence SyncpointManager::GetSyncpointFence(u32 id) {
    auto& syncpoint = syncpoints.at(id);

    if (!syncpoint.reserved) {
        ASSERT(false);
        return NvFence{};
    }

    return {
        .id = static_cast<s32>(id),
        .value = syncpoint.counter_max,
    };
}

}

namespace Service::Nvidia::Devices {

namespace {

Tegra::BlendMode ConvertBlending(Service::Nvnflinger::LayerBlending blending) {
    switch (blending) {
    case Service::Nvnflinger::LayerBlending::None:
    default:
        return Tegra::BlendMode::Opaque;
    case Service::Nvnflinger::LayerBlending::Premultiplied:
        return Tegra::BlendMode::Premultiplied;
    case Service::Nvnflinger::LayerBlending::Coverage:
        return Tegra::BlendMode::Coverage;
    }
}

}

nvdisp_disp0::nvdisp_disp0(Core::System& system_, NvCore::Container& core)
    : nvdevice{system_}, container{core}, nvmap{core.GetNvMapFile()} {}
nvdisp_disp0::~nvdisp_disp0() = default;

NvResult nvdisp_disp0::Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                              std::span<u8> output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvdisp_disp0::Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                              std::span<const u8> inline_input, std::span<u8> output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvdisp_disp0::Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input,
                              std::span<u8> output, std::span<u8> inline_output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

void nvdisp_disp0::OnOpen(NvCore::SessionId session_id, DeviceFD fd) {}
void nvdisp_disp0::OnClose(DeviceFD fd) {}

void nvdisp_disp0::Composite(std::span<const Nvnflinger::HwcLayer> sorted_layers) {
    std::vector<Tegra::FramebufferConfig> output_layers;
    std::vector<Service::Nvidia::NvFence> output_fences;
    output_layers.reserve(sorted_layers.size());
    output_fences.reserve(sorted_layers.size());

    for (auto& layer : sorted_layers) {
        output_layers.emplace_back(Tegra::FramebufferConfig{
            .address = nvmap.GetHandleAddress(layer.buffer_handle),
            .offset = layer.offset,
            .width = layer.width,
            .height = layer.height,
            .stride = layer.stride,
            .pixel_format = layer.format,
            .transform_flags = layer.transform,
            .crop_rect = layer.crop_rect,
            .blending = ConvertBlending(layer.blending),
            .layer_stack_mask = layer.layer_stack_mask,
        });

        for (size_t i = 0; i < layer.acquire_fence.num_fences; i++) {
            if (layer.acquire_fence.fences[i].id >= 0) {
                output_fences.push_back(layer.acquire_fence.fences[i]);
            }
        }
    }

    system.GPU().RequestComposite(std::move(output_layers), std::move(output_fences));
    Common::FrameStats::NoteGuestPresent(std::chrono::steady_clock::now());
    Common::ADPF::ReportFrameInterval();
    system.GetPerfStats().EndSystemFrame();
    system.GetPerfStats().BeginSystemFrame();
}

void nvdisp_disp0::WaitForComposite() {
    system.GPU().WaitForComposite();
}

Kernel::KEvent* nvdisp_disp0::QueryEvent(u32 event_id) {
    LOG_CRITICAL(Service_NVDRV, "Unknown DISP Event {}", event_id);
    return nullptr;
}

}

namespace Service::Nvidia::Devices {

nvhost_as_gpu::nvhost_as_gpu(Core::System& system_, Module& module_, NvCore::Container& core)
    : nvdevice{system_}, module{module_}, container{core}, nvmap{core.GetNvMapFile()}, vm{},
      gmmu{} {}

nvhost_as_gpu::~nvhost_as_gpu() {
    Nx2GpuMemoryRegistry::Get().RemoveListener(this);
    for (const auto& [key, range] : nx2_device_ranges) {
        if (range.shared) {
            Nx2GpuMemoryRegistry::Get().ReleaseDeviceRange(range.asid, key.first, key.second);
        }
    }
}

NvResult nvhost_as_gpu::Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                               std::span<u8> output) {
    switch (command.group) {
    case 'A':
        switch (command.cmd) {
        case 0x1:
            return WrapFixed(this, &nvhost_as_gpu::BindChannel, input, output);
        case 0x2:
            return WrapFixed(this, &nvhost_as_gpu::AllocateSpace, input, output);
        case 0x3:
            return WrapFixed(this, &nvhost_as_gpu::FreeSpace, input, output);
        case 0x5:
            return WrapFixed(this, &nvhost_as_gpu::UnmapBuffer, input, output);
        case 0x6:
            return WrapFixed(this, &nvhost_as_gpu::MapBufferEx, input, output);
        case 0x8:
            return WrapFixed(this, &nvhost_as_gpu::GetVARegions1, input, output);
        case 0x9: {
            const auto result = WrapFixed(this, &nvhost_as_gpu::AllocAsEx, input, output);
            if (result == NvResult::Success && g_nx2_driver) {
                if (!Nx2GpuMemoryRegistry::Get().AddListener(
                        this,
                        [this](u64 gpu_address, u64 cpu_address, u64 size) {
                            return Nx2Map(gpu_address, cpu_address, size);
                        },
                        [this](u64 gpu_address, u64 size) { Nx2Unmap(gpu_address, size); },
                        [this](u64 cpu_address, u64 size) { Nx2Release(cpu_address, size); },
                        [this](u64 gpu_address, u64 size, bool create) {
                            return Nx2Sparse(gpu_address, size, create);
                        },
                        [this](u64 gpu_address, u64 cpu_address, u64 size) {
                            return Nx2BackSparse(gpu_address, cpu_address, size);
                        },
                        [this](u64 gpu_address, u64 cpu_address, u64 size) {
                            return Nx2SparseTile(gpu_address, cpu_address, size);
                        }) &&
                    Core::SaveState::Enabled()) {
                    RollbackNx2Init();
                    return NvResult::MemoryMapFailed;
                }
            }
            return result;
        }
        case 0xb:
            if (g_nx2_driver) {
                return WrapFixed(this, &nvhost_as_gpu::GetSyncRoMap, input, output);
            }
            break;
        case 0x14:
            return WrapVariable(this, &nvhost_as_gpu::Remap, input, output);
        default:
            break;
        }
        break;
    default:
        break;
    }

    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_as_gpu::Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                               std::span<const u8> inline_input, std::span<u8> output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_as_gpu::Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input,
                               std::span<u8> output, std::span<u8> inline_output) {
    switch (command.group) {
    case 'A':
        switch (command.cmd) {
        case 0x8:
            return WrapFixedInlOut(this, &nvhost_as_gpu::GetVARegions3, input, output,
                                   inline_output);
        default:
            break;
        }
        break;
    default:
        break;
    }
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

void nvhost_as_gpu::OnOpen(NvCore::SessionId session_id, DeviceFD fd) {
    nx2_session = session_id;
}

bool nvhost_as_gpu::Nx2Map(u64 gpu_address, u64 cpu_address, u64 size) {
    std::scoped_lock lock(mutex);
    auto* session = container.GetSession(nx2_session);
    if (!gmmu || session == nullptr) {
        LOG_ERROR(Service_NVDRV, "Switch 2 GPU mapping {:#x}+{:#x}: no address space or session",
                  gpu_address, size);
        return false;
    }
    Nx2DeviceRange range{};
    if (const auto it = nx2_device_ranges.find({cpu_address, size}); it != nx2_device_ranges.end()) {
        range = it->second;
    } else if (session->has_preallocated_area && session->mapper->IsInBounds(cpu_address, size)) {
        range = {session->mapper->Map(cpu_address, size), true};
    } else {
        const auto allocate = [&]() -> u64 {
            auto& smmu = system.Host1x().MemoryManager();
            const DAddr address = smmu.Allocate(Common::AlignUp(size, 0x20000));
            if (address != 0) {
                smmu.Map(address, cpu_address, size, session->asid, true);
            }
            return address;
        };
        static const bool private_ranges = Common::Switch::Get("EDEN_NX2_PRIVATE_DEVICE_RANGES") != nullptr;
        if (private_ranges) {
            range = {allocate(), false};
        } else {
            range = {Nx2GpuMemoryRegistry::Get().AcquireDeviceRange(session->asid.id, cpu_address,
                                                                    size, allocate),
                     false, true, session->asid.id};
        }
        if (range.address == 0) {
            LOG_CRITICAL(Service_NVDRV, "Switch 2 GPU memory {:#x}+{:#x}: out of SMMU space",
                         cpu_address, size);
            return false;
        }
    }
    const DAddr device_address = range.address;
    nx2_device_ranges[{cpu_address, size}] = range;
    Nx2GpuMemoryRegistry::Get().RecordDeviceRange(cpu_address, size, device_address);
    system.GPU().MapInOrder(
        gpu_address, size, [gmmu = gmmu, gpu_address, device_address, size] {
            gmmu->Map(gpu_address, device_address, size, Tegra::PTEKind::PITCH, false);
        });
    LOG_DEBUG(Service_NVDRV, "Switch 2 GPU mapping {:#x}+{:#x} -> CPU {:#x}", gpu_address, size,
              cpu_address);
    return true;
}

void nvhost_as_gpu::Nx2Unmap(u64 gpu_address, u64 size) {
    std::scoped_lock lock(mutex);
    if (!gmmu) {
        return;
    }
    system.GPU().RunInOrder([gmmu = gmmu, gpu_address, size] { gmmu->Unmap(gpu_address, size); });
    LOG_DEBUG(Service_NVDRV, "Switch 2 GPU unmapping {:#x}+{:#x}", gpu_address, size);
}

void nvhost_as_gpu::Nx2Release(u64 cpu_address, u64 size) {
    std::scoped_lock lock(mutex);
    const auto it = nx2_device_ranges.find({cpu_address, size});
    if (it == nx2_device_ranges.end()) {
        return;
    }
    const Nx2DeviceRange range = it->second;
    nx2_device_ranges.erase(it);
    if (range.shared &&
        !Nx2GpuMemoryRegistry::Get().ReleaseDeviceRange(range.asid, cpu_address, size)) {
        return;
    }
    auto* session = container.GetSession(nx2_session);
    auto* const mapper = range.heap && session != nullptr ? session->mapper.get() : nullptr;
    auto& smmu = system.Host1x().MemoryManager();
    system.GPU().RunInOrder([&smmu, mapper, range, cpu_address, size] {
        if (range.heap) {
            if (mapper != nullptr) {
                mapper->Unmap(cpu_address, size);
            }
            return;
        }
        smmu.Unmap(range.address, size);
        smmu.Free(range.address, Common::AlignUp(size, 0x20000));
    });
    LOG_DEBUG(Service_NVDRV, "Switch 2 released backing {:#x}+{:#x}", cpu_address, size);
}

void nvhost_as_gpu::RollbackNx2Init() {
    std::scoped_lock lock(mutex);
    auto& smmu = system.Host1x().MemoryManager();
    auto* session = container.GetSession(nx2_session);
    auto* const mapper = session != nullptr ? session->mapper.get() : nullptr;
    auto old_gmmu = std::exchange(gmmu, nullptr);
    auto old_sparse = std::exchange(nx2_sparse_ranges, {});
    auto old_devices = std::exchange(nx2_device_ranges, {});
    std::vector<std::pair<std::pair<u64, u64>, Nx2DeviceRange>> to_free;
    to_free.reserve(old_devices.size());
    for (const auto& [key, range] : old_devices) {
        if (!range.shared) {
            Nx2GpuMemoryRegistry::Get().ForgetDeviceRange(key.first, range.address);
            to_free.emplace_back(key, range);
        } else if (Nx2GpuMemoryRegistry::Get().ReleaseDeviceRange(range.asid, key.first,
                                                                  key.second)) {
            to_free.emplace_back(key, range);
        }
    }
    if (old_gmmu || !old_sparse.empty() || !to_free.empty()) {
        system.GPU().RunInOrder([old_gmmu = std::move(old_gmmu), &smmu, mapper,
                                 old_sparse = std::move(old_sparse),
                                 to_free = std::move(to_free)] {
            for (const auto& [gpu_address, range] : old_sparse) {
                if (old_gmmu) {
                    old_gmmu->Unmap(gpu_address, range.first);
                }
                smmu.Unmap(range.second, range.first);
                smmu.Free(range.second, Common::AlignUp(range.first, 0x20000));
            }
            for (const auto& [key, range] : to_free) {
                if (range.heap) {
                    if (mapper != nullptr) {
                        mapper->Unmap(key.first, key.second);
                    }
                } else {
                    smmu.Unmap(range.address, key.second);
                    smmu.Free(range.address, Common::AlignUp(key.second, 0x20000));
                }
            }
        });
    }
    vm.big_page_allocator.reset();
    vm.small_page_allocator.reset();
    vm.big_page_size = VM::DEFAULT_BIG_PAGE_SIZE;
    vm.big_page_size_bits = static_cast<u32>(std::countr_zero<u32>(VM::DEFAULT_BIG_PAGE_SIZE));
    vm.va_range_start = u64{VM::DEFAULT_BIG_PAGE_SIZE} << VM::VA_START_SHIFT;
    vm.va_range_split = VM::DEFAULT_VA_SPLIT;
    vm.va_range_end = VM::DEFAULT_VA_RANGE;
    vm.initialised = false;
    vm.absolute_big_page_limit = false;
}

bool nvhost_as_gpu::Nx2Sparse(u64 gpu_address, u64 size, bool create) {
    std::scoped_lock lock(mutex);
    if (!gmmu) {
        return false;
    }
    auto& smmu = system.Host1x().MemoryManager();
    const u64 device_size = Common::AlignUp(size, 0x20000);
    if (!create) {
        const auto it = nx2_sparse_ranges.find(gpu_address);
        if (it == nx2_sparse_ranges.end()) {
            return true;
        }
        const DAddr device_address = it->second.second;
        nx2_sparse_ranges.erase(it);
        system.GPU().RunInOrder([gmmu = gmmu, &smmu, gpu_address, size, device_address,
                                 device_size] {
            gmmu->Unmap(gpu_address, size);
            smmu.Unmap(device_address, size);
            smmu.Free(device_address, device_size);
        });
        return true;
    }
    const DAddr device_address = smmu.Allocate(device_size);
    if (device_address == 0) {
        LOG_CRITICAL(Service_NVDRV, "Switch 2 sparse region {:#x}+{:#x}: out of SMMU space",
                     gpu_address, size);
        return false;
    }
    nx2_sparse_ranges[gpu_address] = {size, device_address};
    system.GPU().MapInOrder(
        gpu_address, size, [gmmu = gmmu, gpu_address, device_address, size] {
            gmmu->Map(gpu_address, device_address, size, Tegra::PTEKind::PITCH, false);
        });
    LOG_DEBUG(Service_NVDRV, "Switch 2 sparse region {:#x}+{:#x} -> device {:#x}", gpu_address,
              size, device_address);
    return true;
}

bool nvhost_as_gpu::Nx2BackSparse(u64 gpu_address, u64 cpu_address, u64 size) {
    std::scoped_lock lock(mutex);
    auto it = nx2_sparse_ranges.upper_bound(gpu_address);
    auto* session = container.GetSession(nx2_session);
    if (it == nx2_sparse_ranges.begin() || session == nullptr) {
        LOG_ERROR(Service_NVDRV,
                  "Switch 2 sparse backing {:#x}+{:#x}: missing sparse region or session",
                  gpu_address, size);
        return false;
    }
    --it;
    const auto& [start, range] = *it;
    const auto& [region_size, device_address] = range;
    if (size > region_size || gpu_address - start > region_size - size) {
        LOG_ERROR(Service_NVDRV,
                  "Switch 2 sparse backing {:#x}+{:#x}: outside sparse region {:#x}+{:#x}",
                  gpu_address, size, start, region_size);
        return false;
    }
    system.Host1x().MemoryManager().Map(device_address + (gpu_address - start), cpu_address, size,
                                        session->asid, true);
    return true;
}

bool nvhost_as_gpu::Nx2SparseTile(u64 gpu_address, u64 cpu_address, u64 size) {
    std::scoped_lock lock(mutex);
    auto it = nx2_sparse_ranges.upper_bound(gpu_address);
    auto* session = container.GetSession(nx2_session);
    if (!gmmu || it == nx2_sparse_ranges.begin() || session == nullptr) {
        LOG_ERROR(Service_NVDRV,
                  "Switch 2 sparse tile {:#x}+{:#x}: missing address space, region, or session",
                  gpu_address, size);
        return false;
    }
    --it;
    const auto& [start, range] = *it;
    const auto& [region_size, device_address] = range;
    if (size > region_size || gpu_address - start > region_size - size) {
        LOG_ERROR(Service_NVDRV,
                  "Switch 2 sparse tile {:#x}+{:#x}: outside sparse region {:#x}+{:#x}",
                  gpu_address, size, start, region_size);
        return false;
    }
    const DAddr device = device_address + (gpu_address - start);
    const auto canonical = cpu_address != 0
                               ? Nx2GpuMemoryRegistry::Get().DeviceAddressOf(cpu_address, size)
                               : std::nullopt;
    auto& smmu = system.Host1x().MemoryManager();
    system.GPU().MapInOrder(
        gpu_address, size, [&smmu, memory = gmmu, device, cpu_address, size, gpu_address,
                           canonical, asid = session->asid] {
            if (canonical) {
                memory->Map(gpu_address, *canonical, size, Tegra::PTEKind::PITCH, false);
                smmu.Unmap(device, size);
                return;
            }
            memory->PreserveMapping(gpu_address, size);
            smmu.Unmap(device, size);
            if (cpu_address != 0) {
                smmu.Map(device, cpu_address, size, asid, true);
            }
            memory->Map(gpu_address, device, size, Tegra::PTEKind::PITCH, false);
        });
    return true;
}

void nvhost_as_gpu::OnClose(DeviceFD fd) {}

NvResult nvhost_as_gpu::GetSyncRoMap(IoctlGetSyncRoMap& params) {
    std::scoped_lock lock(mutex);
    if (!vm.initialised || !gmmu) {
        return NvResult::NotSupported;
    }
    const u64 address = vm.va_range_end - VM::YUZU_PAGESIZE;
    if (!nx2_syncpoint_shim) {
        nx2_syncpoint_shim = true;
        gmmu->SetNativeSyncpointShim(address);
    }
    params.base_gpuva = address;
    params.sync_size = sizeof(u32);
    params.num_syncpoints = Tegra::MemoryManager::NumShimSyncpoints;
    LOG_INFO(Service_NVDRV, "Switch 2 syncpoint shim at {:#x} ({} syncpoints)", address,
             params.num_syncpoints);
    return NvResult::Success;
}

NvResult nvhost_as_gpu::AllocAsEx(IoctlAllocAsEx& params) {
    LOG_DEBUG(Service_NVDRV, "called, flags={:#x} big_page_size={:#x} va_range_start={:#x} va_range_end={:#x} va_range_split={:#x}", params.flags, params.big_page_size, params.va_range_start, params.va_range_end, params.va_range_split);

    std::scoped_lock lock(mutex);

    if (vm.initialised) {
        ASSERT_MSG(false, "Cannot initialise an address space twice!");
        return NvResult::InvalidState;
    }

    if (params.big_page_size) {
        if (!std::has_single_bit(params.big_page_size)) {
            LOG_ERROR(Service_NVDRV, "Non power-of-2 big page size: {:#x}!", params.big_page_size);
            return NvResult::BadValue;
        }

        if ((params.big_page_size & VM::SUPPORTED_BIG_PAGE_SIZES) == 0) {
            LOG_ERROR(Service_NVDRV, "Unsupported big page size: {:#x}!", params.big_page_size);
            return NvResult::BadValue;
        }

        vm.big_page_size = params.big_page_size;
        vm.big_page_size_bits = static_cast<u32>(std::countr_zero(params.big_page_size));

        vm.va_range_start = params.big_page_size << VM::VA_START_SHIFT;
    }

    if (params.va_range_start) {
        vm.va_range_start = params.va_range_start;
        vm.va_range_split = params.va_range_split;
        vm.va_range_end = params.va_range_end;
        if (vm.va_range_split == 0) {
            vm.va_range_split = vm.va_range_end;
            vm.va_range_end += 4ULL << 30;
            vm.absolute_big_page_limit = true;
            LOG_WARNING(Service_NVDRV, "No VA split given; small pages up to {:#x}", vm.va_range_split);
        }
    }

    const u64 max_big_page_bits = Common::Log2Ceil(vm.va_range_end);

    const auto start_pages{static_cast<u32>(vm.va_range_start >> VM::PAGE_SIZE_BITS)};
    const auto end_pages{static_cast<u32>(vm.va_range_split >> VM::PAGE_SIZE_BITS)};
    vm.small_page_allocator.emplace(start_pages, end_pages);

    const auto start_big_pages{static_cast<u32>(vm.va_range_split >> vm.big_page_size_bits)};
    const auto end_big_pages{static_cast<u32>(
        (vm.absolute_big_page_limit ? vm.va_range_end : vm.va_range_end - vm.va_range_split) >>
        vm.big_page_size_bits)};
    vm.big_page_allocator.emplace(start_big_pages, end_big_pages);

    gmmu = std::make_shared<Tegra::MemoryManager>(system, max_big_page_bits, vm.va_range_split,
                                                 vm.big_page_size_bits, VM::PAGE_SIZE_BITS);
    system.GPU().InitAddressSpace(*gmmu);
    vm.initialised = true;

    return NvResult::Success;
}

NvResult nvhost_as_gpu::AllocateSpace(IoctlAllocSpace& params) {
    LOG_DEBUG(Service_NVDRV, "called, pages={:X}, page_size={:X}, flags={:X}", params.pages,
              params.page_size, params.flags);

    std::scoped_lock lock(mutex);

    if (!vm.initialised) {
        return NvResult::BadValue;
    }

    if (params.page_size != VM::YUZU_PAGESIZE && params.page_size != vm.big_page_size) {
        return NvResult::BadValue;
    }

    if (params.page_size != vm.big_page_size &&
        ((params.flags & MappingFlags::Sparse) != MappingFlags::None)) {
        UNIMPLEMENTED_MSG("Sparse small pages are not implemented!");
        return NvResult::NotImplemented;
    }

    const u32 page_size_bits{params.page_size == VM::YUZU_PAGESIZE ? VM::PAGE_SIZE_BITS
                                                                   : vm.big_page_size_bits};

    auto& allocator{params.page_size == VM::YUZU_PAGESIZE ? *vm.small_page_allocator
                                                          : *vm.big_page_allocator};

    if ((params.flags & MappingFlags::Fixed) != MappingFlags::None) {
        allocator.AllocateFixed(static_cast<u32>(params.offset >> page_size_bits), params.pages);
    } else if (const auto forced = std::exchange(savestate_offset, std::nullopt)) {
        if (!CanForceOffsetLocked(*forced, params.pages, params.page_size, page_size_bits,
                                  allocator)) {
            LOG_ERROR(Service_NVDRV,
                      "Save state: AllocateSpace forced offset {:#x} ({:#x} pages) is invalid",
                      *forced, params.pages);
            return NvResult::BadValue;
        }
        allocator.AllocateReplayed(static_cast<u32>(*forced >> page_size_bits), params.pages);
        params.offset = *forced;
    } else {
        params.offset = static_cast<u64>(allocator.Allocate(params.pages)) << page_size_bits;
        if (!params.offset) {
            ASSERT_MSG(false, "Failed to allocate free space in the GPU AS!");
            return NvResult::InsufficientMemory;
        }
    }

    u64 size{static_cast<u64>(params.pages) * params.page_size};

    if ((params.flags & MappingFlags::Sparse) != MappingFlags::None) {
        gmmu->MapSparse(params.offset, size);
    }

    allocation_map[params.offset] = {
        .mappings{},
        .size = size,
        .page_size = params.page_size,
        .sparse = (params.flags & MappingFlags::Sparse) != MappingFlags::None,
        .big_pages = params.page_size != VM::YUZU_PAGESIZE,
    };

    return NvResult::Success;
}

bool nvhost_as_gpu::CanForceOffsetLocked(u64 offset, u32 pages, u32 page_size, u32 page_size_bits,
                                         const VM::Allocator& allocator) const {
    if (offset == 0 || pages == 0 || !Common::IsAligned(offset, page_size)) {
        return false;
    }
    const u64 start_page = offset >> page_size_bits;
    const u64 va_start = allocator.GetVAStart();
    const u64 va_limit = allocator.GetVALimit();
    if (start_page < va_start || start_page > va_limit || pages > va_limit - start_page) {
        return false;
    }
    const u64 end = offset + (static_cast<u64>(pages) << page_size_bits);
    const auto overlaps = [offset, end](const auto& map, auto size_of) {
        auto it = map.upper_bound(offset);
        if (it != map.end() && it->first < end) {
            return true;
        }
        if (it != map.begin()) {
            --it;
            if (it->first == offset || size_of(it->second) > offset - it->first) {
                return true;
            }
        }
        return false;
    };
    if (overlaps(allocation_map, [](const Allocation& a) { return a.size; })) {
        return false;
    }
    if (overlaps(mapping_map, [this](const Mapping& m) {
            if (m.fixed) {
                return m.size;
            }
            const u32 ps = m.big_page ? vm.big_page_size : VM::YUZU_PAGESIZE;
            return Common::AlignUp(m.size, ps);
        })) {
        return false;
    }
    return true;
}

bool nvhost_as_gpu::FreeMappingLocked(u64 offset) noexcept {
    if (auto const it = mapping_map.find(offset); it != mapping_map.end()) {
        auto const mapping = it->second;
        if (!mapping.fixed) {
            auto& allocator{mapping.big_page ? *vm.big_page_allocator : *vm.small_page_allocator};
            u32 page_size_bits{mapping.big_page ? vm.big_page_size_bits : VM::PAGE_SIZE_BITS};
            u32 page_size{mapping.big_page ? vm.big_page_size : VM::YUZU_PAGESIZE};
            u64 aligned_size{Common::AlignUp(mapping.size, page_size)};
            allocator.Free(u32(mapping.offset >> page_size_bits), u32(aligned_size >> page_size_bits));
        }
        nvmap.UnpinHandle(mapping.handle);
        if (mapping.sparse_alloc) {
            gmmu->MapSparse(offset, mapping.size, mapping.big_page);
        } else {
            gmmu->Unmap(offset, mapping.size);
        }
        mapping_map.erase(offset);
        return true;
    }
    return false;
}

NvResult nvhost_as_gpu::FreeSpace(IoctlFreeSpace& params) {
    LOG_DEBUG(Service_NVDRV, "called, offset={:X}, pages={:X}, page_size={:X}", params.offset, params.pages, params.page_size);
    std::scoped_lock lock(mutex);
    if (!vm.initialised) {
        return NvResult::BadValue;
    }
    if (auto const it = allocation_map.find(params.offset); it != allocation_map.end()) {
        auto const allocation = it->second;
        if (allocation.page_size != params.page_size || allocation.size != (u64(params.pages) * params.page_size))
            return NvResult::BadValue;

        for (const auto mapping_offset : allocation.mappings)
            if (!FreeMappingLocked(mapping_offset))
                return NvResult::BadValue;

        if (allocation.sparse)
            gmmu->Unmap(params.offset, allocation.size);

        auto& allocator{params.page_size == VM::YUZU_PAGESIZE ? *vm.small_page_allocator : *vm.big_page_allocator};
        u32 page_size_bits{params.page_size == VM::YUZU_PAGESIZE ? VM::PAGE_SIZE_BITS : vm.big_page_size_bits};

        allocator.Free(u32(params.offset >> page_size_bits), u32(allocation.size >> page_size_bits));
        allocation_map.erase(params.offset);
        return NvResult::Success;
    }
    return NvResult::BadValue;
}

NvResult nvhost_as_gpu::Remap(std::span<IoctlRemapEntry> entries) {
    LOG_DEBUG(Service_NVDRV, "called, num_entries={:#x}", entries.size());

    if (!vm.initialised) {
        return NvResult::BadValue;
    }

    for (const auto& entry : entries) {
        GPUVAddr virtual_address{static_cast<u64>(entry.as_offset_big_pages)
                                 << vm.big_page_size_bits};
        u64 size{static_cast<u64>(entry.big_pages) << vm.big_page_size_bits};

        auto alloc{allocation_map.upper_bound(virtual_address)};

        if (alloc-- == allocation_map.begin() ||
            (virtual_address - alloc->first) + size > alloc->second.size) {
            LOG_WARNING(Service_NVDRV, "Cannot remap into an unallocated region!");
            return NvResult::BadValue;
        }

        if (!alloc->second.sparse) {
            LOG_WARNING(Service_NVDRV, "Cannot remap a non-sparse mapping!");
            return NvResult::BadValue;
        }

        const bool use_big_pages = alloc->second.big_pages;
        if (!entry.handle) {
            gmmu->MapSparse(virtual_address, size, use_big_pages);
        } else {
            auto handle{nvmap.GetHandle(entry.handle)};
            if (!handle) {
                return NvResult::BadValue;
            }

            DAddr base = nvmap.PinHandle(entry.handle, false);
            DAddr device_address{static_cast<DAddr>(
                base + (static_cast<u64>(entry.handle_offset_big_pages) << vm.big_page_size_bits))};

            gmmu->Map(virtual_address, device_address, size,
                      static_cast<Tegra::PTEKind>(entry.kind), use_big_pages);
        }
    }

    return NvResult::Success;
}

NvResult nvhost_as_gpu::MapBufferEx(IoctlMapBufferEx& params) {
    LOG_DEBUG(Service_NVDRV,
              "called, flags={:X}, nvmap_handle={:X}, buffer_offset={}, mapping_size={}"
              ", offset={:#x}",
              params.flags, params.handle, params.buffer_offset, params.mapping_size,
              params.offset);

    std::scoped_lock lock(mutex);

    if (!vm.initialised) {
        return NvResult::BadValue;
    }

    if ((params.flags & MappingFlags::Remap) != MappingFlags::None) {
        if (auto const it = mapping_map.find(params.offset); it != mapping_map.end()) {
            auto const mapping = it->second;
            if (mapping.size < params.mapping_size) {
                LOG_WARNING(Service_NVDRV, "Cannot remap a partially mapped GPU address space region: {:#x}", params.offset);
                return NvResult::BadValue;
            }
            u64 gpu_address = u64(params.offset + params.buffer_offset);
            VAddr device_address{mapping.ptr + params.buffer_offset};
            gmmu->Map(gpu_address, device_address, params.mapping_size, Tegra::PTEKind(params.kind), mapping.big_page);
            return NvResult::Success;
        } else {
            LOG_WARNING(Service_NVDRV, "Cannot remap an unmapped GPU address space region: {:#x}", params.offset);
            return NvResult::BadValue;
        }
    }

    auto handle{nvmap.GetHandle(params.handle)};
    if (!handle) {
        return NvResult::BadValue;
    }

    DAddr device_address = DAddr(nvmap.PinHandle(params.handle, false) + params.buffer_offset);
    u64 size{params.mapping_size ? params.mapping_size : handle->orig_size};

    bool big_page{[&]() {
        if (Common::IsAligned(handle->align, vm.big_page_size)) {
            return true;
        } else if (Common::IsAligned(handle->align, VM::YUZU_PAGESIZE)) {
            return false;
        } else {
            ASSERT(false);
            return false;
        }
    }()};

    if ((params.flags & MappingFlags::Fixed) != MappingFlags::None) {
        auto alloc{allocation_map.upper_bound(params.offset)};

        if (alloc-- == allocation_map.begin() ||
            (params.offset - alloc->first) + size > alloc->second.size) {
            ASSERT_MSG(false, "Cannot perform a fixed mapping into an unallocated region!");
            return NvResult::BadValue;
        }

        const bool use_big_pages = alloc->second.big_pages && big_page;
        gmmu->Map(params.offset, device_address, size, static_cast<Tegra::PTEKind>(params.kind), use_big_pages);

        alloc->second.mappings.push_back(params.offset);
        mapping_map.insert_or_assign(params.offset, Mapping(params.handle, device_address, params.offset, size, true, use_big_pages, alloc->second.sparse));
    } else {
        auto& allocator{big_page ? *vm.big_page_allocator : *vm.small_page_allocator};
        u32 page_size{big_page ? vm.big_page_size : VM::YUZU_PAGESIZE};
        u32 page_size_bits{big_page ? vm.big_page_size_bits : VM::PAGE_SIZE_BITS};

        const u64 full_pages = Common::AlignUp(size, page_size) >> page_size_bits;
        const u32 pages = u32(full_pages);
        if (const auto forced = std::exchange(savestate_offset, std::nullopt)) {
            if (full_pages > (std::numeric_limits<u32>::max)() ||
                !CanForceOffsetLocked(*forced, pages, page_size, page_size_bits, allocator)) {
                LOG_ERROR(Service_NVDRV,
                          "Save state: MapBufferEx forced offset {:#x} ({:#x} pages) is invalid",
                          *forced, pages);
                nvmap.UnpinHandle(params.handle);
                return NvResult::BadValue;
            }
            allocator.AllocateReplayed(u32(*forced >> page_size_bits), pages);
            params.offset = *forced;
        } else {
            params.offset = u64(allocator.Allocate(pages)) << page_size_bits;
        }
        if (!params.offset) {
            ASSERT_MSG(false, "Failed to allocate free space in the GPU AS!");
            return NvResult::InsufficientMemory;
        }
        gmmu->Map(params.offset, device_address, Common::AlignUp(size, page_size), Tegra::PTEKind(params.kind), big_page);
        mapping_map.insert_or_assign(params.offset, Mapping(params.handle, device_address, params.offset, size, false, big_page, false));
    }

    map_buffer_offsets.insert(params.offset);

    return NvResult::Success;
}

NvResult nvhost_as_gpu::UnmapBuffer(IoctlUnmapBuffer& params) {
    std::scoped_lock lock(mutex);
    if (auto const offset_it = map_buffer_offsets.find(params.offset); offset_it != map_buffer_offsets.end()) {
        LOG_DEBUG(Service_NVDRV, "called, offset={:#x}", params.offset);
        if (!vm.initialised) {
            return NvResult::BadValue;
        }

        auto const it = mapping_map.find(params.offset);
        auto const mapping = it->second;
        if (!mapping.fixed) {
            auto& allocator{mapping.big_page ? *vm.big_page_allocator : *vm.small_page_allocator};
            u32 page_size_bits{mapping.big_page ? vm.big_page_size_bits : VM::PAGE_SIZE_BITS};
            allocator.Free(u32(mapping.offset >> page_size_bits), u32(mapping.size >> page_size_bits));
        }

        if (mapping.sparse_alloc) {
            gmmu->MapSparse(params.offset, mapping.size, mapping.big_page);
        } else {
            gmmu->Unmap(params.offset, mapping.size);
        }

        nvmap.UnpinHandle(mapping.handle);
        mapping_map.erase(params.offset);
        map_buffer_offsets.erase(params.offset);
    }
    return NvResult::Success;
}

NvResult nvhost_as_gpu::BindChannel(IoctlBindChannel& params) {
    LOG_DEBUG(Service_NVDRV, "called, fd={:X}", params.fd);

    if (Core::SaveState::Enabled() && module.GetJournalDevice(params.fd) != JournalDevice::Gpu) {
        LOG_ERROR(Service_NVDRV, "BindChannel: fd {} is not an open GPU channel", params.fd);
        return NvResult::BadParameter;
    }
    auto gpu_channel_device = module.GetDevice<nvhost_gpu>(params.fd);
    gpu_channel_device->channel_state->memory_manager = gmmu;
    return NvResult::Success;
}

void nvhost_as_gpu::GetVARegionsImpl(IoctlGetVaRegions& params) {
    params.buf_size = 2 * sizeof(VaRegion);

    params.regions = std::array<VaRegion, 2>{
        VaRegion{
            .offset = vm.small_page_allocator->GetVAStart() << VM::PAGE_SIZE_BITS,
            .page_size = VM::YUZU_PAGESIZE,
            ._pad0_{},
            .pages = vm.small_page_allocator->GetVALimit() - vm.small_page_allocator->GetVAStart(),
        },
        VaRegion{
            .offset = vm.big_page_allocator->GetVAStart() << vm.big_page_size_bits,
            .page_size = vm.big_page_size,
            ._pad0_{},
            .pages = vm.big_page_allocator->GetVALimit() - vm.big_page_allocator->GetVAStart(),
        },
    };
}

NvResult nvhost_as_gpu::GetVARegions1(IoctlGetVaRegions& params) {
    LOG_DEBUG(Service_NVDRV, "called, buf_addr={:X}, buf_size={:X}", params.buf_addr, params.buf_size);

    std::scoped_lock lock(mutex);

    if (!vm.initialised) {
        return NvResult::BadValue;
    }

    GetVARegionsImpl(params);

    return NvResult::Success;
}

NvResult nvhost_as_gpu::GetVARegions3(IoctlGetVaRegions& params, std::span<VaRegion> regions) {
    LOG_DEBUG(Service_NVDRV, "called, buf_addr={:X}, buf_size={:X}", params.buf_addr,
              params.buf_size);

    std::scoped_lock lock(mutex);

    if (!vm.initialised) {
        return NvResult::BadValue;
    }

    GetVARegionsImpl(params);

    const size_t num_regions = (std::min)(params.regions.size(), regions.size());
    for (size_t i = 0; i < num_regions; i++) {
        regions[i] = params.regions[i];
    }

    return NvResult::Success;
}

Kernel::KEvent* nvhost_as_gpu::QueryEvent(u32 event_id) {
    LOG_CRITICAL(Service_NVDRV, "Unknown AS GPU Event {}", event_id);
    return nullptr;
}

}

namespace Service::Nvidia::Devices {

nvhost_ctrl::nvhost_ctrl(Core::System& system_, EventInterface& events_interface_,
                         NvCore::Container& core_)
    : nvdevice{system_}, events_interface{events_interface_}, core{core_},
      syncpoint_manager{core_.GetSyncpointManager()} {}

nvhost_ctrl::~nvhost_ctrl() {
    for (auto& event : events) {
        if (!event.registered) {
            continue;
        }
        events_interface.FreeEvent(event.kevent);
    }
}

NvResult nvhost_ctrl::Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                             std::span<u8> output) {
    switch (command.group) {
    case 0x0:
        switch (command.cmd) {
        case 0x1b:
            return WrapFixed(this, &nvhost_ctrl::NvOsGetConfigU32, input, output);
        case 0x1c:
            return WrapFixed(this, &nvhost_ctrl::IocCtrlClearEventWait, input, output);
        case 0x1d:
            return WrapFixed(this, &nvhost_ctrl::IocCtrlEventWait, input, output, true);
        case 0x1e:
            return WrapFixed(this, &nvhost_ctrl::IocCtrlEventWait, input, output, false);
        case 0x1f:
            return WrapFixed(this, &nvhost_ctrl::IocCtrlEventRegister, input, output);
        case 0x20:
            return WrapFixed(this, &nvhost_ctrl::IocCtrlEventUnregister, input, output);
        case 0x21:
            return WrapFixed(this, &nvhost_ctrl::IocCtrlEventUnregisterBatch, input, output);
        }
        break;
    default:
        break;
    }

    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_ctrl::Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                             std::span<const u8> inline_input, std::span<u8> output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_ctrl::Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input,
                             std::span<u8> output, std::span<u8> inline_outpu) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

void nvhost_ctrl::OnOpen(NvCore::SessionId session_id, DeviceFD fd) {}

void nvhost_ctrl::OnClose(DeviceFD fd) {}

NvResult nvhost_ctrl::NvOsGetConfigU32(IocGetConfigParams& params) {
    LOG_TRACE(Service_NVDRV, "called, setting={}!{}", params.domain_str.data(),
              params.param_str.data());
    return NvResult::ConfigVarNotFound;
}

NvResult nvhost_ctrl::IocCtrlEventWait(IocCtrlEventWaitParams& params, bool is_allocation) {
    LOG_DEBUG(Service_NVDRV, "syncpt_id={}, threshold={}, timeout={}, is_allocation={}",
              params.fence.id, params.fence.value, params.timeout, is_allocation);

    bool must_unmark_fail = !is_allocation;
    const u32 event_id = params.value.raw;
    SCOPE_EXIT {
        if (must_unmark_fail) {
            events[event_id].fails = 0;
        }
    };

    const u32 fence_id = static_cast<u32>(params.fence.id);

    if (fence_id >= MaxSyncPoints) {
        return NvResult::BadParameter;
    }

    if (params.fence.value == 0) {
        if (!syncpoint_manager.IsSyncpointAllocated(params.fence.id)) {
            LOG_WARNING(Service_NVDRV,
                        "Unallocated syncpt_id={}, threshold={}, timeout={}, is_allocation={}",
                        params.fence.id, params.fence.value, params.timeout, is_allocation);
        } else {
            params.value.raw = syncpoint_manager.ReadSyncpointMinValue(fence_id);
        }
        return NvResult::Success;
    }

    if (syncpoint_manager.IsFenceSignalled(params.fence)) {
        params.value.raw = syncpoint_manager.ReadSyncpointMinValue(fence_id);
        return NvResult::Success;
    }

    if (const auto new_value = syncpoint_manager.UpdateMin(fence_id);
        syncpoint_manager.IsFenceSignalled(params.fence)) {
        params.value.raw = new_value;
        return NvResult::Success;
    }

    auto& host1x_syncpoint_manager = system.Host1x().GetSyncpointManager();
    const u32 target_value = params.fence.value;

    auto lock = NvEventsLock();

    u32 slot = [&]() {
        if (is_allocation) {
            params.value.raw = 0;
            return FindFreeNvEvent(fence_id);
        } else {
            return params.value.raw;
        }
    }();

    must_unmark_fail = false;

    const auto check_failing = [&]() {
        if (events[slot].fails > 2) {
            VideoCommon::Nx2GpuLatency::NoteGuestWait();
            {
                auto lk = system.StallApplication();
                host1x_syncpoint_manager.WaitHost(fence_id, target_value);
                system.UnstallApplication();
            }
            params.value.raw = target_value;
            return true;
        }
        return false;
    };

    if (slot >= MaxNvEvents) {
        return NvResult::BadParameter;
    }

    if (params.timeout == 0) {
        if (check_failing()) {
            events[slot].fails = 0;
            return NvResult::Success;
        }
        return NvResult::Timeout;
    }

    VideoCommon::Nx2GpuLatency::NoteGuestWait();

    auto& event = events[slot];

    if (!event.registered) {
        return NvResult::BadParameter;
    }

    if (event.IsBeingUsed()) {
        return NvResult::BadParameter;
    }

    if (check_failing()) {
        event.fails = 0;
        return NvResult::Success;
    }

    params.value.raw = 0;

    event.status.store(EventState::Waiting, std::memory_order_release);
    event.assigned_syncpt = fence_id;
    event.assigned_value = target_value;
    if (is_allocation) {
        params.value.syncpoint_id_for_allocation.Assign(static_cast<u16>(fence_id));
        params.value.event_allocated.Assign(1);
    } else {
        params.value.syncpoint_id.Assign(fence_id);
    }
    params.value.raw |= slot;

    event.wait_handle =
        host1x_syncpoint_manager.RegisterHostAction(fence_id, target_value, [this, slot]() {
            auto& event_ = events[slot];
            if (event_.status.exchange(EventState::Signalling, std::memory_order_acq_rel) ==
                EventState::Waiting) {
                event_.kevent->Signal(system.Kernel());
            }
            event_.status.store(EventState::Signalled, std::memory_order_release);
        });
    return NvResult::Timeout;
}

NvResult nvhost_ctrl::FreeEvent(u32 slot) {
    if (slot >= MaxNvEvents) {
        return NvResult::BadParameter;
    }

    auto& event = events[slot];

    if (!event.registered) {
        return NvResult::Success;
    }

    if (event.IsBeingUsed()) {
        return NvResult::Busy;
    }

    FreeNvEvent(slot);
    return NvResult::Success;
}

NvResult nvhost_ctrl::IocCtrlEventRegister(IocCtrlEventRegisterParams& params) {
    const u32 event_id = params.user_event_id;
    LOG_DEBUG(Service_NVDRV, " called, user_event_id: {:X}", event_id);
    if (event_id >= MaxNvEvents) {
        return NvResult::BadParameter;
    }

    auto lock = NvEventsLock();

    if (events[event_id].registered) {
        const auto result = FreeEvent(event_id);
        if (result != NvResult::Success) {
            return result;
        }
    }
    CreateNvEvent(event_id);
    return NvResult::Success;
}

NvResult nvhost_ctrl::IocCtrlEventUnregister(IocCtrlEventUnregisterParams& params) {
    const u32 event_id = params.user_event_id & 0x00FF;
    LOG_DEBUG(Service_NVDRV, " called, user_event_id: {:X}", event_id);

    auto lock = NvEventsLock();
    return FreeEvent(event_id);
}

NvResult nvhost_ctrl::IocCtrlEventUnregisterBatch(IocCtrlEventUnregisterBatchParams& params) {
    u64 event_mask = params.user_events;
    LOG_DEBUG(Service_NVDRV, " called, event_mask: {:X}", event_mask);

    auto lock = NvEventsLock();
    while (event_mask != 0) {
        const u64 event_id = std::countr_zero(event_mask);
        event_mask &= ~(1ULL << event_id);
        const auto result = FreeEvent(static_cast<u32>(event_id));
        if (result != NvResult::Success) {
            return result;
        }
    }
    return NvResult::Success;
}

NvResult nvhost_ctrl::IocCtrlClearEventWait(IocCtrlEventClearParams& params) {
    u32 event_id = params.event_id.slot;
    LOG_DEBUG(Service_NVDRV, "called, event_id: {:X}", event_id);

    if (event_id >= MaxNvEvents) {
        return NvResult::BadParameter;
    }

    auto lock = NvEventsLock();

    auto& event = events[event_id];
    if (event.status.exchange(EventState::Cancelling, std::memory_order_acq_rel) ==
        EventState::Waiting) {
        auto& host1x_syncpoint_manager = system.Host1x().GetSyncpointManager();
        host1x_syncpoint_manager.DeregisterHostAction(event.assigned_syncpt, event.wait_handle);
        syncpoint_manager.UpdateMin(event.assigned_syncpt);
        event.wait_handle = {};
    }
    event.fails++;
    event.status.store(EventState::Cancelled, std::memory_order_release);
    event.kevent->Clear(system.Kernel());

    return NvResult::Success;
}

Kernel::KEvent* nvhost_ctrl::QueryEvent(u32 event_id) {
    const auto desired_event = SyncpointEventValue{.raw = event_id};

    const bool allocated = desired_event.event_allocated.Value() != 0;
    const u32 slot{allocated ? desired_event.partial_slot.Value()
                             : static_cast<u32>(desired_event.slot)};
    if (slot >= MaxNvEvents) {
        ASSERT(false);
        return nullptr;
    }

    const u32 syncpoint_id{allocated ? desired_event.syncpoint_id_for_allocation.Value()
                                     : desired_event.syncpoint_id.Value()};

    auto lock = NvEventsLock();

    auto& event = events[slot];
    if (event.registered && event.assigned_syncpt == syncpoint_id) {
        ASSERT(event.kevent);
        return event.kevent;
    }
    ASSERT_MSG(false, "Slot:{}, SyncpointID:{}, requested", slot, syncpoint_id);
    return nullptr;
}

std::unique_lock<std::mutex> nvhost_ctrl::NvEventsLock() {
    return std::unique_lock<std::mutex>(events_mutex);
}

void nvhost_ctrl::CreateNvEvent(u32 event_id) {
    auto& event = events[event_id];
    ASSERT(!event.kevent);
    ASSERT(!event.registered);
    ASSERT(!event.IsBeingUsed());
    event.kevent = events_interface.CreateEvent(fmt::format("NVCTRL::NvEvent_{}", event_id));
    event.status = EventState::Available;
    event.registered = true;
    const u64 mask = 1ULL << event_id;
    event.fails = 0;
    events_mask |= mask;
    event.assigned_syncpt = 0;
}

void nvhost_ctrl::FreeNvEvent(u32 event_id) {
    auto& event = events[event_id];
    ASSERT(event.kevent);
    ASSERT(event.registered);
    ASSERT(!event.IsBeingUsed());
    events_interface.FreeEvent(event.kevent);
    event.kevent = nullptr;
    event.status = EventState::Available;
    event.registered = false;
    const u64 mask = ~(1ULL << event_id);
    events_mask &= mask;
}

u32 nvhost_ctrl::FindFreeNvEvent(u32 syncpoint_id) {
    u32 slot{MaxNvEvents};
    u32 free_slot{MaxNvEvents};
    for (u32 i = 0; i < MaxNvEvents; i++) {
        auto& event = events[i];
        if (event.registered) {
            if (!event.IsBeingUsed()) {
                slot = i;
                if (event.assigned_syncpt == syncpoint_id) {
                    return slot;
                }
            }
        } else if (free_slot == MaxNvEvents) {
            free_slot = i;
        }
    }
    if (free_slot < MaxNvEvents) {
        CreateNvEvent(free_slot);
        return free_slot;
    }

    if (slot < MaxNvEvents) {
        return slot;
    }

    LOG_CRITICAL(Service_NVDRV, "Failed to allocate an event");
    return 0;
}

}

namespace Service::Nvidia::Devices {

namespace {
void ApplyNx2CharacteristicsTail(std::span<u8> block);
}

nvhost_ctrl_gpu::nvhost_ctrl_gpu(Core::System& system_, EventInterface& events_interface_)
    : nvdevice{system_}, events_interface{events_interface_} {
    error_notifier_event = events_interface.CreateEvent("CtrlGpuErrorNotifier");
    unknown_event = events_interface.CreateEvent("CtrlGpuUnknownEvent");
}
nvhost_ctrl_gpu::~nvhost_ctrl_gpu() {
    events_interface.FreeEvent(error_notifier_event);
    events_interface.FreeEvent(unknown_event);
}

NvResult nvhost_ctrl_gpu::Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                                 std::span<u8> output) {
    switch (command.group) {
    case 'G':
        switch (command.cmd) {
        case 0x1:
            return WrapFixed(this, &nvhost_ctrl_gpu::ZCullGetCtxSize, input, output);
        case 0x2:
            return WrapFixed(this, &nvhost_ctrl_gpu::ZCullGetInfo, input, output);
        case 0x3:
            return WrapFixed(this, &nvhost_ctrl_gpu::ZBCSetTable, input, output);
        case 0x4:
            return WrapFixed(this, &nvhost_ctrl_gpu::ZBCQueryTable, input, output);
        case 0x5:
            return WrapFixed(this, &nvhost_ctrl_gpu::GetCharacteristics1, input, output);
        case 0x6:
            return WrapFixed(this, &nvhost_ctrl_gpu::GetTPCMasks1, input, output);
        case 0x7:
            return WrapFixed(this, &nvhost_ctrl_gpu::FlushL2, input, output);
        case 0x14:
            return WrapFixed(this, &nvhost_ctrl_gpu::GetActiveSlotMask, input, output);
        case 0x15:
            return WrapFixed(this, &nvhost_ctrl_gpu::PmuGetGpuLoad, input, output);
        case 0x1c:
            return WrapFixed(this, &nvhost_ctrl_gpu::GetGpuTime, input, output);
        default:
            break;
        }
        break;
    }
    std::string_view friendly_name = [raw = command.raw]() {
        switch (raw) {
            case 0x0d: return "INVAL_ICACHE";
            case 0x0e: return "SET_MMU_DEBUG_MODE ";
            case 0x0f: return "SET_SM_DEBUG_MODE";
            case 0x10: return "WAIT_FOR_PAUSE";
            case 0x11: return "GET_TPC_EXCEPTION_EN_STATUS";
            case 0x12: return "NUM_VSMS";
            case 0x13: return "VSMS_MAPPING";
            case 0x14: return "ZBC_GET_ACTIVE_SLOT_MASK";
            case 0x15: return "PMU_GET_GPU_LOAD";
            case 0x16: return "SET_CG_CONTROLS";
            case 0x17: return "GET_CG_CONTROLS";
            case 0x18: return "SET_PG_CONTROLS";
            case 0x19: return "GET_PG_CONTROLS";
            case 0x1A: return "PMU_GET_ELPG_RESIDENCY_GATING";
            case 0x1B: return "GET_ERROR_CHANNEL_USER_DATA";
            case 0x1D: return "GET_CPU_TIME_CORRELATION_INFO";
            default: return "UNKNOWN";
        }
    }();
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X} {}", command.raw, friendly_name);
    return NvResult::NotImplemented;
}

NvResult nvhost_ctrl_gpu::Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                                 std::span<const u8> inline_input, std::span<u8> output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_ctrl_gpu::Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input,
                                 std::span<u8> output, std::span<u8> inline_output) {
    switch (command.group) {
    case 'G':
        switch (command.cmd) {
        case 0x5: {
            const auto result = WrapFixedInlOut(this, &nvhost_ctrl_gpu::GetCharacteristics3,
                                                input, output, inline_output);
            if (nx2_caller) {
                ApplyNx2CharacteristicsTail(inline_output);
            }
            return result;
        }
        case 0x6:
            return WrapFixedInlOut(this, &nvhost_ctrl_gpu::GetTPCMasks3, input, output,
                                   inline_output);
        case 0x13: {
            if (command.raw != 0xc0084713 || input.size() != 8 || output.size() != 8 ||
                inline_output.size() < 2) {
                return NvResult::BadParameter;
            }
            std::memcpy(output.data(), input.data(), output.size());
            for (size_t i = 0; i + 1 < inline_output.size(); i += 2) {
                inline_output[i] = 0;
                inline_output[i + 1] = static_cast<u8>(i / 4);
            }
            LOG_DEBUG(Service_NVDRV, "VSMS mapping for {} SMs", inline_output.size() / 2);
            return NvResult::Success;
        }
        default:
            break;
        }
        break;
    default:
        break;
    }
    if (nx2_caller && command.group == 'G' && command.cmd == 0x1F) {
        return Nx2GetEngineInfo(input, output, inline_output);
    }
    if (nx2_caller) {
        LOG_WARNING(Service_NVDRV, "(STUBBED) Switch 2 ioctl={:08X} group={:01X} command={:01X}",
                    command.raw, command.group, command.cmd);
        std::fill(output.begin(), output.end(), u8{0});
        std::fill(inline_output.begin(), inline_output.end(), u8{0});
        return NvResult::Success;
    }
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}, group={:01X}, command={:01X}", command.raw,
                      command.group, command.cmd);
    return NvResult::NotImplemented;
}

NvResult nvhost_ctrl_gpu::Nx2GetEngineInfo(std::span<const u8> input, std::span<u8> output,
                                           std::span<u8> inline_output) {
    struct Item {
        u32 engine_id;
        u32 engine_instance;
        s32 runlist_id;
        u32 reserved;
    };
    static constexpr std::array<Item, 2> items{{
        {0, 0, 0, 0},
        {2, 0, 1, 0},
    }};
    constexpr u32 needed = static_cast<u32>(items.size() * sizeof(Item));

    u32 buf_size{};
    if (input.size() >= sizeof(buf_size)) {
        std::memcpy(&buf_size, input.data(), sizeof(buf_size));
    }
    LOG_WARNING(Service_NVDRV, "(STUBBED) Switch 2 GetEngineInfo buf_size={:#x} inline_out={:#x}",
                buf_size, inline_output.size());
    if (buf_size >= needed && inline_output.size() >= needed) {
        std::memcpy(inline_output.data(), items.data(), needed);
    }
    std::fill(output.begin(), output.end(), u8{0});
    std::copy_n(input.begin(), std::min(input.size(), output.size()), output.begin());
    if (output.size() >= sizeof(needed)) {
        std::memcpy(output.data(), &needed, sizeof(needed));
    }
    return NvResult::Success;
}

void nvhost_ctrl_gpu::OnOpen(NvCore::SessionId session_id, DeviceFD fd) {}
void nvhost_ctrl_gpu::OnClose(DeviceFD fd) {}

namespace {

constexpr u64 Nx2CharacteristicsSize = 0xD0;

template <typename GC>
void ApplyNx2Characteristics(GC& gc) {
    gc.arch = 0x170;
    gc.impl = 0xE;
    gc.num_tpc_per_gpc = 0x6;
    gc.sm_arch_sm_version = 0x808;
    gc.sm_arch_spa_version = 0x808;
    gc.threed_class = 0xC797;
    gc.compute_class = 0xC7C0;
    gc.gpfifo_class = 0xC56F;
    gc.dma_copy_class = 0xC7B5;
    gc.chipname = 0x6631306167;
    gc.flags |= 0x100;
    gc.flags |= 1ULL << 22;
    gc.flags |= 1ULL << 26;
    gc.flags |= 1ULL << 34;
    static const bool remap = [] {
        const char* value = Common::Switch::Get("EDEN_NX2_SPARSE_REMAP");
        return value == nullptr || value[0] != '0';
    }();
    if (remap) {
        gc.flags |= 1ULL << 35;
    }
    gc.flags |= 0x1FULL << 40;

    auto* const raw = reinterpret_cast<u8*>(&gc);
    for (size_t off = 0x70; off <= 0x80; off += 2) {
        const s16 version = 0x40;
        std::memcpy(raw + off, &version, sizeof(version));
    }
}

void ApplyNx2CharacteristicsTail(std::span<u8> block) {
    constexpr size_t MaxSubcontextsOffset = 0xb4;
    constexpr u32 MaxSubcontexts = 64;
    if (block.size() >= MaxSubcontextsOffset + sizeof(MaxSubcontexts)) {
        std::memcpy(block.data() + MaxSubcontextsOffset, &MaxSubcontexts, sizeof(MaxSubcontexts));
    }
}

}

NvResult nvhost_ctrl_gpu::GetCharacteristics1(IoctlCharacteristics& params) {
    LOG_DEBUG(Service_NVDRV, "called");
    params.gc.arch = 0x120;
    params.gc.impl = 0xb;
    params.gc.rev = 0xa1;
    params.gc.num_gpc = 0x1;
    params.gc.l2_cache_size = 0x40000;
    params.gc.on_board_video_memory_size = 0x0;
    params.gc.num_tpc_per_gpc = 0x2;
    params.gc.bus_type = 0x20;
    params.gc.big_page_size = 0x20000;
    params.gc.compression_page_size = 0x20000;
    params.gc.pde_coverage_bit_count = 0x1B;
    params.gc.available_big_page_sizes = 0x30000;
    params.gc.gpc_mask = 0x1;
    params.gc.sm_arch_sm_version = 0x503;
    params.gc.sm_arch_spa_version = 0x503;
    params.gc.sm_arch_warp_count = 0x80;
    params.gc.gpu_va_bit_count = 0x28;
    params.gc.reserved = 0x0;
    params.gc.flags = 0x55;
    params.gc.twod_class = 0x902D;
    params.gc.threed_class = 0xB197;
    params.gc.compute_class = 0xB1C0;
    params.gc.gpfifo_class = 0xB06F;
    params.gc.inline_to_memory_class = 0xA140;
    params.gc.dma_copy_class = 0xB0B5;
    params.gc.max_fbps_count = 0x1;
    params.gc.fbp_en_mask = 0x0;
    params.gc.max_ltc_per_fbp = 0x2;
    params.gc.max_lts_per_ltc = 0x1;
    params.gc.max_tex_per_tpc = 0x0;
    params.gc.max_gpc_count = 0x1;
    params.gc.rop_l2_en_mask_0 = 0x21D70;
    params.gc.rop_l2_en_mask_1 = 0x0;
    params.gc.chipname = 0x6230326D67;
    params.gc.gr_compbit_store_base_hw = 0x0;
    params.gpu_characteristics_buf_size = 0xA0;
    params.gpu_characteristics_buf_addr = 0xdeadbeef;
    return NvResult::Success;
}

NvResult nvhost_ctrl_gpu::GetCharacteristics3(
    IoctlCharacteristics& params, std::span<IoctlGpuCharacteristics> gpu_characteristics) {
    LOG_DEBUG(Service_NVDRV, "called, buf_size={:#x}", params.gpu_characteristics_buf_size);
    const bool nx2 = params.gpu_characteristics_buf_size >= Nx2CharacteristicsSize;

    params.gc.arch = 0x120;
    params.gc.impl = 0xb;
    params.gc.rev = 0xa1;
    params.gc.num_gpc = 0x1;
    params.gc.l2_cache_size = 0x40000;
    params.gc.on_board_video_memory_size = 0x0;
    params.gc.num_tpc_per_gpc = 0x2;
    params.gc.bus_type = 0x20;
    params.gc.big_page_size = 0x20000;
    params.gc.compression_page_size = 0x20000;
    params.gc.pde_coverage_bit_count = 0x1B;
    params.gc.available_big_page_sizes = 0x30000;
    params.gc.gpc_mask = 0x1;
    params.gc.sm_arch_sm_version = 0x503;
    params.gc.sm_arch_spa_version = 0x503;
    params.gc.sm_arch_warp_count = 0x80;
    params.gc.gpu_va_bit_count = 0x28;
    params.gc.reserved = 0x0;
    params.gc.flags = 0x55;
    params.gc.twod_class = 0x902D;
    params.gc.threed_class = 0xB197;
    params.gc.compute_class = 0xB1C0;
    params.gc.gpfifo_class = 0xB06F;
    params.gc.inline_to_memory_class = 0xA140;
    params.gc.dma_copy_class = 0xB0B5;
    params.gc.max_fbps_count = 0x1;
    params.gc.fbp_en_mask = 0x0;
    params.gc.max_ltc_per_fbp = 0x2;
    params.gc.max_lts_per_ltc = 0x1;
    params.gc.max_tex_per_tpc = 0x0;
    params.gc.max_gpc_count = 0x1;
    params.gc.rop_l2_en_mask_0 = 0x21D70;
    params.gc.rop_l2_en_mask_1 = 0x0;
    params.gc.chipname = 0x6230326D67;
    params.gc.gr_compbit_store_base_hw = 0x0;
    params.gpu_characteristics_buf_size = 0xA0;
    params.gpu_characteristics_buf_addr = 0xdeadbeef;
    if (nx2) {
        nx2_caller = true;
        g_nx2_driver = true;
        Tegra::g_nx2_ampere = true;
        ApplyNx2Characteristics(params.gc);
        params.gpu_characteristics_buf_size = Nx2CharacteristicsSize;
        LOG_WARNING(Service_NVDRV, "Switch 2 caller, reporting Ampere chip 0x17E");
    }
    if (!gpu_characteristics.empty()) {
        gpu_characteristics.front() = params.gc;
    }
    return NvResult::Success;
}

NvResult nvhost_ctrl_gpu::GetTPCMasks1(IoctlGpuGetTpcMasksArgs& params) {
    LOG_DEBUG(Service_NVDRV, "called, mask_buffer_size={:#x}", params.mask_buffer_size);
    if (params.mask_buffer_size != 0) {
        params.tcp_mask = 3;
    }
    return NvResult::Success;
}

NvResult nvhost_ctrl_gpu::GetTPCMasks3(IoctlGpuGetTpcMasksArgs& params, std::span<u32> tpc_mask) {
    LOG_DEBUG(Service_NVDRV, "called, mask_buffer_size={:#x}", params.mask_buffer_size);
    if (params.mask_buffer_size != 0) {
        params.tcp_mask = 3;
    }
    if (!tpc_mask.empty()) {
        tpc_mask.front() = params.tcp_mask;
    }
    return NvResult::Success;
}

NvResult nvhost_ctrl_gpu::GetActiveSlotMask(IoctlActiveSlotMask& params) {
    LOG_DEBUG(Service_NVDRV, "called");

    params.slot = 0x07;
    params.mask = 0x01;
    return NvResult::Success;
}

NvResult nvhost_ctrl_gpu::PmuGetGpuLoad(IoctlPmuGetLoad& params) {
    LOG_WARNING(Service_NVDRV, "(stubbed) called");
    params.pmu_gpu_load = 100;
    return NvResult::Success;
}

NvResult nvhost_ctrl_gpu::ZCullGetCtxSize(IoctlZcullGetCtxSize& params) {
    LOG_DEBUG(Service_NVDRV, "called");
    params.size = 0x1;
    return NvResult::Success;
}

NvResult nvhost_ctrl_gpu::ZCullGetInfo(IoctlNvgpuGpuZcullGetInfoArgs& params) {
    LOG_DEBUG(Service_NVDRV, "called");
    params.width_align_pixels = 0x20;
    params.height_align_pixels = 0x20;
    params.pixel_squares_by_aliquots = 0x400;
    params.aliquot_total = 0x800;
    params.region_byte_multiplier = 0x20;
    params.region_header_size = 0x20;
    params.subregion_header_size = 0xc0;
    params.subregion_width_align_pixels = 0x20;
    params.subregion_height_align_pixels = 0x40;
    params.subregion_count = 0x10;
    return NvResult::Success;
}

NvResult nvhost_ctrl_gpu::ZBCSetTable(IoctlZbcSetTable& params) {
    if (params.type > supported_types) {
        LOG_ERROR(Service_NVDRV, "ZBCSetTable: invalid type {:#x}", params.type);
        return NvResult::BadParameter;
    }

    std::scoped_lock lk(zbc_mutex);

    switch (static_cast<ZBCTypes>(params.type)) {
        case ZBCTypes::color: {
            ZbcColorEntry color_entry{};
            std::copy_n(std::begin(params.color_ds), color_entry.color_ds.size(), color_entry.color_ds.begin());
            std::copy_n(std::begin(params.color_l2), color_entry.color_l2.size(), color_entry.color_l2.begin());
            color_entry.format = params.format;
            color_entry.ref_cnt = 1u;

            auto color_it = std::ranges::find_if(zbc_colors,
                                                 [&](const ZbcColorEntry& color_in_question) {
                                                     return color_entry.format == color_in_question.format &&
                                                            color_entry.color_ds == color_in_question.color_ds &&
                                                            color_entry.color_l2 == color_in_question.color_l2;
                                                 });

            if (color_it != zbc_colors.end()) {
                ++color_it->ref_cnt;
                LOG_DEBUG(Service_NVDRV, "ZBCSetTable: reused color entry fmt={:#x}, ref_cnt={:#x}",
                          params.format, color_it->ref_cnt);
            } else {
                zbc_colors.push_back(color_entry);
                LOG_DEBUG(Service_NVDRV, "ZBCSetTable: added color entry fmt={:#x}, index={:#x}",
                          params.format, zbc_colors.size() - 1);
            }
            break;
        }
        case ZBCTypes::depth: {
            ZbcDepthEntry depth_entry{params.depth, params.format, 1u};

            auto depth_it = std::ranges::find_if(zbc_depths,
                                                 [&](const ZbcDepthEntry& depth_entry_in_question) {
                                                     return depth_entry.format == depth_entry_in_question.format &&
                                                            depth_entry.depth == depth_entry_in_question.depth;
                                                 });

            if (depth_it != zbc_depths.end()) {
                ++depth_it->ref_cnt;
                LOG_DEBUG(Service_NVDRV, "ZBCSetTable: reused depth entry fmt={:#x}, ref_cnt={:#x}",
                          depth_entry.format, depth_it->ref_cnt);
            } else {
                zbc_depths.push_back(depth_entry);
                LOG_DEBUG(Service_NVDRV, "ZBCSetTable: added depth entry fmt={:#x}, index={:#x}",
                          depth_entry.format, zbc_depths.size() - 1);
            }
        }
    }

    return NvResult::Success;
}

NvResult nvhost_ctrl_gpu::ZBCQueryTable(IoctlZbcQueryTable& params) {
    if (params.type > supported_types) {
        LOG_ERROR(Service_NVDRV, "ZBCQueryTable: invalid type {:#x}", params.type);
        return NvResult::BadParameter;
    }

    std::scoped_lock lk(zbc_mutex);

    switch (static_cast<ZBCTypes>(params.type)) {
        case ZBCTypes::color: {
            if (params.index_size >= zbc_colors.size()) {
                LOG_ERROR(Service_NVDRV, "ZBCQueryTable: invalid color index {:#x}", params.index_size);
                return NvResult::BadParameter;
            }

            const auto& colors = zbc_colors[params.index_size];
            std::copy_n(colors.color_ds.begin(), colors.color_ds.size(), std::begin(params.color_ds));
            std::copy_n(colors.color_l2.begin(), colors.color_l2.size(), std::begin(params.color_l2));
            params.depth = 0;
            params.ref_cnt = colors.ref_cnt;
            params.format = colors.format;
            params.index_size = static_cast<u32>(zbc_colors.size());
            break;
        }
        case ZBCTypes::depth: {
            if (params.index_size >= zbc_depths.size()) {
                LOG_ERROR(Service_NVDRV, "ZBCQueryTable: invalid depth index {:#x}", params.index_size);
                return NvResult::BadParameter;
            }

            const auto& depth_entry = zbc_depths[params.index_size];
            std::fill(std::begin(params.color_ds), std::end(params.color_ds), 0);
            std::fill(std::begin(params.color_l2), std::end(params.color_l2), 0);
            params.depth = depth_entry.depth;
            params.ref_cnt = depth_entry.ref_cnt;
            params.format = depth_entry.format;
            params.index_size = static_cast<u32>(zbc_depths.size());
        }
    }

    return NvResult::Success;
}

NvResult nvhost_ctrl_gpu::FlushL2(IoctlFlushL2& params) {
    LOG_DEBUG(Service_NVDRV, "called {:#x}", params.flush);
    return NvResult::Success;
}

NvResult nvhost_ctrl_gpu::GetGpuTime(IoctlGetGpuTime& params) {
    LOG_DEBUG(Service_NVDRV, "called");
    const auto& timing = system.CoreTiming();
    params.gpu_time = Settings::CurrentProgramIsSwitch2()
                          ? static_cast<u64>(timing.GetGlobalTimeNs().count())
                          : timing.GetGPUTicks();
    return NvResult::Success;
}

Kernel::KEvent* nvhost_ctrl_gpu::QueryEvent(u32 event_id) {
    switch (event_id) {
    case 1:
        return error_notifier_event;
    case 2:
        return unknown_event;
    default:
        LOG_CRITICAL(Service_NVDRV, "Unknown Ctrl GPU Event {}", event_id);
        return nullptr;
    }
}

}

#pragma GCC diagnostic ignored "-Wunused-variable"
// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "common/assert.h"
#include "common/logging.h"
#include "common/switches.h"
#include "core/core.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/service/nvdrv_types.h"
#include "core/hle/service/nvdrv.h"
#include "core/hle/service/nvdrv_types.h"
#include "core/hle/service/nvdrv.h"
#include "core/hle/service/nvdrv.h"
#include "core/hle/service/nvdrv_types.h"
#include "core/hle/service/nvdrv.h"
#include "core/memory.h"
#include "video_core/engines/puller.h"
#include "video_core/gpu.h"
#include "video_core/host1x/host1x.h"
#include "video_core/memory_manager.h"

namespace Service::Nvidia::Devices {
namespace {
Tegra::CommandHeader BuildFenceAction(Tegra::Engines::Puller::FenceOperation op, u32 syncpoint_id) {
    Tegra::Engines::Puller::FenceAction result{};
    result.op.Assign(op);
    result.syncpoint_id.Assign(syncpoint_id);
    return {result.raw};
}
}

nvhost_gpu::nvhost_gpu(Core::System& system_, EventInterface& events_interface_,
                       NvCore::Container& core_)
    : nvdevice{system_}, events_interface{events_interface_}, core{core_},
      syncpoint_manager{core_.GetSyncpointManager()}, nvmap{core.GetNvMapFile()},
      channel_state{system.GPU().AllocateChannel()} {
    channel_syncpoint = syncpoint_manager.AllocateSyncpoint(false);
    sm_exception_breakpoint_int_report_event =
        events_interface.CreateEvent("GpuChannelSMExceptionBreakpointInt");
    sm_exception_breakpoint_pause_report_event =
        events_interface.CreateEvent("GpuChannelSMExceptionBreakpointPause");
    error_notifier_event = events_interface.CreateEvent("GpuChannelErrorNotifier");
}

nvhost_gpu::~nvhost_gpu() {
    system.GPU().ReleaseChannel(*channel_state);
    events_interface.FreeEvent(sm_exception_breakpoint_int_report_event);
    events_interface.FreeEvent(sm_exception_breakpoint_pause_report_event);
    events_interface.FreeEvent(error_notifier_event);
    for (auto& [id, event] : nx2_events) {
        events_interface.FreeEvent(event);
    }
    syncpoint_manager.FreeSyncpoint(channel_syncpoint);
}

NvResult nvhost_gpu::Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                            std::span<u8> output) {
    switch (command.group) {
    case 0x0:
        switch (command.cmd) {
        case 0x3:
            return WrapFixed(this, &nvhost_gpu::GetWaitbase, input, output);
        default:
            break;
        }
        break;
    case 'H':
        switch (command.cmd) {
        case 0x1:
            return WrapFixed(this, &nvhost_gpu::SetNVMAPfd, input, output);
        case 0x3:
            return WrapFixed(this, &nvhost_gpu::ChannelSetTimeout, input, output);
        case 0x8:
            return WrapFixedVariable(this, &nvhost_gpu::SubmitGPFIFOBase1, input, output, fd, false);
        case 0x9:
            return WrapFixed(this, &nvhost_gpu::AllocateObjectContext, input, output);
        case 0xb:
            return WrapFixed(this, &nvhost_gpu::ZCullBind, input, output);
        case 0xc:
            return WrapFixed(this, &nvhost_gpu::SetErrorNotifier, input, output);
        case 0xd:
            return WrapFixed(this, &nvhost_gpu::SetChannelPriority, input, output);
        case 0x18:
            return WrapFixed(this, &nvhost_gpu::AllocGPFIFOEx, input, output, fd);
        case 0x1a:
            return WrapFixed(this, &nvhost_gpu::AllocGPFIFOEx2, input, output, fd);
        case 0x1b:
            return WrapFixedVariable(this, &nvhost_gpu::SubmitGPFIFOBase1, input, output, fd, true);
        case 0x1d:
            return WrapFixed(this, &nvhost_gpu::ChannelSetTimeslice, input, output);
        default:
            break;
        }
        break;
    case 'G':
        switch (command.cmd) {
        case 0x14:
            return WrapFixed(this, &nvhost_gpu::SetClientData, input, output);
        case 0x15:
            return WrapFixed(this, &nvhost_gpu::GetClientData, input, output);
        default:
            break;
        }
        break;
    }
    if (g_nx2_driver) {
        return Nx2UnknownIoctl("nvhost-gpu", command, input, output);
    }
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
};

NvResult nvhost_gpu::Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                            std::span<const u8> inline_input, std::span<u8> output) {
    switch (command.group) {
    case 'H':
        switch (command.cmd) {
        case 0x1b:
            return WrapFixedInlIn(this, &nvhost_gpu::SubmitGPFIFOBase2, input, inline_input,
                                  output);
        }
        break;
    }
    if (g_nx2_driver) {
        return Nx2UnknownIoctl("nvhost-gpu", command, input, output);
    }
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_gpu::Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input,
                            std::span<u8> output, std::span<u8> inline_output) {
    if (g_nx2_driver) {
        std::fill(inline_output.begin(), inline_output.end(), u8{0});
        return Nx2UnknownIoctl("nvhost-gpu", command, input, output);
    }
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

void nvhost_gpu::OnOpen(NvCore::SessionId session_id, DeviceFD fd) {
    sessions[fd] = session_id;
}

void nvhost_gpu::OnClose(DeviceFD fd) {
    sessions.erase(fd);
}

NvResult nvhost_gpu::SetNVMAPfd(IoctlSetNvmapFD& params) {
    LOG_DEBUG(Service_NVDRV, "called, fd={}", params.nvmap_fd);

    nvmap_fd = params.nvmap_fd;
    return NvResult::Success;
}

NvResult nvhost_gpu::SetClientData(IoctlClientData& params) {
    LOG_DEBUG(Service_NVDRV, "called");
    user_data = params.data;
    return NvResult::Success;
}

NvResult nvhost_gpu::GetClientData(IoctlClientData& params) {
    LOG_DEBUG(Service_NVDRV, "called");
    params.data = user_data;
    return NvResult::Success;
}

NvResult nvhost_gpu::ZCullBind(IoctlZCullBind& params) {
    zcull_params = params;
    LOG_DEBUG(Service_NVDRV, "called, gpu_va={:X}, mode={:X}", zcull_params.gpu_va,
              zcull_params.mode);
    return NvResult::Success;
}

NvResult nvhost_gpu::SetErrorNotifier(IoctlSetErrorNotifier& params) {
    LOG_WARNING(Service_NVDRV, "(STUBBED) called, offset={:X}, size={:X}, mem={:X}", params.offset,
                params.size, params.mem);
    return NvResult::Success;
}

NvResult nvhost_gpu::SetChannelPriority(IoctlChannelSetPriority& params) {
    channel_priority = params.priority;
    LOG_INFO(Service_NVDRV, "called, priority={:X}", channel_priority);

    switch (static_cast<ChannelPriority>(channel_priority)) {
    case ChannelPriority::Low: channel_timeslice = 1300; break;
    case ChannelPriority::Medium: channel_timeslice = 2600; break;
    case ChannelPriority::High: channel_timeslice = 5200; break;
    default : return NvResult::BadParameter;
    }

    return NvResult::Success;
}

NvResult nvhost_gpu::AllocGPFIFOEx(IoctlAllocGpfifoEx& params, DeviceFD fd) {
    LOG_DEBUG(Service_NVDRV, "called, num_entries={:X}, flags={:X}, reserved1={:X}, "
              "reserved2={:X}, reserved3={:X}",
              params.num_entries, params.flags, params.reserved[0], params.reserved[1],
              params.reserved[2]);

    if (channel_state->initialized) {
        LOG_DEBUG(Service_NVDRV, "Channel already initialized; AllocGPFIFOEx returning AlreadyAllocated");
        return NvResult::AlreadyAllocated;
    }

    u64 program_id{};
    if (auto* const session = core.GetSession(sessions[fd]); session != nullptr) {
        program_id = session->process->GetProgramId();
    }

    channel_state->program_id = program_id;

    if (!channel_state->memory_manager) {
        params.fence_out = syncpoint_manager.GetSyncpointFence(channel_syncpoint);
        return NvResult::Success;
    }

    system.GPU().InitChannel(*channel_state, program_id);

    params.fence_out = syncpoint_manager.GetSyncpointFence(channel_syncpoint);

    return NvResult::Success;
}

NvResult nvhost_gpu::AllocGPFIFOEx2(IoctlAllocGpfifoEx& params, DeviceFD fd) {
    LOG_DEBUG(Service_NVDRV,
              "called, num_entries={:X}, flags={:X}, reserved1={:X}, "
              "reserved2={:X}, reserved3={:X}",
              params.num_entries, params.flags, params.reserved[0], params.reserved[1],
              params.reserved[2]);

    if (channel_state->initialized) {
        LOG_DEBUG(Service_NVDRV, "Channel already initialized; AllocGPFIFOEx2 returning AlreadyAllocated");
        return NvResult::AlreadyAllocated;
    }

    u64 program_id{};
    if (auto* const session = core.GetSession(sessions[fd]); session != nullptr) {
        program_id = session->process->GetProgramId();
    }

    channel_state->program_id = program_id;

    if (!channel_state->memory_manager) {
        params.fence_out = syncpoint_manager.GetSyncpointFence(channel_syncpoint);
        return NvResult::Success;
    }

    system.GPU().InitChannel(*channel_state, program_id);

    params.fence_out = syncpoint_manager.GetSyncpointFence(channel_syncpoint);

    return NvResult::Success;
}

s32_le nvhost_gpu::GetObjectContextClassNumberIndex(CtxClasses class_number) {
    constexpr s32_le invalid_class_number_index = -1;
    switch (class_number) {
    case CtxClasses::Ctx2D: return 0;
    case CtxClasses::Ctx3D: return 1;
    case CtxClasses::CtxCompute: return 2;
    case CtxClasses::CtxKepler: return 3;
    case CtxClasses::CtxDMA: return 4;
    case CtxClasses::CtxChannelGPFIFO: return 5;
    default: return invalid_class_number_index;
    }
}

NvResult nvhost_gpu::AllocateObjectContext(IoctlAllocObjCtx& params) {
    LOG_DEBUG(Service_NVDRV, "called, class_num={:#x}, flags={:#x}, obj_id={:#x}", params.class_num,
              params.flags, params.obj_id);

    if (!channel_state) {
        LOG_ERROR(Service_NVDRV, "No channel state available!");
        return NvResult::InvalidState;
    }

    std::scoped_lock lk(channel_mutex);

    if (params.flags) {
        LOG_WARNING(Service_NVDRV, "non-zero flags={:#x} for class={:#x}", params.flags,
                    params.class_num);

        constexpr u32 allowed_mask{};
        params.flags = allowed_mask;
    }

    if (g_nx2_driver) {
        u32 mapped = params.class_num;
        switch (params.class_num) {
        case 0xC797: case 0xC697: case 0xC597: mapped = static_cast<u32>(CtxClasses::Ctx3D); break;
        case 0xC7C0: case 0xC6C0: case 0xC5C0: mapped = static_cast<u32>(CtxClasses::CtxCompute); break;
        case 0xC7B5: case 0xC6B5: case 0xC5B5: mapped = static_cast<u32>(CtxClasses::CtxDMA); break;
        case 0xC56F: case 0xC76F: mapped = static_cast<u32>(CtxClasses::CtxChannelGPFIFO); break;
        case 0: {
            for (const auto candidate : {CtxClasses::Ctx3D, CtxClasses::CtxCompute, CtxClasses::CtxDMA,
                                         CtxClasses::Ctx2D, CtxClasses::CtxKepler}) {
                const auto index = GetObjectContextClassNumberIndex(candidate);
                if (index >= 0 && !ctxObjs[index].has_value()) {
                    mapped = static_cast<u32>(candidate);
                    break;
                }
            }
            break;
        }
        default:
            break;
        }
        if (mapped != params.class_num) {
            LOG_WARNING(Service_NVDRV, "Switch 2 object class {:#x} -> {:#x}", params.class_num, mapped);
            params.class_num = mapped;
        }
    }

    s32_le ctx_class_number_index =
        GetObjectContextClassNumberIndex(static_cast<CtxClasses>(params.class_num));
    if (ctx_class_number_index < 0) {
        LOG_ERROR(Service_NVDRV, "Invalid class number for object context: {:#x}",
                  params.class_num);
        return NvResult::BadParameter;
    }

    if (ctxObjs[ctx_class_number_index].has_value()) {
        LOG_WARNING(Service_NVDRV, "Object context for class {:#x} already allocated on this channel",
                    params.class_num);
        return NvResult::AlreadyAllocated;
    }

    ctxObjs[ctx_class_number_index] = params;

    return NvResult::Success;
}

static boost::container::small_vector<Tegra::CommandHeader, 512> BuildWaitCommandList(
    NvFence fence) {
    return {
        Tegra::BuildCommandHeader(Tegra::BufferMethods::SyncpointPayload, 1,
                                  Tegra::SubmissionMode::Increasing),
        {fence.value},
        Tegra::BuildCommandHeader(Tegra::BufferMethods::SyncpointOperation, 1,
                                  Tegra::SubmissionMode::Increasing),
        BuildFenceAction(Tegra::Engines::Puller::FenceOperation::Acquire, fence.id),
    };
}

static boost::container::small_vector<Tegra::CommandHeader, 512> BuildIncrementCommandList(
    NvFence fence) {
    boost::container::small_vector<Tegra::CommandHeader, 512> result{
        Tegra::BuildCommandHeader(Tegra::BufferMethods::SyncpointPayload, 1,
                                  Tegra::SubmissionMode::Increasing),
        {}};

    for (u32 count = 0; count < 2; ++count) {
        result.push_back(Tegra::BuildCommandHeader(Tegra::BufferMethods::SyncpointOperation, 1,
                                                   Tegra::SubmissionMode::Increasing));
        result.push_back(
            BuildFenceAction(Tegra::Engines::Puller::FenceOperation::Increment, fence.id));
    }

    return result;
}

static boost::container::small_vector<Tegra::CommandHeader, 512> BuildIncrementCountCommandList(
    NvFence fence, u32 count) {
    boost::container::small_vector<Tegra::CommandHeader, 512> result{
        Tegra::BuildCommandHeader(Tegra::BufferMethods::WaitForIdle, 1,
                                  Tegra::SubmissionMode::Increasing),
        {},
        Tegra::BuildCommandHeader(Tegra::BufferMethods::SyncpointPayload, 1,
                                  Tegra::SubmissionMode::Increasing),
        {}};
    for (u32 i = 0; i < count; ++i) {
        result.push_back(Tegra::BuildCommandHeader(Tegra::BufferMethods::SyncpointOperation, 1,
                                                   Tegra::SubmissionMode::Increasing));
        result.push_back(
            BuildFenceAction(Tegra::Engines::Puller::FenceOperation::Increment, fence.id));
    }
    return result;
}

static boost::container::small_vector<Tegra::CommandHeader, 512> BuildIncrementWithWfiCommandList(
    NvFence fence) {
    boost::container::small_vector<Tegra::CommandHeader, 512> result{
        Tegra::BuildCommandHeader(Tegra::BufferMethods::WaitForIdle, 1,
                                  Tegra::SubmissionMode::Increasing),
        {}};
    auto increment_list{BuildIncrementCommandList(fence)};
    result.insert(result.end(), increment_list.begin(), increment_list.end());
    return result;
}

NvResult nvhost_gpu::SubmitGPFIFOImpl(IoctlSubmitGpfifo& params, Tegra::CommandList&& entries) {
    LOG_TRACE(Service_NVDRV, "called, gpfifo={:X}, num_entries={:X}, flags={:X}", params.address,
              params.num_entries, params.flags.raw);

    auto& gpu = system.GPU();

    std::scoped_lock lock(channel_mutex);

    if (!channel_state->initialized && channel_state->memory_manager) {
        system.GPU().InitChannel(*channel_state, channel_state->program_id);
    }

    const auto bind_id = channel_state->bind_id;

    if (g_nx2_driver) {
        for ([[maybe_unused]] const auto& entry : entries.command_lists) {
            LOG_TRACE(Service_NVDRV, "nx2 GPFIFO entry raw={:#018x} addr={:#x} size={:#x}", entry.raw,
                     entry.addr.Value(), entry.size.Value());
        }
        static const bool check = Common::Switch::Get("EDEN_NX2_PB_CHECK") != nullptr;
        if (check) {
            std::vector<u32> words;
            for (const auto& entry : entries.command_lists) {
                words.resize(entry.size);
                system.ApplicationMemory().ReadBlock(entry.addr.Value(), words.data(),
                                                     words.size() * sizeof(u32));
                entries.submit_hashes.push_back(Tegra::HashPushbufferWords(words));
            }
        }
        static const bool snapshot = [] {
            const char* value = Common::Switch::Get("EDEN_NX2_PB_SNAPSHOT");
            return value == nullptr || value[0] != '0';
        }();
        if (snapshot && channel_state->memory_manager && channel_state->payload) {
            entries.snapshot_suspensions =
                channel_state->payload->dma_pusher.suspensions.load(std::memory_order_acquire);
            size_t words = 0;
            for (const auto& entry : entries.command_lists) {
                words += entry.size;
            }
            entries.submitted_words.resize(words);
            entries.submitted_offsets.reserve(entries.command_lists.size());
            static std::atomic<u64> counted_entries{};
            static std::atomic<u64> deferred_total{};
            const u64 first = counted_entries.fetch_add(entries.command_lists.size(),
                                                        std::memory_order_relaxed);
            size_t offset = 0;
            for (u32 i = 0; i < entries.command_lists.size(); ++i) {
                const auto& entry = entries.command_lists[i];
                entries.submitted_offsets.push_back(static_cast<u32>(offset));
                const u64 bytes = static_cast<u64>(entry.size) * sizeof(u32);
                if (system.GPU().IsMapPending(entry.addr, bytes)) {
                    entries.deferred_entries.push_back(i);
                    if (const u64 deferred = ++deferred_total; deferred <= 8 || deferred % 1000 == 0) {
                        LOG_INFO(Service_NVDRV,
                                 "Command list entry {:#x}+{:#x} is behind a queued GPU map and is "
                                 "copied after it ({} of {} entries so far)",
                                 u64{entry.addr}, bytes, deferred, first + i + 1);
                    }
                } else {
                    channel_state->memory_manager->ReadBlockUnsafe(
                        entry.addr, entries.submitted_words.data() + offset,
                        entry.size * sizeof(u32));
                }
                offset += entry.size;
            }
        }
    }

    auto& flags = params.flags;

    if (flags.fence_wait.Value()) {
        if (flags.increment_value.Value()) {
            return NvResult::BadParameter;
        }

        if (!syncpoint_manager.IsFenceSignalled(params.fence)) {
            gpu.PushGPUEntries(bind_id, Tegra::CommandList{BuildWaitCommandList(params.fence)});
        }
    }

    params.fence.id = channel_syncpoint;

    u32 increment{(flags.fence_increment.Value() != 0 ? 2 : 0) +
                  (flags.increment_value.Value() != 0 ? params.fence.value : 0)};
    params.fence.value = syncpoint_manager.IncrementSyncpointMaxExt(channel_syncpoint, increment);
    gpu.PushGPUEntries(bind_id, std::move(entries));

    if (g_nx2_driver && !flags.fence_increment.Value() && increment > 0) {
        gpu.PushGPUEntries(bind_id,
                           Tegra::CommandList{BuildIncrementCountCommandList(params.fence, increment)});
    }

    if (flags.fence_increment.Value()) {
        if (flags.suppress_wfi.Value()) {
            gpu.PushGPUEntries(bind_id,
                               Tegra::CommandList{BuildIncrementCommandList(params.fence)});
        } else {
            gpu.PushGPUEntries(bind_id,
                               Tegra::CommandList{BuildIncrementWithWfiCommandList(params.fence)});
        }
    }

    if (g_nx2_driver) {
        LOG_TRACE(Service_NVDRV,
                 "nx2 SubmitGPFIFO entries={} flags={:#x} fence_out=({}, {}) guest_value={}",
                 params.num_entries, flags.raw, params.fence.id, params.fence.value,
                 system.Host1x().GetSyncpointManager().GetGuestSyncpointValue(params.fence.id));
    }
    flags.raw = 0;

    return NvResult::Success;
}

bool nvhost_gpu::InitChannelForSaveState() {
    std::scoped_lock lock(channel_mutex);
    if (!channel_state->initialized) {
        if (!channel_state->memory_manager) {
            return false;
        }
        system.GPU().InitChannel(*channel_state, channel_state->program_id);
    }
    return true;
}

Core::Memory::Memory& nvhost_gpu::GetSessionMemory(DeviceFD fd) {
    if (const auto it = sessions.find(fd); it != sessions.end())
        if (auto* const session = core.GetSession(it->second);
            session != nullptr && session->process != nullptr)
            return session->process->GetMemory();

    LOG_ERROR(Service_NVDRV, "No session for fd={}, falling back to application memory", fd);
    return system.ApplicationMemory();
}

NvResult nvhost_gpu::SubmitGPFIFOBase1(IoctlSubmitGpfifo& params,
                                       std::span<Tegra::CommandListHeader> commands, DeviceFD fd,
                                       bool kickoff) {
    if (params.num_entries > commands.size()) {
        UNIMPLEMENTED();
        return NvResult::InvalidSize;
    }

    Tegra::CommandList entries(params.num_entries);
    if (kickoff) {
        this->GetSessionMemory(fd).ReadBlock(params.address, entries.command_lists.data(),
                                             params.num_entries * sizeof(Tegra::CommandListHeader));
    } else {
        std::memcpy(entries.command_lists.data(), commands.data(),
                    params.num_entries * sizeof(Tegra::CommandListHeader));
    }

    return SubmitGPFIFOImpl(params, std::move(entries));
}

NvResult nvhost_gpu::SubmitGPFIFOBase2(IoctlSubmitGpfifo& params,
                                       std::span<const Tegra::CommandListHeader> commands) {
    if (params.num_entries > commands.size()) {
        UNIMPLEMENTED();
        return NvResult::InvalidSize;
    }

    Tegra::CommandList entries(params.num_entries);
    std::memcpy(entries.command_lists.data(), commands.data(),
                params.num_entries * sizeof(Tegra::CommandListHeader));
    return SubmitGPFIFOImpl(params, std::move(entries));
}

NvResult nvhost_gpu::GetWaitbase(IoctlGetWaitbase& params) {
    LOG_INFO(Service_NVDRV, "called, unknown={:#x}", params.unknown);

    params.value = 0;
    return NvResult::Success;
}

NvResult nvhost_gpu::ChannelSetTimeout(IoctlChannelSetTimeout& params) {
    LOG_INFO(Service_NVDRV, "called, timeout={:#x}", params.timeout);

    return NvResult::Success;
}

NvResult nvhost_gpu::ChannelSetTimeslice(IoctlSetTimeslice& params) {
    LOG_INFO(Service_NVDRV, "called, timeslice={:#x}", params.timeslice);

    if (params.timeslice < 1000 || params.timeslice > 5000) {
        return NvResult::BadParameter;
    }

    channel_timeslice = params.timeslice;

    return NvResult::Success;
}

Kernel::KEvent* nvhost_gpu::QueryEvent(u32 event_id) {
    switch (event_id) {
    case 1:
        return sm_exception_breakpoint_int_report_event;
    case 2:
        return sm_exception_breakpoint_pause_report_event;
    case 3:
        return error_notifier_event;
    default:
        if (g_nx2_driver) {
            auto*& event = nx2_events[event_id];
            if (event == nullptr) {
                event = events_interface.CreateEvent(fmt::format("GpuChannelNx2Event{}", event_id));
            }
            LOG_WARNING(Service_NVDRV, "(STUBBED) Switch 2 channel event {}", event_id);
            return event;
        }
        LOG_CRITICAL(Service_NVDRV, "Unknown Ctrl GPU Event {}", event_id);
        return nullptr;
    }
}

}

namespace Service::Nvidia::Devices {

nvhost_nvdec::nvhost_nvdec(Core::System& system_, NvCore::Container& core_)
    : nvhost_nvdec_common{system_, core_, NvCore::ChannelType::NvDec} {}
nvhost_nvdec::~nvhost_nvdec() = default;

NvResult nvhost_nvdec::Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                              std::span<u8> output) {
    switch (command.group) {
    case 0x0:
        switch (command.cmd) {
        case 0x01:
            return WrapFixedVariable(this, &nvhost_nvdec::Submit, input, output, fd);
        case 0x02:
            return WrapFixed(this, &nvhost_nvdec::GetSyncpoint, input, output);
        case 0x03:
            return WrapFixed(this, &nvhost_nvdec::GetWaitbase, input, output);
        case 0x07:
            return WrapFixed(this, &nvhost_nvdec::SetSubmitTimeout, input, output);
        case 0x09:
            return WrapFixedVariable(this, &nvhost_nvdec::MapBuffer, input, output, fd);
        case 0x0a:
            return WrapFixedVariable(this, &nvhost_nvdec::UnmapBuffer, input, output);
        case 0x23:
            return WrapFixed(this, &nvhost_nvdec::GetClkRate, input, output);
        default:
            break;
        }
        break;
    case 'H':
        switch (command.cmd) {
        case 0x1:
            return WrapFixed(this, &nvhost_nvdec::SetNVMAPfd, input, output);
        default:
            break;
        }
        break;
    }

    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_nvdec::Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                              std::span<const u8> inline_input, std::span<u8> output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_nvdec::Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input,
                              std::span<u8> output, std::span<u8> inline_output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

void nvhost_nvdec::OnOpen(NvCore::SessionId session_id, DeviceFD fd) {
    LOG_INFO(Service_NVDRV, "NVDEC video stream started");
    system.SetNVDECActive(true);
    sessions[fd] = session_id;
    host1x.StartDevice(fd, Tegra::Host1x::ChannelType::NvDec, channel_syncpoint);
}

void nvhost_nvdec::OnClose(DeviceFD fd) {
    LOG_INFO(Service_NVDRV, "NVDEC video stream ended");
    host1x.StopDevice(fd, Tegra::Host1x::ChannelType::NvDec);
    system.SetNVDECActive(false);
    auto it = sessions.find(fd);
    if (it != sessions.end()) {
        sessions.erase(it);
    }
}

}

namespace Service::Nvidia::Devices {

namespace {
template <typename T>
std::size_t SliceVectors(std::span<const u8> input, std::vector<T>& dst, std::size_t count,
                         std::size_t offset) {
    if (dst.empty()) {
        return 0;
    }
    const size_t bytes_copied = count * sizeof(T);
    if (input.size() < offset + bytes_copied) {
        return 0;
    }
    std::memcpy(dst.data(), input.data() + offset, bytes_copied);
    return bytes_copied;
}

template <typename T>
std::size_t WriteVectors(std::span<u8> dst, const std::vector<T>& src, std::size_t offset) {
    if (src.empty()) {
        return 0;
    }
    const size_t bytes_copied = src.size() * sizeof(T);
    if (dst.size() < offset + bytes_copied) {
        return 0;
    }
    std::memcpy(dst.data() + offset, src.data(), bytes_copied);
    return bytes_copied;
}
}

nvhost_nvdec_common::nvhost_nvdec_common(Core::System& system_, NvCore::Container& core_,
                                         NvCore::ChannelType channel_type_)
    : nvdevice{system_}, host1x{system_.Host1x()}, core{core_},
      syncpoint_manager{core.GetSyncpointManager()}, nvmap{core.GetNvMapFile()},
      channel_type{channel_type_} {
    auto& syncpts_accumulated = core.Host1xDeviceFile().syncpts_accumulated;
    if (syncpts_accumulated.empty()) {
        channel_syncpoint = syncpoint_manager.AllocateSyncpoint(false);
    } else {
        channel_syncpoint = syncpts_accumulated.front();
        syncpts_accumulated.pop_front();
    }
}

nvhost_nvdec_common::~nvhost_nvdec_common() {
    core.Host1xDeviceFile().syncpts_accumulated.push_back(channel_syncpoint);
}

NvResult nvhost_nvdec_common::SetNVMAPfd(IoctlSetNvmapFD& params) {
    LOG_DEBUG(Service_NVDRV, "called, fd={}", params.nvmap_fd);

    nvmap_fd = params.nvmap_fd;
    return NvResult::Success;
}

NvResult nvhost_nvdec_common::Submit(IoctlSubmit& params, std::span<u8> data, DeviceFD fd) {
    LOG_DEBUG(Service_NVDRV, "called NVDEC Submit, cmd_buffer_count={}", params.cmd_buffer_count);

    std::vector<CommandBuffer> command_buffers(params.cmd_buffer_count);
    std::vector<Reloc> relocs(params.relocation_count);
    std::vector<u32> reloc_shifts(params.relocation_count);
    std::vector<SyncptIncr> syncpt_increments(params.syncpoint_count);
    std::vector<u32> fence_thresholds(params.fence_count);

    std::size_t offset = 0;
    offset += SliceVectors(data, command_buffers, params.cmd_buffer_count, offset);
    offset += SliceVectors(data, relocs, params.relocation_count, offset);
    offset += SliceVectors(data, reloc_shifts, params.relocation_count, offset);
    offset += SliceVectors(data, syncpt_increments, params.syncpoint_count, offset);
    offset += SliceVectors(data, fence_thresholds, params.fence_count, offset);

    auto* session = core.GetSession(sessions[fd]);

    for (std::size_t i = 0; i < syncpt_increments.size(); i++) {
        const SyncptIncr& syncpt_incr = syncpt_increments[i];
        fence_thresholds[i] =
            syncpoint_manager.IncrementSyncpointMaxExt(syncpt_incr.id, syncpt_incr.increments);
    }

    for (const auto& cmd_buffer : command_buffers) {
        const auto object = nvmap.GetHandle(cmd_buffer.memory_id);
        ASSERT_OR_EXECUTE(object, return NvResult::InvalidState;);
        Core::Memory::CpuGuestMemory<Tegra::ChCommandHeader,
                                     Core::Memory::GuestMemoryFlags::SafeRead>
            cmdlist(session->process->GetMemory(), object->address + cmd_buffer.offset,
                    cmd_buffer.word_count);
        host1x.PushEntries(fd, std::move(cmdlist));
    }

    offset = 0;
    offset += WriteVectors(data, command_buffers, offset);
    offset += WriteVectors(data, relocs, offset);
    offset += WriteVectors(data, reloc_shifts, offset);
    offset += WriteVectors(data, syncpt_increments, offset);
    offset += WriteVectors(data, fence_thresholds, offset);

    return NvResult::Success;
}

NvResult nvhost_nvdec_common::GetSyncpoint(IoctlGetSyncpoint& params) {
    LOG_DEBUG(Service_NVDRV, "called GetSyncpoint, id={}", params.param);
    params.value = channel_syncpoint;
    return NvResult::Success;
}

NvResult nvhost_nvdec_common::GetWaitbase(IoctlGetWaitbase& params) {
    LOG_DEBUG(Service_NVDRV, "called WAITBASE");
    params.value = 0;
    return NvResult::Success;
}

NvResult nvhost_nvdec_common::MapBuffer(IoctlMapBuffer& params, std::span<MapBufferEntry> entries,
                                        DeviceFD fd) {
    const size_t num_entries = (std::min)(params.num_entries, static_cast<u32>(entries.size()));
    for (size_t i = 0; i < num_entries; i++) {
        DAddr pin_address = nvmap.PinHandle(entries[i].map_handle, true);
        entries[i].map_address = static_cast<u32>(pin_address);
    }

    return NvResult::Success;
}

NvResult nvhost_nvdec_common::UnmapBuffer(IoctlMapBuffer& params,
                                          std::span<MapBufferEntry> entries) {
    const size_t num_entries = (std::min)(params.num_entries, static_cast<u32>(entries.size()));
    for (size_t i = 0; i < num_entries; i++) {
        nvmap.UnpinHandle(entries[i].map_handle);
        entries[i] = {};
    }

    params = {};
    return NvResult::Success;
}

NvResult nvhost_nvdec_common::SetSubmitTimeout(u32 timeout) {
    LOG_WARNING(Service_NVDRV, "(STUBBED) called");
    return NvResult::Success;
}

NvResult nvhost_nvdec_common::GetClkRate(IoctlGetClkRate& params) {
    LOG_WARNING(Service_NVDRV, "(STUBBED) called");
    params.clk_rate = 614400000;
    params.module_id = 0;
    return NvResult::Success;
}

Kernel::KEvent* nvhost_nvdec_common::QueryEvent(u32 event_id) {
    LOG_CRITICAL(Service_NVDRV, "Unknown HOSTX1 Event {}", event_id);
    return nullptr;
}

}

namespace Service::Nvidia::Devices {

nvhost_nvjpg::nvhost_nvjpg(Core::System& system_) : nvdevice{system_} {}
nvhost_nvjpg::~nvhost_nvjpg() = default;

NvResult nvhost_nvjpg::Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                              std::span<u8> output) {
    switch (command.group) {
    case 'H':
        switch (command.cmd) {
        case 0x1:
            return WrapFixed(this, &nvhost_nvjpg::SetNVMAPfd, input, output);
        default:
            break;
        }
        break;
    default:
        break;
    }

    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_nvjpg::Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                              std::span<const u8> inline_input, std::span<u8> output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_nvjpg::Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input,
                              std::span<u8> output, std::span<u8> inline_output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

void nvhost_nvjpg::OnOpen(NvCore::SessionId session_id, DeviceFD fd) {}
void nvhost_nvjpg::OnClose(DeviceFD fd) {}

NvResult nvhost_nvjpg::SetNVMAPfd(IoctlSetNvmapFD& params) {
    LOG_DEBUG(Service_NVDRV, "called, fd={}", params.nvmap_fd);

    nvmap_fd = params.nvmap_fd;
    return NvResult::Success;
}

}

namespace Service::Nvidia::Devices {

nvhost_vic::nvhost_vic(Core::System& system_, NvCore::Container& core_)
    : nvhost_nvdec_common{system_, core_, NvCore::ChannelType::VIC} {}

nvhost_vic::~nvhost_vic() = default;

NvResult nvhost_vic::Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                            std::span<u8> output) {
    switch (command.group) {
    case 0x0:
        switch (command.cmd) {
        case 0x1:
            return WrapFixedVariable(this, &nvhost_vic::Submit, input, output, fd);
        case 0x2:
            return WrapFixed(this, &nvhost_vic::GetSyncpoint, input, output);
        case 0x3:
            return WrapFixed(this, &nvhost_vic::GetWaitbase, input, output);
        case 0x9:
            return WrapFixedVariable(this, &nvhost_vic::MapBuffer, input, output, fd);
        case 0xa:
            return WrapFixedVariable(this, &nvhost_vic::UnmapBuffer, input, output);
        default:
            break;
        }
        break;
    case 'H':
        switch (command.cmd) {
        case 0x1:
            return WrapFixed(this, &nvhost_vic::SetNVMAPfd, input, output);
        default:
            break;
        }
        break;
    default:
        break;
    }

    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_vic::Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                            std::span<const u8> inline_input, std::span<u8> output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvhost_vic::Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input,
                            std::span<u8> output, std::span<u8> inline_output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

void nvhost_vic::OnOpen(NvCore::SessionId session_id, DeviceFD fd) {
    sessions[fd] = session_id;
    host1x.StartDevice(fd, Tegra::Host1x::ChannelType::VIC, channel_syncpoint);
}

void nvhost_vic::OnClose(DeviceFD fd) {
    host1x.StopDevice(fd, Tegra::Host1x::ChannelType::VIC);
    sessions.erase(fd);
}

}

using Core::Memory::YUZU_PAGESIZE;

namespace Service::Nvidia::Devices {

nvmap::nvmap(Core::System& system_, NvCore::Container& container_)
    : nvdevice{system_}, container{container_}, file{container.GetNvMapFile()} {}

nvmap::~nvmap() = default;

NvResult nvmap::Ioctl1(DeviceFD fd, Ioctl command, std::span<const u8> input,
                       std::span<u8> output) {
    switch (command.group) {
    case 0x1:
        switch (command.cmd) {
        case 0x1:
            return WrapFixed(this, &nvmap::IocCreate, input, output);
        case 0x3:
            return WrapFixed(this, &nvmap::IocFromId, input, output);
        case 0x4:
            return WrapFixed(this, &nvmap::IocAlloc, input, output, fd);
        case 0x5:
            return WrapFixed(this, &nvmap::IocFree, input, output, fd);
        case 0x9:
            return WrapFixed(this, &nvmap::IocParam, input, output);
        case 0xe:
            return WrapFixed(this, &nvmap::IocGetId, input, output);
        default:
            break;
        }
        break;
    default:
        break;
    }

    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvmap::Ioctl2(DeviceFD fd, Ioctl command, std::span<const u8> input,
                       std::span<const u8> inline_input, std::span<u8> output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

NvResult nvmap::Ioctl3(DeviceFD fd, Ioctl command, std::span<const u8> input, std::span<u8> output,
                       std::span<u8> inline_output) {
    UNIMPLEMENTED_MSG("Unimplemented ioctl={:08X}", command.raw);
    return NvResult::NotImplemented;
}

void nvmap::OnOpen(NvCore::SessionId session_id, DeviceFD fd) {
    sessions[fd] = session_id;
}
void nvmap::OnClose(DeviceFD fd) {
    auto it = sessions.find(fd);
    if (it != sessions.end()) {
        sessions.erase(it);
    }
}

NvResult nvmap::IocCreate(IocCreateParams& params) {
    LOG_DEBUG(Service_NVDRV, "called, size={:#08x}", params.size);

    std::shared_ptr<NvCore::NvMap::Handle> handle_description{};
    auto result =
        file.CreateHandle(Common::AlignUp(params.size, YUZU_PAGESIZE), handle_description);
    if (result != NvResult::Success) {
        LOG_CRITICAL(Service_NVDRV, "Failed to create Object");
        return result;
    }
    handle_description->orig_size = params.size;
    params.handle = handle_description->id;
    LOG_DEBUG(Service_NVDRV, "handle: {}, size: {:#x}", handle_description->id, params.size);

    return NvResult::Success;
}

NvResult nvmap::IocAlloc(IocAllocParams& params, DeviceFD fd) {
    LOG_DEBUG(Service_NVDRV, "called, addr={:X}", params.address);

    if (!params.handle) {
        LOG_CRITICAL(Service_NVDRV, "Handle is 0");
        return NvResult::BadValue;
    }

    if ((params.align - 1) & params.align) {
        LOG_CRITICAL(Service_NVDRV, "Incorrect alignment used, alignment={:08X}", params.align);
        return NvResult::BadValue;
    }

    if (params.align < YUZU_PAGESIZE) {
        params.align = YUZU_PAGESIZE;
    }

    auto handle_description{file.GetHandle(params.handle)};
    if (!handle_description) {
        LOG_CRITICAL(Service_NVDRV, "Object does not exist, handle={:08X}", params.handle);
        return NvResult::BadValue;
    }

    if (handle_description->allocated) {
        LOG_CRITICAL(Service_NVDRV, "Object is already allocated, handle={:08X}", params.handle);
        return NvResult::InsufficientMemory;
    }

    const auto result = handle_description->Alloc(params.flags, params.align, params.kind,
                                                  params.address, sessions[fd]);
    if (result != NvResult::Success) {
        LOG_CRITICAL(Service_NVDRV, "Object failed to allocate, handle={:08X}", params.handle);
        return result;
    }
    bool is_out_io{};
    auto process = container.GetSession(sessions[fd])->process;
    ASSERT(process->GetPageTable()
               .LockForMapDeviceAddressSpace(&is_out_io, handle_description->address,
                                             handle_description->size,
                                             Kernel::KMemoryPermission::None, true, false)
               .IsSuccess());
    return result;
}

NvResult nvmap::IocGetId(IocGetIdParams& params) {
    LOG_DEBUG(Service_NVDRV, "called");

    if (!params.handle) {
        LOG_CRITICAL(Service_NVDRV, "Error!");
        return NvResult::BadValue;
    }

    auto handle_description{file.GetHandle(params.handle)};
    if (!handle_description) {
        LOG_CRITICAL(Service_NVDRV, "Error!");
        return NvResult::AccessDenied;
    }

    params.id = handle_description->id;
    return NvResult::Success;
}

NvResult nvmap::IocFromId(IocFromIdParams& params) {
    LOG_DEBUG(Service_NVDRV, "called, id:{}", params.id);

    if (!params.id) {
        LOG_CRITICAL(Service_NVDRV, "Zero Id is invalid!");
        return NvResult::BadValue;
    }

    auto handle_description{file.GetHandle(params.id)};
    if (!handle_description) {
        LOG_CRITICAL(Service_NVDRV, "Unregistered handle!");
        return NvResult::BadValue;
    }

    auto result = handle_description->Duplicate(false);
    if (result != NvResult::Success) {
        LOG_CRITICAL(Service_NVDRV, "Could not duplicate handle!");
        return result;
    }
    params.handle = handle_description->id;
    return NvResult::Success;
}

NvResult nvmap::IocParam(IocParamParams& params) {
    enum class ParamTypes { Size = 1, Alignment = 2, Base = 3, Heap = 4, Kind = 5, Compr = 6 };

    LOG_DEBUG(Service_NVDRV, "called type={}", params.param);

    if (!params.handle) {
        LOG_CRITICAL(Service_NVDRV, "Invalid handle!");
        return NvResult::BadValue;
    }

    auto handle_description{file.GetHandle(params.handle)};
    if (!handle_description) {
        LOG_CRITICAL(Service_NVDRV, "Not registered handle!");
        return NvResult::BadValue;
    }

    switch (params.param) {
    case HandleParameterType::Size:
        params.result = static_cast<u32_le>(handle_description->orig_size);
        break;
    case HandleParameterType::Alignment:
        params.result = static_cast<u32_le>(handle_description->align);
        break;
    case HandleParameterType::Base:
        params.result = static_cast<u32_le>(-22);
        break;
    case HandleParameterType::Heap:
        if (handle_description->allocated)
            params.result = 0x40000000;
        else
            params.result = 0;
        break;
    case HandleParameterType::Kind:
        params.result = handle_description->kind;
        break;
    case HandleParameterType::IsSharedMemMapped:
        params.result = handle_description->is_shared_mem_mapped;
        break;
    default:
        return NvResult::BadValue;
    }

    return NvResult::Success;
}

NvResult nvmap::IocFree(IocFreeParams& params, DeviceFD fd) {
    LOG_DEBUG(Service_NVDRV, "called");

    if (!params.handle) {
        LOG_CRITICAL(Service_NVDRV, "Handle null freed?");
        return NvResult::Success;
    }

    if (auto freeInfo{file.FreeHandle(params.handle, false)}) {
        auto process = container.GetSession(sessions[fd])->process;
        if (freeInfo->can_unlock) {
            ASSERT(process->GetPageTable()
                       .UnlockForDeviceAddressSpace(freeInfo->address, freeInfo->size)
                       .IsSuccess());
        }
        params.address = freeInfo->address;
        params.size = static_cast<u32>(freeInfo->size);
        params.flags.raw = 0;
        params.flags.map_uncached.Assign(freeInfo->was_uncached);
    } else {
    }

    return NvResult::Success;
}

}

namespace Service::Nvidia {
namespace {

template <typename T>
T ReadAt(std::span<const u8> bytes, size_t offset) {
    T value{};
    if (offset + sizeof(T) <= bytes.size()) {
        std::memcpy(&value, bytes.data() + offset, sizeof(T));
    }
    return value;
}

}

JournalDevice IoctlJournal::DeviceFor(std::string_view name) {
    if (name == "/dev/nvmap") {
        return JournalDevice::Nvmap;
    }
    if (name == "/dev/nvhost-as-gpu") {
        return JournalDevice::AsGpu;
    }
    if (name == "/dev/nvhost-gpu") {
        return JournalDevice::Gpu;
    }
    if (name == "/dev/nvhost-ctrl-gpu") {
        return JournalDevice::CtrlGpu;
    }
    if (name == "/dev/nvhost-ctrl") {
        return JournalDevice::Ctrl;
    }
    return JournalDevice::Other;
}

bool IoctlJournal::IsRecordable(JournalDevice device, Ioctl command, u8 kind) {
    const Op op = Classify(device, command, kind);
    return op != Op::Stateless && op != Op::Taint;
}

IoctlJournal::Op IoctlJournal::Classify(JournalDevice device, Ioctl command, u8 kind) {
    const u32 group = command.group;
    const u32 cmd = command.cmd;
    switch (device) {
    case JournalDevice::Stub:
        return Op::Stateless;
    case JournalDevice::Nvmap:
        if (kind != 1 || group != 0x1) {
            return Op::Taint;
        }
        switch (cmd) {
        case 0x1:
            return Op::NvmapCreate;
        case 0x3:
            return Op::NvmapFromId;
        case 0x4:
            return Op::NvmapAlloc;
        case 0x5:
            return Op::NvmapFree;
        case 0x9:
        case 0xe:
            return Op::Stateless;
        default:
            return Op::Taint;
        }
    case JournalDevice::AsGpu:
        if (group != 'A') {
            return Op::Taint;
        }
        if (kind == 3) {
            return cmd == 0x8 ? Op::Stateless : Op::Taint;
        }
        if (kind != 1) {
            return Op::Taint;
        }
        switch (cmd) {
        case 0x1:
            return Op::Keep;
        case 0x9:
            return Op::AsAllocAs;
        case 0xb:
            return Op::Setting;
        case 0x2:
            return Op::AsAllocSpace;
        case 0x3:
            return Op::AsFreeSpace;
        case 0x5:
            return Op::AsUnmap;
        case 0x6:
            return Op::AsMap;
        case 0x8:
            return Op::Stateless;
        case 0x14:
            return Op::AsRemap;
        default:
            return Op::Taint;
        }
    case JournalDevice::Gpu:
        if (kind == 3) {
            return Op::Stateless;
        }
        if (kind == 2) {
            return Op::Stateless;
        }
        switch (group) {
        case 0x0:
            return Op::Stateless;
        case 'H':
            switch (cmd) {
            case 0x8:
            case 0x1b:
                return Op::Stateless;
            case 0x1:
            case 0x3:
            case 0xb:
            case 0xc:
            case 0xd:
            case 0x1d:
                return Op::Setting;
            case 0x9:
            case 0x18:
            case 0x1a:
                return Op::Keep;
            default:
                return Op::Stateless;
            }
        case 'G':
            return cmd == 0x14 ? Op::Setting : Op::Stateless;
        default:
            return Op::Stateless;
        }
    case JournalDevice::CtrlGpu:
        if (kind == 1 && group == 'G' && cmd == 0x3) {
            return Op::Keep;
        }
        return Op::Stateless;
    case JournalDevice::Ctrl:
        if (kind == 1 && group == 0x0 && cmd == 0x1b) {
            return Op::Stateless;
        }
        return Op::Taint;
    case JournalDevice::Other:
        return Op::Taint;
    }
    return Op::Taint;
}

void IoctlJournal::UntrackMapping(SeqKey seq) {
    const auto mh = mapping_handles.find(seq);
    if (mh == mapping_handles.end()) {
        return;
    }
    const u32 handle = mh->second;
    mapping_handles.erase(mh);
    const auto it = nvmap_handles.find(handle);
    if (it == nvmap_handles.end()) {
        return;
    }
    auto& object = it->second;
    object.live_mappings.erase(seq);
    if (object.references <= 0 && object.live_mappings.empty()) {
        for (const SeqKey& entry_seq : object.entries) {
            live.erase(entry_seq);
        }
        for (const SeqKey& from_seq : object.from_ids) {
            live.erase(from_seq);
        }
        nvmap_handles.erase(it);
    }
}

void IoctlJournal::Erase(SeqKey seq) {
    live.erase(seq);
    UntrackMapping(seq);
}

u64 IoctlJournal::NvmapHandleSize(u32 handle) const {
    const auto it = nvmap_handles.find(handle);
    if (it == nvmap_handles.end() || it->second.entries.empty()) {
        return 0;
    }
    const auto entry = live.find(it->second.entries.front());
    if (entry == live.end() || entry->second.input.size() < sizeof(u32)) {
        return 0;
    }
    return ReadAt<u32>(entry->second.input, 0);
}

void IoctlJournal::OnCloseLocked(DeviceFD fd, JournalDevice device) {
    if (device == JournalDevice::Nvmap) {
        for (auto& [seq, entry] : live) {
            if (entry.fd == fd) {
                entry.fd = -1;
            }
        }
        return;
    }
    if (device == JournalDevice::AsGpu) {
        std::unordered_map<s32, DeviceFD> latest_bind;
        for (const auto& [seq, e] : live) {
            Ioctl command{};
            command.raw = e.command;
            if (e.kind == 1 && command.group == 'A' && command.cmd == 0x1 &&
                e.input.size() >= sizeof(s32)) {
                s32 channel_fd{};
                std::memcpy(&channel_fd, e.input.data(), sizeof(channel_fd));
                latest_bind[channel_fd] = e.fd;
            }
        }
        if (std::ranges::any_of(latest_bind, [fd](const auto& bind) { return bind.second == fd; })) {
            SetTaint(fmt::format("address space fd {} closed while a GPU channel was still "
                                 "bound to it",
                                 fd));
        }
    }
    std::vector<SeqKey> removed;
    for (auto it = live.begin(); it != live.end();) {
        const Entry& e = it->second;
        bool remove = e.fd == fd;
        if (!remove && device == JournalDevice::Gpu &&
            e.device == static_cast<u8>(JournalDevice::AsGpu)) {
            Ioctl command{};
            command.raw = e.command;
            if (e.kind == 1 && command.group == 'A' && command.cmd == 0x1 &&
                e.input.size() >= sizeof(s32)) {
                s32 bound{};
                std::memcpy(&bound, e.input.data(), sizeof(bound));
                remove = bound == fd;
            }
        }
        if (remove) {
            removed.push_back(it->first);
            it = live.erase(it);
        } else {
            ++it;
        }
    }
    for (const SeqKey& seq : removed) {
        UntrackMapping(seq);
    }
    std::erase_if(settings, [fd](const auto& item) { return item.first.first == fd; });
    as_big_page_sizes.erase(fd);
    std::erase_if(as_spaces, [fd](const auto& item) { return item.first.first == fd; });
    std::erase_if(as_maps, [fd](const auto& item) { return item.first.first == fd; });
    std::erase_if(as_remaps, [fd](const auto& item) { return item.first.first == fd; });
}

bool IoctlJournal::Snapshot(std::vector<Entry>& out, std::string& error) const {
    std::scoped_lock lk{mutex};
    if (!taint.empty()) {
        error = taint;
        return false;
    }
    out.clear();
    out.reserve(live.size());
    for (const auto& [seq, entry] : live) {
        out.push_back(entry);
    }
    return true;
}

bool IoctlJournal::Empty() const {
    std::scoped_lock lk{mutex};
    return live.empty() && !tainted.load(std::memory_order_relaxed) && taint.empty();
}

}

namespace Service::Nvidia {
namespace {
template <typename T>
void WriteAt(std::vector<u8>& bytes, size_t offset, T value) {
    if (offset + sizeof(T) <= bytes.size()) {
        std::memcpy(bytes.data() + offset, &value, sizeof(T));
    }
}

bool Covers(s64 outer_off, u64 outer_size, s64 inner_off, u64 inner_size) {
    if (outer_off > inner_off) {
        return false;
    }
    const u64 delta = static_cast<u64>(inner_off) - static_cast<u64>(outer_off);
    return delta <= outer_size && inner_size <= outer_size - delta;
}

std::vector<u8> Copy(std::span<const u8> bytes) {
    return {bytes.begin(), bytes.end()};
}

constexpr size_t RemapEntrySize = 20;
constexpr u32 DefaultBigPageSize = 0x20000;

constexpr size_t AllocAsBigPageSize = 8;
constexpr size_t AllocSpaceOffset = 16;
constexpr size_t AllocSpaceSize = 24;
constexpr size_t FreeSpaceOffset = 0;
constexpr size_t MapBufferFlags = 0;
constexpr size_t MapBufferHandle = 8;
constexpr size_t MapBufferBufferOffset = 16;
constexpr size_t MapBufferMappingSize = 24;
constexpr size_t MapBufferOffset = 32;
constexpr size_t MapBufferSize = 40;
constexpr u32 MapBufferRemapFlag = 1u << 8;
constexpr size_t UnmapBufferOffset = 0;
constexpr size_t RemapHandle = 4;
constexpr size_t RemapHandleOffset = 8;
constexpr size_t RemapAsOffset = 12;
constexpr size_t RemapBigPages = 16;
constexpr size_t NvmapHandleOut = 4;
constexpr size_t NvmapHandleIn = 0;

}

IoctlJournal::SeqKey IoctlJournal::Add(Entry&& entry) {
    const SeqKey seq{next_seq++, 0};
    AddAt(seq, std::move(entry));
    return seq;
}

void IoctlJournal::AddAt(SeqKey key, Entry&& entry) {
    live.emplace(key, std::move(entry));
    if (live.size() > MaxEntries) {
        SetTaint(fmt::format("more than {} live entries", MaxEntries));
    }
}

void IoctlJournal::TrackMapping(SeqKey seq, u32 handle) {
    if (handle == 0) {
        return;
    }
    const auto it = nvmap_handles.find(handle);
    if (it == nvmap_handles.end()) {
        return;
    }
    it->second.live_mappings.insert(seq);
    mapping_handles.emplace(seq, handle);
}

void IoctlJournal::SetTaint(std::string reason) {
    if (tainted.load(std::memory_order_relaxed) || !taint.empty()) {
        return;
    }
    taint = std::move(reason);
    tainted.store(true, std::memory_order_release);
    LOG_WARNING(Service_NVDRV, "Save states: nvdrv ioctl journal can't be replayed ({}); saving "
                               "is refused until the next boot",
                taint);
}

void IoctlJournal::Record(DeviceFD fd, JournalDevice device, Ioctl command, u8 kind,
                          std::span<const u8> input, std::span<const u8> inline_input,
                          std::span<const u8> output, size_t inline_output_size,
                          NvResult result) {
    const Op op = Classify(device, command, kind);
    if (op == Op::Stateless) {
        return;
    }
    if (tainted.load(std::memory_order_acquire)) {
        return;
    }
    std::scoped_lock lk{mutex};
    if (tainted.load(std::memory_order_relaxed) || !taint.empty()) {
        return;
    }
    RecordLocked(fd, device, command, kind, op, input, inline_input, output,
                 inline_output_size, result);
}

void IoctlJournal::OnClose(DeviceFD fd, JournalDevice device) {
    if (tainted.load(std::memory_order_acquire)) {
        return;
    }
    std::scoped_lock lk{mutex};
    if (tainted.load(std::memory_order_relaxed) || !taint.empty()) {
        return;
    }
    OnCloseLocked(fd, device);
}

void IoctlJournal::RecordLocked(DeviceFD fd, JournalDevice device, Ioctl command, u8 kind, Op op,
                                std::span<const u8> input, std::span<const u8> inline_input,
                                std::span<const u8> output, size_t inline_output_size,
                                NvResult result) {
    if (result != NvResult::Success) {
        if (op == Op::AsRemap || op == Op::AsFreeSpace) {
            SetTaint(fmt::format("fd {} device {} ioctl {:08X} failed ({})", fd,
                                 static_cast<u32>(device), command.raw,
                                 static_cast<u32>(result)));
        }
        return;
    }
    if (op == Op::Taint) {
        SetTaint(fmt::format("fd {} device {} ioctl {:08X} (variant {})", fd,
                             static_cast<u32>(device), command.raw, kind));
        return;
    }
    const auto make = [&](bool compare) {
        return Entry{
            .fd = fd,
            .command = command.raw,
            .kind = kind,
            .device = static_cast<u8>(device),
            .compare_output = static_cast<u8>(compare ? 1 : 0),
            .inline_output_size = static_cast<u32>(inline_output_size),
            .input = Copy(input),
            .inline_input = Copy(inline_input),
            .output = Copy(output),
        };
    };
    switch (op) {
    case Op::Setting: {
        const auto key = std::make_pair(fd, command.raw);
        if (const auto it = settings.find(key); it != settings.end()) {
            Erase(it->second);
        }
        settings[key] = Add(make(false));
        break;
    }
    case Op::Keep:
        Add(make(false));
        break;
    case Op::NvmapCreate: {
        const u32 handle = ReadAt<u32>(output, NvmapHandleOut);
        auto& object = nvmap_handles[handle];
        if (!object.live_mappings.empty()) {
            SetTaint(fmt::format("nvmap handle {:08X} reused while still mapped", handle));
            return;
        }
        object = {};
        object.references = 1;
        object.entries.push_back(Add(make(true)));
        break;
    }
    case Op::NvmapFromId: {
        const u32 handle = ReadAt<u32>(output, NvmapHandleOut);
        const auto it = nvmap_handles.find(handle);
        if (it == nvmap_handles.end()) {
            SetTaint(fmt::format("nvmap FromId of handle {:#x} the journal didn't create", handle));
            return;
        }
        ++it->second.references;
        it->second.from_ids.push_back(Add(make(true)));
        break;
    }
    case Op::NvmapAlloc: {
        const u32 handle = ReadAt<u32>(input, NvmapHandleIn);
        const auto it = nvmap_handles.find(handle);
        if (it == nvmap_handles.end()) {
            SetTaint(fmt::format("nvmap Alloc of handle {:#x} the journal didn't create", handle));
            return;
        }
        it->second.entries.push_back(Add(make(false)));
        break;
    }
    case Op::NvmapFree: {
        const u32 handle = ReadAt<u32>(input, NvmapHandleIn);
        const auto it = nvmap_handles.find(handle);
        if (it == nvmap_handles.end()) {
            return;
        }
        auto& object = it->second;
        if (object.references <= 0) {
            return;
        }
        if (--object.references <= 0) {
            for (const SeqKey& seq : object.from_ids) {
                Erase(seq);
            }
            object.from_ids.clear();
            if (object.live_mappings.empty()) {
                for (const SeqKey& seq : object.entries) {
                    Erase(seq);
                }
                nvmap_handles.erase(it);
            } else {
                object.entries.push_back(Add(make(false)));
            }
        } else if (!object.from_ids.empty()) {
            Erase(object.from_ids.back());
            object.from_ids.pop_back();
        } else {
            object.entries.push_back(Add(make(false)));
        }
        break;
    }
    case Op::AsAllocAs: {
        const u32 big_page_size = ReadAt<u32>(input, AllocAsBigPageSize);
        as_big_page_sizes[fd] = big_page_size != 0 ? big_page_size : DefaultBigPageSize;
        Add(make(false));
        break;
    }
    case Op::AsAllocSpace: {
        if (output.size() < AllocSpaceSize) {
            SetTaint("short AllocSpace");
            return;
        }
        const u64 offset = ReadAt<u64>(output, AllocSpaceOffset);
        as_spaces[{fd, offset}] = Add(make(true));
        break;
    }
    case Op::AsFreeSpace: {
        const u64 offset = ReadAt<u64>(input, FreeSpaceOffset);
        const u32 pages = ReadAt<u32>(input, 8);
        const u32 page_size = ReadAt<u32>(input, 12);
        const u64 end = offset + u64{pages} * page_size;
        if (const auto it = as_spaces.find({fd, offset}); it != as_spaces.end()) {
            Erase(it->second);
            as_spaces.erase(it);
        }
        for (auto it = as_maps.lower_bound({fd, offset});
             it != as_maps.end() && it->first.first == fd && it->first.second < end;) {
            Erase(it->second.map);
            for (const auto& remap : it->second.remaps) {
                Erase(remap.seq);
            }
            it = as_maps.erase(it);
        }
        if (auto it = as_remaps.lower_bound({fd, 0});
            it != as_remaps.end() && it->first.first == fd) {
            const auto bps_it = as_big_page_sizes.find(fd);
            if (bps_it == as_big_page_sizes.end() || bps_it->second == 0) {
                SetTaint(fmt::format("FreeSpace on fd {} without a known big-page size", fd));
                return;
            }
            const u64 big_page_size = bps_it->second;
            while (it != as_remaps.end() && it->first.first == fd) {
                const u64 remap_start = u64{it->first.second} * big_page_size;
                const u64 remap_end = remap_start + u64{it->second.big_pages} * big_page_size;
                if (remap_start >= end) {
                    break;
                }
                if (remap_end > offset) {
                    Erase(it->second.seq);
                    it = as_remaps.erase(it);
                } else {
                    ++it;
                }
            }
        }
        break;
    }
    case Op::AsMap: {
        if (output.size() < MapBufferSize) {
            SetTaint("short MapBufferEx");
            return;
        }
        const u32 flags = ReadAt<u32>(input, MapBufferFlags);
        const u64 offset = ReadAt<u64>(output, MapBufferOffset);
        const auto key = std::make_pair(fd, offset);
        if ((flags & MapBufferRemapFlag) != 0) {
            const auto it = as_maps.find(key);
            if (it == as_maps.end()) {
                SetTaint(fmt::format("MapBufferEx remap of {:#x}, which the journal didn't map",
                                     offset));
                return;
            }
            const s64 buffer_offset = ReadAt<s64>(input, MapBufferBufferOffset);
            const u64 mapping_size = ReadAt<u64>(input, MapBufferMappingSize);
            if (buffer_offset < 0 || static_cast<u64>(buffer_offset) > it->second.size ||
                mapping_size > it->second.size - static_cast<u64>(buffer_offset)) {
                SetTaint(fmt::format("MapBufferEx remap at {:#x} (offset {:#x}, size {:#x}) "
                                     "extends past mapping size {:#x}",
                                     offset, buffer_offset, mapping_size, it->second.size));
                return;
            }
            std::erase_if(it->second.remaps, [&](const AsMapRemap& old) {
                if (Covers(buffer_offset, mapping_size, old.buffer_offset, old.size)) {
                    Erase(old.seq);
                    return true;
                }
                return false;
            });
            it->second.remaps.push_back({buffer_offset, mapping_size, Add(make(false))});
            break;
        }
        u64 map_size = ReadAt<u64>(input, MapBufferMappingSize);
        if (map_size == 0) {
            map_size = NvmapHandleSize(ReadAt<u32>(input, MapBufferHandle));
        }
        if (map_size == 0) {
            SetTaint(fmt::format("MapBufferEx at {:#x} of a handle with an unknown size", offset));
            return;
        }
        if (map_size > (std::numeric_limits<u64>::max)() - offset) {
            SetTaint(fmt::format("MapBufferEx at {:#x}+{:#x} overflows address range", offset,
                                 map_size));
            return;
        }
        if (const auto it = as_maps.find(key); it != as_maps.end() && map_size < it->second.size) {
            SetTaint(fmt::format("MapBufferEx at {:#x} replaced a larger mapping and left its tail",
                                 offset));
            return;
        }
        const u64 end = offset + map_size;
        const auto overlap_it = as_maps.lower_bound(key);
        if (overlap_it != as_maps.begin()) {
            const auto prev = std::prev(overlap_it);
            if (prev->first.first == fd && prev->second.size > offset - prev->first.second) {
                SetTaint(fmt::format("MapBufferEx at {:#x}+{:#x} overlaps mapping at {:#x}",
                                     offset, map_size, prev->first.second));
                return;
            }
        }
        auto next = overlap_it;
        if (next != as_maps.end() && next->first == key) {
            ++next;
        }
        if (next != as_maps.end() && next->first.first == fd && next->first.second < end) {
            SetTaint(fmt::format("MapBufferEx at {:#x}+{:#x} overlaps mapping at {:#x}", offset,
                                 map_size, next->first.second));
            return;
        }
        if (!DropRemapsUnder(fd, offset, map_size)) {
            return;
        }
        if (const auto it = as_maps.find(key); it != as_maps.end()) {
            Erase(it->second.map);
            for (const auto& remap : it->second.remaps) {
                Erase(remap.seq);
            }
        }
        const SeqKey seq = Add(make(true));
        TrackMapping(seq, ReadAt<u32>(input, MapBufferHandle));
        as_maps[key] = AsMapping{.map = seq, .size = map_size};
        break;
    }
    case Op::AsUnmap: {
        const u64 offset = ReadAt<u64>(input, UnmapBufferOffset);
        if (const auto it = as_maps.find({fd, offset}); it != as_maps.end()) {
            const u64 map_size = it->second.size;
            Erase(it->second.map);
            for (const auto& remap : it->second.remaps) {
                Erase(remap.seq);
            }
            as_maps.erase(it);
            TrimRemapsUnder(fd, offset, map_size);
        }
        break;
    }
    case Op::AsRemap: {
        if (input.size() % RemapEntrySize != 0) {
            SetTaint("Remap with a partial entry");
            return;
        }
        for (size_t offset = 0; offset < input.size(); offset += RemapEntrySize) {
            const auto one = input.subspan(offset, RemapEntrySize);
            const u32 as_offset = ReadAt<u32>(one, RemapAsOffset);
            const u32 big_pages = ReadAt<u32>(one, RemapBigPages);
            if (big_pages == 0) {
                continue;
            }
            const u64 new_end = u64{as_offset} + big_pages;
            if (!TrimRemapRange(fd, as_offset, new_end)) {
                return;
            }
            Ioctl single{};
            single.raw = command.raw;
            single.length.Assign(static_cast<u32>(RemapEntrySize));
            Entry entry{
                .fd = fd,
                .command = single.raw,
                .kind = kind,
                .device = static_cast<u8>(device),
                .input = Copy(one),
                .output = Copy(one),
            };
            const u32 new_handle = ReadAt<u32>(one, RemapHandle);
            const SeqKey new_seq = Add(std::move(entry));
            TrackMapping(new_seq, new_handle);
            as_remaps[{fd, as_offset}] = {big_pages, new_seq};
        }
        break;
    }
    case Op::Stateless:
    case Op::Taint:
        break;
    }
}

bool IoctlJournal::DropRemapsUnder(s32 fd, u64 offset, u64 size) {
    auto it = as_remaps.lower_bound({fd, 0});
    if (it == as_remaps.end() || it->first.first != fd) {
        return true;
    }
    const auto bps_it = as_big_page_sizes.find(fd);
    if (bps_it == as_big_page_sizes.end() || bps_it->second == 0) {
        SetTaint(fmt::format("MapBufferEx on fd {} without a known big-page size", fd));
        return false;
    }
    const u64 big_page_size = bps_it->second;
    const u64 end = offset + size;
    std::vector<std::pair<s32, u32>> covered;
    for (; it != as_remaps.end() && it->first.first == fd; ++it) {
        const u64 remap_start = u64{it->first.second} * big_page_size;
        const u64 remap_end = remap_start + u64{it->second.big_pages} * big_page_size;
        if (remap_end <= offset || remap_start >= end) {
            continue;
        }
        if (remap_start < offset || remap_end > end) {
            SetTaint(fmt::format("MapBufferEx at {:#x} partly covers a sparse remap", offset));
            return false;
        }
        covered.push_back(it->first);
    }
    for (const auto& key : covered) {
        const auto found = as_remaps.find(key);
        if (found == as_remaps.end()) {
            continue;
        }
        const SeqKey seq = found->second.seq;
        as_remaps.erase(found);
        Erase(seq);
    }
    return true;
}

bool IoctlJournal::TrimRemapRange(s32 fd, u32 start_page, u64 end_page) {
    auto it = as_remaps.lower_bound({fd, start_page});
    if (it != as_remaps.begin()) {
        const auto prev = std::prev(it);
        if (prev->first.first == fd &&
            u64{prev->first.second} + prev->second.big_pages > start_page) {
            it = prev;
        }
    }
    while (it != as_remaps.end() && it->first.first == fd && u64{it->first.second} < end_page) {
        const u32 old_start = it->first.second;
        const u32 old_pages = it->second.big_pages;
        const u64 old_end = u64{old_start} + old_pages;
        const SeqKey old_seq = it->second.seq;
        it = as_remaps.erase(it);

        const auto live_it = live.find(old_seq);
        if (live_it == live.end()) {
            continue;
        }
        const Entry old_entry = live_it->second;
        const u32 old_handle = ReadAt<u32>(old_entry.input, RemapHandle);
        bool reused_old_key = false;

        if (old_start < start_page) {
            const u32 left_pages = start_page - old_start;
            Entry left = old_entry;
            WriteAt<u32>(left.input, RemapBigPages, left_pages);
            WriteAt<u32>(left.output, RemapBigPages, left_pages);
            live_it->second = std::move(left);
            as_remaps[{fd, old_start}] = {left_pages, old_seq};
            reused_old_key = true;
        }
        if (old_end > end_page) {
            const u32 right_start = static_cast<u32>(end_page);
            const u32 right_pages = static_cast<u32>(old_end - end_page);
            const u32 delta = right_start - old_start;
            Entry right = old_entry;
            WriteAt<u32>(right.input, RemapAsOffset, right_start);
            WriteAt<u32>(right.output, RemapAsOffset, right_start);
            WriteAt<u32>(right.input, RemapBigPages, right_pages);
            WriteAt<u32>(right.output, RemapBigPages, right_pages);
            if (old_handle != 0) {
                const u32 handle_offset = ReadAt<u32>(right.input, RemapHandleOffset) + delta;
                WriteAt<u32>(right.input, RemapHandleOffset, handle_offset);
                WriteAt<u32>(right.output, RemapHandleOffset, handle_offset);
            }
            if (!reused_old_key) {
                live_it->second = std::move(right);
                as_remaps[{fd, right_start}] = {right_pages, old_seq};
                reused_old_key = true;
            } else {
                const auto upper = live.lower_bound(SeqKey{old_seq.first + 1, 0});
                u32 next_sub = 1;
                if (upper != live.begin() && std::prev(upper)->first.first == old_seq.first) {
                    const u32 max_sub = std::prev(upper)->first.second;
                    if (max_sub == (std::numeric_limits<u32>::max)()) {
                        SetTaint("AsRemap split sub-index overflow");
                        return false;
                    }
                    next_sub = max_sub + 1;
                }
                const SeqKey right_seq{old_seq.first, next_sub};
                AddAt(right_seq, std::move(right));
                TrackMapping(right_seq, old_handle);
                as_remaps[{fd, right_start}] = {right_pages, right_seq};
            }
            break;
        }
        if (!reused_old_key) {
            Erase(old_seq);
        }
    }
    return true;
}

void IoctlJournal::TrimRemapsUnder(s32 fd, u64 offset, u64 size) {
    if (size == 0) {
        return;
    }
    auto it = as_remaps.lower_bound({fd, 0});
    if (it == as_remaps.end() || it->first.first != fd) {
        return;
    }
    const auto bps_it = as_big_page_sizes.find(fd);
    if (bps_it == as_big_page_sizes.end() || bps_it->second == 0) {
        SetTaint(fmt::format("UnmapBuffer on fd {} without a known big-page size", fd));
        return;
    }
    const u64 big_page_size = bps_it->second;
    if (size > (std::numeric_limits<u64>::max)() - offset) {
        SetTaint(fmt::format("UnmapBuffer at {:#x} overflows address range", offset));
        return;
    }
    const u64 end = offset + size;
    bool overlaps = false;
    for (; it != as_remaps.end() && it->first.first == fd; ++it) {
        const u64 remap_start = u64{it->first.second} * big_page_size;
        const u64 remap_end = remap_start + u64{it->second.big_pages} * big_page_size;
        if (remap_start >= end) {
            break;
        }
        if (remap_end > offset) {
            overlaps = true;
            break;
        }
    }
    if (!overlaps) {
        return;
    }
    if ((offset % big_page_size) != 0 || (size % big_page_size) != 0 ||
        offset / big_page_size > (std::numeric_limits<u32>::max)()) {
        SetTaint(fmt::format("UnmapBuffer at {:#x}+{:#x} unaligned with sparse remap", offset,
                             size));
        return;
    }
    const u32 start_page = static_cast<u32>(offset / big_page_size);
    const u64 end_page = end / big_page_size;
    (void)TrimRemapRange(fd, start_page, end_page);
}

}

namespace Service::Nvidia {

void NVDRV::Open(HLERequestContext& ctx) {
    LOG_DEBUG(Service_NVDRV, "called");
    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);

    if (!is_initialized) {
        rb.Push<DeviceFD>(0);
        rb.PushEnum(NvResult::NotInitialized);

        LOG_ERROR(Service_NVDRV, "NvServices is not initialized!");
        return;
    }

    const auto& buffer = ctx.ReadBuffer();
    const std::string device_name(Common::StringFromBuffer(buffer));
    LOG_DEBUG(Service_NVDRV, "device_name={}", device_name);

    if (device_name == "/dev/nvhost-prof-gpu" && !Devices::g_nx2_driver) {
        rb.Push<DeviceFD>(0);
        rb.PushEnum(NvResult::NotSupported);

        LOG_WARNING(Service_NVDRV, "/dev/nvhost-prof-gpu cannot be opened in production");
        return;
    }

    DeviceFD fd = nvdrv->Open(device_name, session_id);

    rb.Push<DeviceFD>(fd);
    rb.PushEnum(fd != INVALID_NVDRV_FD ? NvResult::Success : NvResult::FileOperationFailed);
}

void NVDRV::ServiceError(HLERequestContext& ctx, NvResult result) {
    IPC::ResponseBuilder rb{ctx, 3};
    rb.Push(ResultSuccess);
    rb.PushEnum(result);
}

namespace {
void ResetOutput(Common::ScratchBuffer<u8>& buffer, std::size_t size) {
    buffer.resize_destructive(size);
    if (Core::Det::Enabled()) {
        std::fill_n(buffer.data(), size, u8{0});
    }
}

template <typename... Buffers>
void NoteIoctl(const char* kind, DeviceFD fd, u32 command, const Buffers&... buffers) {
    if (!Core::Det::Enabled()) {
        return;
    }
    std::string text = fmt::format("{}:fd{}:{:08x}", kind, fd, command);
    [[maybe_unused]] const auto add = [&text](const auto& buffer) {
        text += fmt::format(":{}b=", buffer.size());
        for (size_t i = 0; i < std::min<size_t>(buffer.size(), 64); ++i) {
            text += fmt::format("{:02x}", static_cast<u8>(buffer[i]));
        }
    };
    (add(buffers), ...);
    Core::Det::NoteIpc(std::move(text));
}
}

void NVDRV::Ioctl1(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const auto fd = rp.Pop<DeviceFD>();
    const auto command = rp.PopRaw<Ioctl>();
    LOG_DEBUG(Service_NVDRV, "called fd={}, ioctl={:#08x}", fd, command.raw);

    if (!is_initialized) {
        ServiceError(ctx, NvResult::NotInitialized);
        LOG_ERROR(Service_NVDRV, "NvServices is not initialized!");
        return;
    }

    ResetOutput(output_buffer, ctx.GetWriteBufferSize(0));
    const auto input_buffer = ctx.ReadBuffer(0);

    const auto nv_result = nvdrv->Ioctl1(fd, command, input_buffer, output_buffer);
    if (command.is_out != 0) {
        NoteIoctl("io1", fd, command.raw, output_buffer);
    } else {
        NoteIoctl("io1", fd, command.raw);
    }
    if (command.is_out != 0) {
        ctx.WriteBuffer(output_buffer);
    }

    IPC::ResponseBuilder rb{ctx, 3};
    rb.Push(ResultSuccess);
    rb.PushEnum(nv_result);
}

void NVDRV::Ioctl2(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const auto fd = rp.Pop<DeviceFD>();
    const auto command = rp.PopRaw<Ioctl>();
    LOG_DEBUG(Service_NVDRV, "called fd={}, ioctl={:#08x}", fd, command.raw);

    if (!is_initialized) {
        ServiceError(ctx, NvResult::NotInitialized);
        LOG_ERROR(Service_NVDRV, "NvServices is not initialized!");
        return;
    }

    const auto input_buffer = ctx.ReadBuffer(0);
    const auto input_inlined_buffer = ctx.ReadBuffer(1);
    ResetOutput(output_buffer, ctx.GetWriteBufferSize(0));

    const auto nv_result =
        nvdrv->Ioctl2(fd, command, input_buffer, input_inlined_buffer, output_buffer);
    if (command.is_out != 0) {
        NoteIoctl("io2", fd, command.raw, output_buffer);
    } else {
        NoteIoctl("io2", fd, command.raw);
    }
    if (command.is_out != 0) {
        ctx.WriteBuffer(output_buffer);
    }

    IPC::ResponseBuilder rb{ctx, 3};
    rb.Push(ResultSuccess);
    rb.PushEnum(nv_result);
}

void NVDRV::Ioctl3(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const auto fd = rp.Pop<DeviceFD>();
    const auto command = rp.PopRaw<Ioctl>();
    LOG_DEBUG(Service_NVDRV, "called fd={}, ioctl={:#08x}", fd, command.raw);

    if (!is_initialized) {
        ServiceError(ctx, NvResult::NotInitialized);
        LOG_ERROR(Service_NVDRV, "NvServices is not initialized!");
        return;
    }

    const auto input_buffer = ctx.ReadBuffer(0);
    ResetOutput(output_buffer, ctx.GetWriteBufferSize(0));
    ResetOutput(inline_output_buffer, ctx.GetWriteBufferSize(1));

    const auto nv_result =
        nvdrv->Ioctl3(fd, command, input_buffer, output_buffer, inline_output_buffer);
    if (command.is_out != 0) {
        NoteIoctl("io3", fd, command.raw, output_buffer, inline_output_buffer);
    } else {
        NoteIoctl("io3", fd, command.raw);
    }
    if (command.is_out != 0) {
        ctx.WriteBuffer(output_buffer, 0);
        ctx.WriteBuffer(inline_output_buffer, 1);
    }

    IPC::ResponseBuilder rb{ctx, 3};
    rb.Push(ResultSuccess);
    rb.PushEnum(nv_result);
}

void NVDRV::Close(HLERequestContext& ctx) {
    LOG_DEBUG(Service_NVDRV, "called");

    if (!is_initialized) {
        ServiceError(ctx, NvResult::NotInitialized);
        LOG_ERROR(Service_NVDRV, "NvServices is not initialized!");
        return;
    }

    IPC::RequestParser rp{ctx};
    const auto fd = rp.Pop<DeviceFD>();
    const auto result = nvdrv->Close(fd);

    IPC::ResponseBuilder rb{ctx, 3};
    rb.Push(ResultSuccess);
    rb.PushEnum(result);
}

void NVDRV::Initialize(HLERequestContext& ctx) {
    LOG_WARNING(Service_NVDRV, "(STUBBED) called");
    IPC::ResponseBuilder rb{ctx, 3};
    SCOPE_EXIT {
        rb.Push(ResultSuccess);
        rb.PushEnum(NvResult::Success);
    };

    if (is_initialized) {
        return;
    }

    IPC::RequestParser rp{ctx};
    const auto process_handle{ctx.GetCopyHandle(0)};
    [[maybe_unused]] const auto transfer_memory_handle{ctx.GetCopyHandle(1)};
    [[maybe_unused]] const auto transfer_memory_size = rp.Pop<u32>();

    auto& container = nvdrv->GetContainer();
    auto process = ctx.GetObjectFromHandle<Kernel::KProcess>(process_handle);
    session_id = container.OpenSession(process.GetPointerUnsafe());

    is_initialized = true;
}

void NVDRV::InitializeForProcess(Kernel::KProcess* process) {
    if (is_initialized) {
        return;
    }
    session_id = nvdrv->GetContainer().OpenSession(process);
    is_initialized = true;
}

void NVDRV::QueryEvent(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const auto fd = rp.Pop<DeviceFD>();
    const auto event_id = rp.Pop<u32>();

    if (!is_initialized) {
        ServiceError(ctx, NvResult::NotInitialized);
        LOG_ERROR(Service_NVDRV, "NvServices is not initialized!");
        return;
    }

    Kernel::KEvent* event = nullptr;
    NvResult result = nvdrv->QueryEvent(fd, event_id, event);

    if (result == NvResult::Success) {
        IPC::ResponseBuilder rb{ctx, 3, 1};
        rb.Push(ResultSuccess);
        auto& readable_event = event->GetReadableEvent();
        rb.PushCopyObjects(ctx, readable_event);
        rb.PushEnum(NvResult::Success);
    } else {
        LOG_ERROR(Service_NVDRV, "Invalid event request!");
        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(ResultSuccess);
        rb.PushEnum(result);
    }
}

void NVDRV::SetAruid(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    pid = rp.Pop<u64>();
    LOG_WARNING(Service_NVDRV, "(STUBBED) called, pid={:#x}", pid);

    IPC::ResponseBuilder rb{ctx, 3};
    rb.Push(ResultSuccess);
    rb.PushEnum(NvResult::Success);
}

void NVDRV::SetGraphicsFirmwareMemoryMarginEnabled(HLERequestContext& ctx) {
    LOG_WARNING(Service_NVDRV, "(STUBBED) called");

    IPC::ResponseBuilder rb{ctx, 2};
    rb.Push(ResultSuccess);
}

void NVDRV::GetStatus(HLERequestContext& ctx) {
    LOG_WARNING(Service_NVDRV, "(STUBBED) called");

    IPC::ResponseBuilder rb{ctx, 3};
    rb.Push(ResultSuccess);
    rb.PushEnum(NvResult::Success);
}

void NVDRV::DumpGraphicsMemoryInfo(HLERequestContext& ctx) {
    LOG_DEBUG(Service_NVDRV, "called");

    IPC::ResponseBuilder rb{ctx, 2};
    rb.Push(ResultSuccess);
}

NVDRV::~NVDRV() {
    if (is_initialized) {
        auto& container = nvdrv->GetContainer();
        container.CloseSession(session_id);
    }
}

}

namespace Service::Nvidia {

NVMEMP::~NVMEMP() = default;

void NVMEMP::Open(HLERequestContext& ctx) {
    UNIMPLEMENTED();
}

void NVMEMP::GetAruid(HLERequestContext& ctx) {
    UNIMPLEMENTED();
}

}

#include "core/hle/service/nvdrv_ctors.inc"
