// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#pragma once

#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>

#include "common/common_funcs.h"
#include "common/common_types.h"
#include "common/container/unordered_map.h"
#include "common/math_util.h"
#include "common/polyfill_thread.h"
#include "common/thread.h"
#include "core/hle/result.h"
#include "core/hle/service/cmif_types.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/hle/service/nvdrv_types.h"
#include "core/hle/service/nvnflinger_types.h"
#include "core/hle/service/os.h"
#include "core/hle/service/service.h"

namespace Service::VI {

enum class DisplayResolution : u32 {
    DockedWidth = 1920,
    DockedHeight = 1080,
    UndockedWidth = 1280,
    UndockedHeight = 720,
};

enum class Permission {
    User,
    System,
    Manager,
};

enum class Policy : u32 {
    User,
    Compositor,
};

enum class ConvertedScaleMode : u64 {
    Freeze = 0,
    ScaleToWindow = 1,
    ScaleAndCrop = 2,
    None = 3,
    PreserveAspectRatio = 4,
};

enum class NintendoScaleMode : u32 {
    None = 0,
    Freeze = 1,
    ScaleToWindow = 2,
    ScaleAndCrop = 3,
    PreserveAspectRatio = 4,
};

using DisplayName = std::array<char, 0x40>;

struct DisplayInfo {
    DisplayName display_name{"Default"};

    u8 has_limited_layers{1};
    INSERT_PADDING_BYTES(7);

    u64 max_layers{1};

    u64 width{1920};

    u64 height{1080};
};
static_assert(sizeof(DisplayInfo) == 0x60, "DisplayInfo has wrong size");

struct DisplayMode {
    u32 width;
    u32 height;
    f32 refresh_rate;
    u32 unknown;
};
static_assert(sizeof(DisplayMode) == 0x10, "DisplayMode has wrong size");

class NativeWindow final {
public:
    constexpr explicit NativeWindow(s32 id_) : id{static_cast<u64>(id_)} {}
    constexpr explicit NativeWindow(const NativeWindow& other) = default;

private:
    const u32 magic = 2;
    const u32 process_id = 1;
    const u64 id;
    INSERT_PADDING_WORDS(2);
    std::array<u8, 8> dispdrv = {'d', 'i', 's', 'p', 'd', 'r', 'v', '\0'};
    INSERT_PADDING_WORDS(2);
};
static_assert(sizeof(NativeWindow) == 0x28, "NativeWindow has wrong size");

}

namespace Kernel {
class KReadableEvent;
}

namespace Service::Nvnflinger {
class IHOSBinderDriver;
}

namespace Service::VI {

class Container;
class IManagerDisplayService;
class ISystemDisplayService;

class IApplicationDisplayService final : public ServiceFramework<IApplicationDisplayService> {
public:
    IApplicationDisplayService(Core::System& system_, std::shared_ptr<Container> container);
    ~IApplicationDisplayService() override;

    std::shared_ptr<Container> GetContainer() const {
        return m_container;
    }

public:
    Result GetRelayService(Out<SharedPointer<Nvnflinger::IHOSBinderDriver>> out_relay_service);
    Result GetSystemDisplayService(
        Out<SharedPointer<ISystemDisplayService>> out_system_display_service);
    Result GetManagerDisplayService(
        Out<SharedPointer<IManagerDisplayService>> out_manager_display_service);
    Result GetIndirectDisplayTransactionService(
        Out<SharedPointer<Nvnflinger::IHOSBinderDriver>> out_indirect_display_transaction_service);
    Result OpenDisplay(Out<u64> out_display_id, DisplayName display_name);
    Result OpenDefaultDisplay(Out<u64> out_display_id);
    Result CloseDisplay(u64 display_id);
    Result SetDisplayEnabled(u32 state, u64 display_id);
    Result GetDisplayResolution(Out<s64> out_width, Out<s64> out_height, u64 display_id);
    Result SetLayerScalingMode(NintendoScaleMode scale_mode, u64 layer_id);
    Result ListDisplays(Out<u64> out_count,
                        OutArray<DisplayInfo, BufferAttr_HipcMapAlias> out_displays);
    Result OpenLayer(Out<u64> out_size, OutBuffer<BufferAttr_HipcMapAlias> out_native_window,
                     DisplayName display_name, u64 layer_id, ClientAppletResourceUserId aruid);
    Result CloseLayer(u64 layer_id);
    Result CreateStrayLayer(Out<u64> out_layer_id, Out<u64> out_size,
                            OutBuffer<BufferAttr_HipcMapAlias> out_native_window, u32 flags,
                            u64 display_id);
    Result DestroyStrayLayer(u64 layer_id);
    Result GetDisplayVsyncEvent(OutCopyHandle<Kernel::KReadableEvent> out_vsync_event,
                                u64 display_id);
    Result ConvertScalingMode(Out<ConvertedScaleMode> out_scaling_mode, NintendoScaleMode mode);
    Result Cmd2103(Out<std::array<u8, 0x18>> out_unk18);
    Result GetIndirectLayerImageMap(
        Out<u64> out_size, Out<u64> out_stride,
        OutBuffer<BufferAttr_HipcMapTransferAllowsNonSecure | BufferAttr_HipcMapAlias> out_buffer,
        s64 width, s64 height, u64 indirect_layer_consumer_handle,
        ClientAppletResourceUserId aruid);
    Result GetIndirectLayerImageRequiredMemoryInfo(Out<s64> out_size, Out<s64> out_alignment,
                                                   s64 width, s64 height);

private:
    const std::shared_ptr<Container> m_container;

    KernelHelpers::ServiceContext m_context;
    std::mutex m_lock{};
    std::set<u64> m_open_layer_ids{};
    std::set<u64> m_stray_layer_ids{};
    std::map<u64, Event> m_display_vsync_events{};
    bool m_vsync_event_fetched{false};
};

}

namespace Core {
class System;
}

namespace Service::VI {

class Container;
class IApplicationDisplayService;
enum class Policy : u32;

class IApplicationRootService final : public ServiceFramework<IApplicationRootService> {
public:
    explicit IApplicationRootService(Core::System& system_, std::shared_ptr<Container> container);
    ~IApplicationRootService() override;

private:
    Result GetDisplayService(
        Out<SharedPointer<IApplicationDisplayService>> out_application_display_service,
        Policy policy);

private:
    const std::shared_ptr<Container> m_container;
};

}

namespace Kernel {
class KernelCore;
}

namespace Service {
class Event;
}

namespace Service::VI {

class DisplayList;

class VsyncManager {
public:
    explicit VsyncManager();
    ~VsyncManager();

    void SignalVsync(Kernel::KernelCore& kernel);
    void LinkVsyncEvent(Event* event) {
        m_vsync_events.insert(event);
    }
    void UnlinkVsyncEvent(Event* event) {
        m_vsync_events.erase(event);
    }

private:
    std::set<Event*> m_vsync_events;
};

}

namespace Core {
class System;
}

namespace Core::Timing {
struct EventType;
}

namespace Service {
class Event;
}

namespace Service::VI {

class Container;
class DisplayList;

class Conductor {
public:
    explicit Conductor(Core::System& system, Container& container, DisplayList& displays);
    ~Conductor();

    void LinkVsyncEvent(u64 display_id, Event* event);
    void UnlinkVsyncEvent(u64 display_id, Event* event);

private:
    void ProcessVsync();
    void VsyncThread(std::stop_token token);
    s64 GetNextTicks() const;
    s64 GetFramePeriodNs() const;

private:
    Core::System& m_system;
    Container& m_container;
    ::Common::unordered_map<u64, VsyncManager> m_vsync_managers;
    std::shared_ptr<Core::Timing::EventType> m_event;
    Common::Event m_signal;
    std::jthread m_thread;

private:
    s32 m_swap_interval = 1;
    f32 m_compose_speed_scale = 1.0f;
};

}

namespace Service::VI {

class Display {
public:
    constexpr Display() = default;

    void Initialize(u64 id, const DisplayName& display_name) {
        m_id = id;
        m_display_name = display_name;
        m_is_initialized = true;
    }

    void Finalize() {
        m_id = {};
        m_display_name = {};
        m_is_initialized = {};
    }

    u64 GetId() const {
        return m_id;
    }

    const DisplayName& GetDisplayName() const {
        return m_display_name;
    }

    bool IsInitialized() const {
        return m_is_initialized;
    }

private:
    u64 m_id{};
    DisplayName m_display_name{};
    bool m_is_initialized{};
};

}

namespace Service::VI {

class DisplayList {
public:
    constexpr DisplayList() = default;

    bool CreateDisplay(const DisplayName& name) {
        Display* const display = this->GetFreeDisplay();
        if (!display) {
            return false;
        }

        display->Initialize(m_next_id++, name);
        return true;
    }

    bool DestroyDisplay(u64 display_id) {
        Display* display = this->GetDisplayById(display_id);
        if (!display) {
            return false;
        }

        display->Finalize();
        return true;
    }

    Display* GetDisplayByName(const DisplayName& name) {
        for (auto& display : m_displays) {
            if (display.IsInitialized() &&
                std::strncmp(name.data(), display.GetDisplayName().data(), sizeof(DisplayName)) ==
                    0) {
                return &display;
            }
        }

        return nullptr;
    }

    Display* GetDisplayById(u64 display_id) {
        for (auto& display : m_displays) {
            if (display.IsInitialized() && display.GetId() == display_id) {
                return &display;
            }
        }

        return nullptr;
    }

    template <typename F>
    void ForEachDisplay(F&& cb) {
        for (auto& display : m_displays) {
            if (display.IsInitialized()) {
                cb(display);
            }
        }
    }

private:
    Display* GetFreeDisplay() {
        for (auto& display : m_displays) {
            if (!display.IsInitialized()) {
                return &display;
            }
        }

        return nullptr;
    }

private:
    std::array<Display, 8> m_displays{};
    u64 m_next_id{};
};

}

namespace Service::VI {

class Display;

class Layer {
public:
    constexpr Layer() = default;

    void Initialize(u64 id, u64 owner_aruid, Display* display, s32 consumer_binder_id,
                    s32 producer_binder_id) {
        m_id = id;
        m_owner_aruid = owner_aruid;
        m_display = display;
        m_consumer_binder_id = consumer_binder_id;
        m_producer_binder_id = producer_binder_id;
        m_is_initialized = true;
    }

    void Finalize() {
        m_id = {};
        m_owner_aruid = {};
        m_display = {};
        m_consumer_binder_id = {};
        m_producer_binder_id = {};
        m_is_initialized = {};
    }

    void Open() {
        m_is_open = true;
    }

    void Close() {
        m_is_open = false;
    }

    u64 GetId() const {
        return m_id;
    }

    u64 GetOwnerAruid() const {
        return m_owner_aruid;
    }

    Display* GetDisplay() const {
        return m_display;
    }

    s32 GetConsumerBinderId() const {
        return m_consumer_binder_id;
    }

    s32 GetProducerBinderId() const {
        return m_producer_binder_id;
    }

    bool IsInitialized() const {
        return m_is_initialized;
    }

    bool IsOpen() const {
        return m_is_open;
    }

private:
    u64 m_id{};
    u64 m_owner_aruid{};
    Display* m_display{};
    s32 m_consumer_binder_id{};
    s32 m_producer_binder_id{};
    bool m_is_initialized{};
    bool m_is_open{};
};

}

namespace Service::VI {

class LayerList {
public:
    constexpr LayerList() = default;

    Layer* CreateLayer(u64 owner_aruid, Display* display, s32 consumer_binder_id,
                       s32 producer_binder_id) {
        Layer* const layer = GetFreeLayer();
        if (!layer) {
            return nullptr;
        }

        layer->Initialize(++m_next_id, owner_aruid, display, consumer_binder_id,
                          producer_binder_id);
        return layer;
    }

    bool DestroyLayer(u64 layer_id) {
        Layer* const layer = GetLayerById(layer_id);
        if (!layer) {
            return false;
        }

        layer->Finalize();
        return true;
    }

    Layer* GetLayerById(u64 layer_id) {
        for (auto& layer : m_layers) {
            if (layer.IsInitialized() && layer.GetId() == layer_id) {
                return &layer;
            }
        }

        return nullptr;
    }

    template <typename F>
    void ForEachLayer(F&& cb) {
        for (auto& layer : m_layers) {
            if (layer.IsInitialized()) {
                cb(layer);
            }
        }
    }

private:
    Layer* GetFreeLayer() {
        for (auto& layer : m_layers) {
            if (!layer.IsInitialized()) {
                return &layer;
            }
        }

        return nullptr;
    }

private:
    std::array<Layer, 8> m_layers{};
    u64 m_next_id{};
};

}

namespace Kernel {
class KPageGroup;
class KReadableEvent;
}

namespace Service::android {
class BufferQueueProducer;
}

namespace Service::Nvidia {
class Module;
}

union Result;

namespace Service::VI {

class Container;

struct SharedMemorySlot {
    u64 buffer_offset;
    u64 size;
    s32 width;
    s32 height;
};
static_assert(sizeof(SharedMemorySlot) == 0x18, "SharedMemorySlot has wrong size");

struct SharedMemoryPoolLayout {
    s32 num_slots;
    std::array<SharedMemorySlot, 0x10> slots;
};
static_assert(sizeof(SharedMemoryPoolLayout) == 0x188, "SharedMemoryPoolLayout has wrong size");

struct SharedBufferSession;

enum class CaptureKind : u32 {
    LastApplication,
    LastForeground,
    CallerApplet,
};

class SharedBufferManager final {
public:
    explicit SharedBufferManager(Core::System& system, Container& container,
                                 std::shared_ptr<Nvidia::Module> nvdrv);
    ~SharedBufferManager();

    Result CreateSession(Kernel::KProcess* owner_process, u64* out_buffer_id, u64* out_layer_handle,
                         u64 display_id, bool enable_blending);
    void DestroySession(Kernel::KProcess* owner_process);

    Result GetSharedBufferMemoryHandleId(u64* out_buffer_size, s32* out_nvmap_handle,
                                         SharedMemoryPoolLayout* out_pool_layout, u64 buffer_id,
                                         u64 applet_resource_user_id);
    Result AcquireSharedFrameBuffer(android::Fence* out_fence, std::array<s32, 4>& out_slots,
                                    s64* out_target_slot, u64 layer_id);
    Result PresentSharedFrameBuffer(android::Fence fence, Common::Rectangle<s32> crop_region,
                                    u32 transform, s32 swap_interval, u64 layer_id, s64 slot);
    Result CancelSharedFrameBuffer(u64 layer_id, s64 slot);
    Result GetSharedFrameBufferAcquirableEvent(Kernel::KReadableEvent** out_event, u64 layer_id);

    Result WriteAppletCaptureBuffer(bool* out_was_written, s32* out_layer_index, CaptureKind kind);
    Result ClearAppletCaptureBuffer(s32 layer_index, u32 color);

private:
    const SharedBufferSession* FindSessionByLayerIdLocked(u64 layer_id) const;

    Result GetProducerSlotLocked(s32* out_producer_slot, u64 layer_id, s64 pool_slot) const;

    u64 m_next_buffer_id = 1;
    u64 m_display_id = 0;
    u64 m_buffer_id = 0;
    SharedMemoryPoolLayout m_pool_layout = {};
    std::map<u64, SharedBufferSession> m_sessions;
    std::unique_ptr<Kernel::KPageGroup> m_buffer_page_group;

    std::mutex m_guard;
    Core::System& m_system;
    Container& m_container;
    const std::shared_ptr<Nvidia::Module> m_nvdrv;
};

struct SharedBufferSession {
    Nvidia::DeviceFD nvmap_fd = {};
    Nvidia::NvCore::SessionId session_id = {};
    u64 layer_id = {};
    u32 buffer_nvmap_handle = 0;
    u32 presentation_slot_base = 0;
};

}

union Result;

namespace Service::android {
class BufferQueueProducer;
}

namespace Service::Nvnflinger {
class IHOSBinderDriver;
class SurfaceFlinger;
}

namespace Service {
class Event;
}

namespace Service::VI {

class SharedBufferManager;

class Container {
public:
    explicit Container(Core::System& system);
    ~Container();

    void OnTerminate();

    SharedBufferManager* GetSharedBufferManager();

    Result GetBinderDriver(std::shared_ptr<Nvnflinger::IHOSBinderDriver>* out_binder_driver);
    Result GetLayerProducerHandle(std::shared_ptr<android::BufferQueueProducer>* out_producer,
                                  u64 layer_id);

    Result OpenDisplay(u64* out_display_id, const DisplayName& display_name);
    Result CloseDisplay(u64 display_id);

    Result CreateManagedLayer(u64* out_layer_id, u64 display_id, u64 owner_aruid);
    Result DestroyManagedLayer(u64 layer_id);
    Result OpenLayer(s32* out_producer_binder_id, u64 layer_id, u64 aruid);
    Result CloseLayer(u64 layer_id);

    Result CreateStrayLayer(s32* out_producer_binder_id, u64* out_layer_id, u64 display_id);
    Result DestroyStrayLayer(u64 layer_id);

    Result SetLayerVisibility(u64 layer_id, bool visible);
    Result SetLayerBlending(u64 layer_id, bool enabled);
    Result SetLayerZIndex(u64 layer_id, s32 z_index);
    Result GetLayerZIndex(u64 layer_id, s32* out_z_index);
    Result SetLayerIsOverlay(u64 layer_id, bool is_overlay);
    Result SetLayerStackMask(u64 layer_id, u32 layer_stack_mask);

    void LinkVsyncEvent(u64 display_id, Event* event);
    void UnlinkVsyncEvent(u64 display_id, Event* event);

private:
    Result CreateLayerLocked(u64* out_layer_id, u64 display_id, u64 owner_aruid);
    Result DestroyLayerLocked(u64 layer_id);
    Result OpenLayerLocked(s32* out_producer_binder_id, u64 layer_id, u64 aruid);
    Result CloseLayerLocked(u64 layer_id);

public:
    bool ComposeOnDisplay(s32* out_swap_interval, f32* out_compose_speed_scale, u64 display_id);

private:
    std::mutex m_lock{};
    DisplayList m_displays{};
    LayerList m_layers{};
    std::shared_ptr<Nvnflinger::IHOSBinderDriver> m_binder_driver{};
    std::shared_ptr<Nvnflinger::SurfaceFlinger> m_surface_flinger{};
    std::optional<SharedBufferManager> m_shared_buffer_manager{};
    std::optional<Conductor> m_conductor{};
    bool m_is_shut_down{};
};

}

namespace Kernel {
class KProcess;
}

namespace Service::VI {

class Container;

class IManagerDisplayService final : public ServiceFramework<IManagerDisplayService> {
public:
    explicit IManagerDisplayService(Core::System& system_, std::shared_ptr<Container> container);
    ~IManagerDisplayService() override;

    Result CreateSharedLayerSession(Kernel::KProcess* owner_process, u64* out_buffer_id,
                                    u64* out_layer_handle, u64 display_id, bool enable_blending);
    void DestroySharedLayerSession(Kernel::KProcess* owner_process);

    Result SetLayerBlending(bool enabled, u64 layer_id);
    Result SetLayerZIndex(s32 z_index, u64 layer_id);

public:
    Result CreateManagedLayer(Out<u64> out_layer_id, u32 flags, u64 display_id,
                              AppletResourceUserId aruid);
    Result DestroyManagedLayer(u64 layer_id);
    Result AddToLayerStack(u32 stack_id, u64 layer_id);
    Result SetLayerVisibility(bool visible, u64 layer_id);

private:
    const std::shared_ptr<Container> m_container;
};

}

namespace Core {
class System;
}

namespace Service::VI {

class Container;
class IApplicationDisplayService;
enum class Policy : u32;

class IManagerRootService final : public ServiceFramework<IManagerRootService> {
public:
    explicit IManagerRootService(Core::System& system_, std::shared_ptr<Container> container);
    ~IManagerRootService() override;

    Result GetDisplayService(
        Out<SharedPointer<IApplicationDisplayService>> out_application_display_service,
        Policy policy);

private:
    const std::shared_ptr<Container> m_container;
};

}

namespace Core {
class System;
}

union Result;

namespace Service::VI {

class Container;
class IApplicationDisplayService;
enum class Permission;
enum class Policy : u32;

Result GetApplicationDisplayService(
    std::shared_ptr<IApplicationDisplayService>* out_application_display_service,
    Core::System& system, std::shared_ptr<Container> container, Permission permission,
    Policy policy);

}

namespace Service::VI {
struct DisplayMode;

class Container;

class ISystemDisplayService final : public ServiceFramework<ISystemDisplayService> {
public:
    explicit ISystemDisplayService(Core::System& system_, std::shared_ptr<Container> container);
    ~ISystemDisplayService() override;

private:
    Result GetLayerZ(Out<u64> out_z_value, u64 layer_id);
    Result SetLayerZ(u64 layer_id, u64 z_value);
    Result SetLayerVisibility(bool visible, u64 layer_id);
    Result ListDisplayModes(Out<u64> out_count, u64 display_id,
                            OutArray<DisplayMode, BufferAttr_HipcMapAlias> out_display_modes);
    Result GetDisplayMode(Out<DisplayMode> out_display_mode, u64 display_id);

    Result GetSharedBufferMemoryHandleId(
        Out<s32> out_nvmap_handle, Out<u64> out_size,
        OutLargeData<SharedMemoryPoolLayout, BufferAttr_HipcMapAlias> out_pool_layout,
        u64 buffer_id, ClientAppletResourceUserId aruid);
    Result OpenSharedLayer(u64 layer_id);
    Result ConnectSharedLayer(u64 layer_id);
    Result GetSharedFrameBufferAcquirableEvent(OutCopyHandle<Kernel::KReadableEvent> out_event,
                                               u64 layer_id);
    Result AcquireSharedFrameBuffer(Out<android::Fence> out_fence,
                                    Out<std::array<s32, 4>> out_slots, Out<s64> out_target_slot,
                                    u64 layer_id);
    Result PresentSharedFrameBuffer(android::Fence fence, Common::Rectangle<s32> crop_region,
                                    u32 window_transform, s32 swap_interval, u64 layer_id,
                                    s64 surface_id);
    Result CancelSharedFrameBuffer(u64 layer_id, s64 slot);

private:
    const std::shared_ptr<Container> m_container;
};

}

namespace Core {
class System;
}

namespace Service::VI {

class Container;
class IApplicationDisplayService;
enum class Policy : u32;

class ISystemRootService final : public ServiceFramework<ISystemRootService> {
public:
    explicit ISystemRootService(Core::System& system_, std::shared_ptr<Container> container);
    ~ISystemRootService() override;

private:
    Result GetDisplayService(
        Out<SharedPointer<IApplicationDisplayService>> out_application_display_service,
        Policy policy);

    const std::shared_ptr<Container> m_container;
};

}

namespace Core {
class System;
}

namespace Service::VI {

void LoopProcess(Core::System& system, std::stop_token token);

}

namespace Service::VI {

#include "core/hle/results/vi.inc"

}
