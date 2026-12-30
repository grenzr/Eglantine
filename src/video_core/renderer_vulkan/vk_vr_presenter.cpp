// SPDX-License-Identifier: GPL-3.0-or-later
//
// Experimental in-emulator VR presenter (frame-sequential stereo).
//
//  * The game renders one full frame per eye, alternately. Each eye gets correct parallax and a
//    head-tracked camera, but the eyes are one game frame apart in time.
//  * The eye image is the game's composited output mapped through a projection layer using the
//    game's field of view, letterboxed so the aspect stays correct.
//  * OpenXR is resolved with LoadLibrary/GetProcAddress, so the emulator has no link dependency.

#include "video_core/renderer_vulkan/vk_vr_presenter.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <fmt/format.h>

#include "common/logging.h"
#include "common/switches.h"
#include "common/thread.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_stereo_present.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vr_camera_override.h"
#include "video_core/vr_geometry_probe.h"

#ifdef EGLANTINE_HAS_OPENXR
#define VK_USE_PLATFORM_WIN32_KHR 1
#define XR_USE_GRAPHICS_API_VULKAN 1
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#endif

namespace Vulkan {

namespace {

constexpr float kDegreesToRadians = 0.01745329252f;
constexpr float kRadiansToDegrees = 57.295779513f;

float EnvFloat(Common::Switch::Name name, float fallback = 0.0f) {
    if (const char* value = Common::Switch::Get(name)) {
        return std::strtof(value, nullptr);
    }
    return fallback;
}

#ifdef EGLANTINE_HAS_OPENXR

/// EDEN_VR_NULL_RUNTIME: no OpenXR session at all. Images of the presenter stand in for the
/// runtime's and are "shown" 72 times a second, so the detached hand-over runs without a
/// headset (timing and plumbing only; nothing is displayed).
bool NullRuntime() {
    static const bool null_runtime = Common::Switch::Get("EDEN_VR_NULL_RUNTIME") != nullptr;
    return null_runtime;
}

/// An image the size of an eye, in the format of the runtime's.
VkImageCreateInfo EyeImageInfo(VkExtent2D extent) {
    return {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_SRGB,
        .extent = {extent.width, extent.height, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                 VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
}

void* OpenXrModule() {
#ifdef _WIN32
    static HMODULE module = LoadLibraryA("openxr_loader.dll");
    return module;
#else
    static void* module = dlopen("libopenxr_loader.so.1", RTLD_NOW);
    return module;
#endif
}

template <typename T>
T LoadXr(const char* name);

/// Optional runtime extensions, enabled when the runtime offers them.
std::vector<const char*> InstanceExtensions(const char* required) {
    std::vector<const char*> names{required};
    const auto enumerate = LoadXr<PFN_xrEnumerateInstanceExtensionProperties>(
        "xrEnumerateInstanceExtensionProperties");
    uint32_t count = 0;
    if (enumerate == nullptr || XR_FAILED(enumerate(nullptr, 0, &count, nullptr)) || count == 0) {
        return names;
    }
    std::vector<XrExtensionProperties> offered(count, {XR_TYPE_EXTENSION_PROPERTIES});
    if (XR_FAILED(enumerate(nullptr, count, &count, offered.data()))) {
        return names;
    }
    for (const auto& extension : offered) {
        if (std::strcmp(extension.extensionName, XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME) == 0) {
            names.push_back(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
        }
    }
    return names;
}

template <typename T>
T LoadXr(const char* name) {
    void* module = OpenXrModule();
    if (module == nullptr) {
        return nullptr;
    }
#ifdef _WIN32
    return reinterpret_cast<T>(GetProcAddress(static_cast<HMODULE>(module), name));
#else
    return reinterpret_cast<T>(dlsym(module, name));
#endif
}

using PfnGetInstanceProcAddr = XrResult(XRAPI_PTR*)(XrInstance, const char*, PFN_xrVoidFunction*);
using PfnGetVulkanRequirements =
    XrResult(XRAPI_PTR*)(XrInstance, XrSystemId, XrGraphicsRequirementsVulkanKHR*);
using PfnGetRequired = XrResult(XRAPI_PTR*)(XrInstance, uint32_t*, char*);
using PfnGetVulkanDevice1 =
    XrResult(XRAPI_PTR*)(XrInstance, XrSystemId, VkInstance, VkPhysicalDevice*);

static std::vector<std::string> RequiredList(PfnGetRequired fn, XrInstance instance) {
    std::vector<std::string> names;
    uint32_t count = 0;
    if (fn == nullptr || XR_FAILED(fn(instance, &count, nullptr)) || count == 0) {
        return names;
    }
    std::vector<char> buffer(count * XR_MAX_EXTENSION_NAME_SIZE);
    if (XR_FAILED(fn(instance, &count, buffer.data()))) {
        return names;
    }
    for (uint32_t i = 0; i < count; ++i) {
        names.emplace_back(buffer.data() + i * XR_MAX_EXTENSION_NAME_SIZE);
    }
    return names;
}
using PfnCreateVulkanInstance = XrResult(XRAPI_PTR*)(XrInstance, const XrVulkanInstanceCreateInfoKHR*,
                                                    VkInstance*, VkResult*);
using PfnGetVulkanDevice = XrResult(XRAPI_PTR*)(XrInstance,
                                                const XrVulkanGraphicsDeviceGetInfoKHR*,
                                                VkPhysicalDevice*);
using PfnCreateVulkanDevice = XrResult(XRAPI_PTR*)(XrInstance, const XrVulkanDeviceCreateInfoKHR*,
                                                  VkDevice*, VkResult*);

#endif // EGLANTINE_HAS_OPENXR

} // namespace

struct VrPresenter::Impl {
#ifdef EGLANTINE_HAS_OPENXR
    // Entry points resolved from the loader.
    decltype(&xrGetInstanceProcAddr) GetInstanceProcAddr{};
    decltype(&xrCreateInstance) CreateInstance{};
    decltype(&xrDestroyInstance) DestroyInstance{};
    decltype(&xrGetSystem) GetSystem{};
    decltype(&xrCreateSession) CreateSession{};
    decltype(&xrDestroySession) DestroySession{};
    decltype(&xrCreateReferenceSpace) CreateReferenceSpace{};
    decltype(&xrDestroySpace) DestroySpace{};
    decltype(&xrEnumerateViewConfigurationViews) EnumerateViewConfig{};
    decltype(&xrCreateSwapchain) CreateSwapchain{};
    decltype(&xrDestroySwapchain) DestroySwapchain{};
    decltype(&xrEnumerateSwapchainImages) EnumerateSwapchainImages{};
    decltype(&xrAcquireSwapchainImage) AcquireSwapchainImage{};
    decltype(&xrWaitSwapchainImage) WaitSwapchainImage{};
    decltype(&xrReleaseSwapchainImage) ReleaseSwapchainImage{};
    decltype(&xrPollEvent) PollEvent{};
    decltype(&xrBeginSession) BeginSession{};
    decltype(&xrEndSession) EndSession{};
    decltype(&xrWaitFrame) WaitFrame{};
    decltype(&xrBeginFrame) BeginFrame{};
    decltype(&xrEndFrame) EndFrame{};
    decltype(&xrLocateViews) LocateViews;
    // XR_FB_display_refresh_rate; null when the runtime does not offer it.
    PFN_xrEnumerateDisplayRefreshRatesFB EnumerateRefreshRates{};
    PFN_xrGetDisplayRefreshRateFB GetRefreshRate{};
    PFN_xrRequestDisplayRefreshRateFB RequestRefreshRate{};
    PfnGetVulkanRequirements GetVulkanRequirements{};
    PfnGetVulkanDevice1 GetVulkanDevice1{};
    PfnCreateVulkanInstance CreateVulkanInstance{};
    PfnGetVulkanDevice GetVulkanDevice{};

    XrInstance instance{XR_NULL_HANDLE};
    XrSystemId system{XR_NULL_SYSTEM_ID};
    bool borrowed_instance{};
    XrSession session{XR_NULL_HANDLE};
    XrSpace space{XR_NULL_HANDLE};

    struct Eye {
        XrSwapchain swapchain{XR_NULL_HANDLE};
        int32_t width{};
        int32_t height{};
        std::vector<XrSwapchainImageVulkanKHR> images;
        VkExtent2D content_extent{}; // 16:9 letterbox inside the eye image
        VkOffset2D content_offset{};
    };
    std::chrono::steady_clock::time_point next_attempt{};
    std::array<Eye, 2> eyes{};
    std::vector<XrViewConfigurationView> view_config;
#endif

    const Device* device{};
    Scheduler* scheduler{};
    const MemoryAllocator* allocator{};
    uint64_t dump_index{};
    VkFormat format{VK_FORMAT_UNDEFINED};
    VkExtent2D source_extent{};

    uint64_t xr_frames{};
    std::atomic<bool> running{};
    std::atomic<bool> restart_session{};

    // The external hand-over (EnsureStartedExternal): the presenting thread acquires, writes and
    // releases the images; FrameLoop submits the frames.
    bool external{};
    std::mutex* queue_mutex{};
    std::jthread frame_thread;

#ifdef EGLANTINE_HAS_OPENXR
    // One camera setting per game frame; the serial tells which one a frame was rendered with.
    struct Latch {
        uint64_t serial{};
        int eye{};
        XrPosef pose{}; // real-world eye pose (LOCAL space) the camera was set up for
    };
    std::array<Latch, 16> latches{};
    uint64_t next_serial{1};
    uint64_t consumed_serial{};
    uint64_t stalled_composites{};
    int next_eye{};

    // Fresh eye images waiting for the next projection layer, and the pose each was rendered at.
    bool fresh[2]{};
    // The held pair fills each whole eye image with that eye's own lens frustum.
    bool submit_full{};
    bool submit_panel{};
    XrPosef panel_pose{{0, 0, 0, 1}, {0, 0, -VideoCommon::VR::UiPanelDistance}};
    uint64_t held_serial{};
    uint64_t live_submitted_serial{};
    XrPosef held_pose[2]{};
    XrPosef submitted_pose[2]{};
    XrFovf submitted_fov[2]{};

    XrTime last_display_time{};
    XrDuration display_period{};
    XrPosef reference{{0, 0, 0, 1}, {0, 0, 0}};
    bool have_reference{};
    uint32_t seen_recenter{};
    XrPosef last_eye_pose[2]{{{0, 0, 0, 1}, {-0.032f, 0, 0}}, {{0, 0, 0, 1}, {0.032f, 0, 0}}};

    using Frustums = std::array<VideoCommon::VR::EyeFrustum, 2>;
    Frustums located_frustums{};
    bool LocateEyes(const VideoCommon::VR::VrTuning::Snapshot& tuning, Frustums& frustums);
    void Dump(VkImage image, VkExtent2D extent, const char* kind, uint64_t serial, int eye,
              const XrPosef& pose, const XrFovf& fov);
    void LatchNext();
    void BlitInto(int eye, VkImage image, VkExtent2D extent, bool fill = false);

    /// What the images last released hold. Guards the swapchains too: an image is acquired or
    /// released, or a frame ended with them, one at a time.
    std::mutex link_mutex;
    struct Shown {
        bool valid{};
        bool pair{}; ///< false: a flat picture in the left image's content rectangle
        XrPosef pose[2]{};
        XrFovf fov[2]{};
        uint64_t serial{};
    } shown;
    uint64_t shown_submitted{};
    uint64_t pairs_shown{};
    bool acquired[2]{};

    // The detached hand-over (EDEN_VR_XR_QUEUE). In xrEndFrame the runtime waits for the queue
    // it was given to finish everything submitted to it. On the renderer's queue that is the
    // whole backlog of the game's frames, and the renderer cannot submit meanwhile. Detached,
    // the runtime has a queue of its own: the presenting thread writes each picture into a
    // slot (images of the presenter) and never calls the runtime or waits for it, and
    // FrameLoop copies a slot into the runtime's images on that queue once the GPU has
    // finished it. link_mutex guards the slots' states and is never held across a call to the
    // runtime.
    bool detached{};
    bool null_runtime{};
    std::atomic<bool> handover_broken{};
    std::mutex completion_mutex;
    struct Slot {
        enum class State {
            Free,
            Writing, ///< handed to the presenting thread
            Pending, ///< its commands are submitted; `value` of `semaphore` says finished
            Copying, ///< FrameLoop is copying it to the runtime
        };
        State state{State::Free};
        std::array<vk::Image, 2> image;
        bool pair{};
        XrPosef pose[2]{};
        XrFovf fov[2]{};
        VkSemaphore semaphore{VK_NULL_HANDLE};
        uint64_t value{};
        uint64_t order{};
        std::chrono::steady_clock::time_point released{};
    };
    std::array<Slot, 3> slots;
    int writing_slot{-1};
    uint64_t slot_order{};
    uint64_t published_order{};
    bool withdraw{};
    vk::Queue xr_queue;
    vk::CommandPool xr_pool;
    vk::CommandBuffers xr_cmds;
    vk::Fence xr_fence;
    /// The null runtime's stand-ins for the runtime's swapchain images.
    std::array<std::vector<vk::Image>, 2> null_images;
    std::array<uint32_t, 2> null_index{};

    /// The renderer's queue, which the runtime uses too unless it has one of its own.
    std::unique_lock<std::mutex> LockQueue() {
        return detached ? std::unique_lock<std::mutex>{} : std::unique_lock<std::mutex>{*queue_mutex};
    }
    void FitContent(Eye& eye) const;
    bool CreateDetached();
    void DestroyDetached();
    bool SlotFinished(const Slot& slot) const;
    void PublishFinished();
    bool CopySlot(const Slot& slot, const std::array<VkImage, 2>& target, size_t count);
    void NoteFrame(bool ended, bool show, int end_result);
    void DumpHandover(const std::array<VkImage, 2>& target, size_t count, bool pair);
    void PollEvents();
    void FrameLoop(std::stop_token stop);
    void ReadRefreshRates();
    void ApplyRefreshRequest();
#endif

    void AdvanceFrame();
    void SubmitPair();
};

#ifdef EGLANTINE_HAS_OPENXR

namespace {

void LogXr(const char* what, XrResult result) {
    LOG_ERROR(Render_Vulkan, "VR: {} failed ({} )", what, static_cast<int>(result));
}

} // namespace

#endif // EGLANTINE_HAS_OPENXR

bool VrPresenter::Requested() {
    static const bool requested = Common::Switch::Get("EDEN_VR_STEREO") != nullptr ||
                                  Common::Switch::Get("EDEN_VR_NULL_RUNTIME") != nullptr;
    return requested;
}

VrPresenter::VrPresenter() : impl{std::make_unique<Impl>()} {}

void VrPresenter::SetAllocator(const MemoryAllocator* allocator) {
    impl->allocator = allocator;
}

VrPresenter::~VrPresenter() {
    Shutdown();
}

void VrPresenter::Shutdown() {
#ifdef EGLANTINE_HAS_OPENXR
    if (impl->frame_thread.joinable()) {
        impl->frame_thread.request_stop();
        impl->frame_thread.join();
    }
    if ((impl->session != XR_NULL_HANDLE || impl->null_runtime) && impl->external &&
        impl->queue_mutex != nullptr && impl->device != nullptr) {
        // The presenting thread's commands over the runtime's images have been submitted.
        std::scoped_lock lock{*impl->queue_mutex};
        void(impl->device->GetLogical().WaitIdle());
    } else if (impl->session != XR_NULL_HANDLE && impl->scheduler != nullptr) {
        impl->scheduler->Finish();
    }
    impl->shown = {};
    impl->acquired[0] = impl->acquired[1] = false;
    impl->DestroyDetached();
    for (auto& eye : impl->eyes) {
        if (eye.swapchain != XR_NULL_HANDLE) {
            impl->DestroySwapchain(eye.swapchain);
            eye.swapchain = XR_NULL_HANDLE;
        }
    }
    if (impl->space != XR_NULL_HANDLE) {
        impl->DestroySpace(impl->space);
        impl->space = XR_NULL_HANDLE;
    }
    if (impl->session != XR_NULL_HANDLE) {
        impl->DestroySession(impl->session);
        impl->session = XR_NULL_HANDLE;
    }
    if (impl->instance != XR_NULL_HANDLE) {
        // The runtime-owned instance also owns the Vulkan objects; it must outlive the renderer.
        if (!impl->borrowed_instance) {
            impl->DestroyInstance(impl->instance);
        }
        impl->instance = XR_NULL_HANDLE;
    }
#endif
    impl->running = false;
    impl->restart_session = false;
    active = false;
}

bool VrPresenter::EnsureStarted(const Device& device, Scheduler& scheduler, VkFormat source_format,
                                VkExtent2D source_extent) {
#ifdef EGLANTINE_HAS_OPENXR
    if (impl->restart_session) {
        Shutdown();
        impl->have_reference = false;
        impl->last_display_time = 0;
        impl->fresh[0] = impl->fresh[1] = false;
        impl->held_serial = 0;
        impl->system = XR_NULL_SYSTEM_ID;
        impl->next_attempt = std::chrono::steady_clock::now() + std::chrono::seconds{1};
        LOG_INFO(Render_Vulkan, "VR: restarting lost OpenXR session; retaining Vulkan device");
    }
    if (active) {
        return true;
    }
    if (disabled) {
        return false;
    }
    // The headset comes and goes (Link handshakes, sleep, cable). Retry quietly rather than
    // latching VR off for the whole process on a transient "no HMD" answer.
    const auto now = std::chrono::steady_clock::now();
    if (now < impl->next_attempt) {
        return false;
    }
    impl->device = &device;
    impl->scheduler = &scheduler;
    impl->format = source_format;
    impl->source_extent = source_extent;
    {
        auto& tuning = VideoCommon::VR::vr_tuning;
        std::scoped_lock lock{tuning.mutex};
        tuning.units_per_meter = EnvFloat("EDEN_VR_UNITS_PER_METER", tuning.units_per_meter);
        tuning.ipd_scale = EnvFloat("EDEN_VR_IPD_SCALE", tuning.ipd_scale);
    }

    auto& d = *impl;
    d.null_runtime = NullRuntime();
    d.detached = d.external && device.HasAuxGraphicsQueue() && d.allocator != nullptr;
    d.handover_broken = false;
    if (d.null_runtime) {
        if (!d.detached) {
            LOG_ERROR(Render_Vulkan, "VR: the null runtime needs EDEN_VR_XR_QUEUE and a renderer "
                                     "that presents on its own thread");
            disabled = true;
            return false;
        }
        try {
            for (size_t e = 0; e < d.eyes.size(); ++e) {
                // A Quest 2's eye image.
                d.eyes[e].width = 2080;
                d.eyes[e].height = 2096;
                d.FitContent(d.eyes[e]);
                d.eyes[e].images.clear();
                for (int i = 0; i < 3; ++i) {
                    d.null_images[e].push_back(d.allocator->CreateImage(EyeImageInfo(
                        {static_cast<uint32_t>(d.eyes[e].width),
                         static_cast<uint32_t>(d.eyes[e].height)})));
                    XrSwapchainImageVulkanKHR image{XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR};
                    image.image = *d.null_images[e].back();
                    d.eyes[e].images.push_back(image);
                }
            }
        } catch (const vk::Exception& exception) {
            LOG_ERROR(Render_Vulkan, "VR: null runtime images: {}", exception.what());
            Shutdown();
            disabled = true;
            return false;
        }
        if (!d.CreateDetached()) {
            Shutdown();
            disabled = true;
            return false;
        }
        LOG_INFO(Render_Vulkan, "VR: null runtime: no session; pictures are handed to stand-in "
                                "images 72 times a second");
        d.running = true;
        active = true;
        return true;
    }
    d.CreateInstance = LoadXr<decltype(&xrCreateInstance)>("xrCreateInstance");
    d.DestroyInstance = LoadXr<decltype(&xrDestroyInstance)>("xrDestroyInstance");
    d.GetSystem = LoadXr<decltype(&xrGetSystem)>("xrGetSystem");
    d.CreateSession = LoadXr<decltype(&xrCreateSession)>("xrCreateSession");
    d.DestroySession = LoadXr<decltype(&xrDestroySession)>("xrDestroySession");
    d.CreateReferenceSpace = LoadXr<decltype(&xrCreateReferenceSpace)>("xrCreateReferenceSpace");
    d.DestroySpace = LoadXr<decltype(&xrDestroySpace)>("xrDestroySpace");
    d.EnumerateViewConfig =
        LoadXr<decltype(&xrEnumerateViewConfigurationViews)>("xrEnumerateViewConfigurationViews");
    d.CreateSwapchain = LoadXr<decltype(&xrCreateSwapchain)>("xrCreateSwapchain");
    d.DestroySwapchain = LoadXr<decltype(&xrDestroySwapchain)>("xrDestroySwapchain");
    d.EnumerateSwapchainImages =
        LoadXr<decltype(&xrEnumerateSwapchainImages)>("xrEnumerateSwapchainImages");
    d.AcquireSwapchainImage =
        LoadXr<decltype(&xrAcquireSwapchainImage)>("xrAcquireSwapchainImage");
    d.WaitSwapchainImage = LoadXr<decltype(&xrWaitSwapchainImage)>("xrWaitSwapchainImage");
    d.ReleaseSwapchainImage = LoadXr<decltype(&xrReleaseSwapchainImage)>("xrReleaseSwapchainImage");
    d.PollEvent = LoadXr<decltype(&xrPollEvent)>("xrPollEvent");
    d.BeginSession = LoadXr<decltype(&xrBeginSession)>("xrBeginSession");
    d.EndSession = LoadXr<decltype(&xrEndSession)>("xrEndSession");
    d.WaitFrame = LoadXr<decltype(&xrWaitFrame)>("xrWaitFrame");
    d.BeginFrame = LoadXr<decltype(&xrBeginFrame)>("xrBeginFrame");
    d.EndFrame = LoadXr<decltype(&xrEndFrame)>("xrEndFrame");
    d.LocateViews = LoadXr<decltype(&xrLocateViews)>("xrLocateViews");
    d.GetInstanceProcAddr = LoadXr<decltype(&xrGetInstanceProcAddr)>("xrGetInstanceProcAddr");
    if (d.CreateInstance == nullptr || d.GetInstanceProcAddr == nullptr) {
        LOG_ERROR(Render_Vulkan, "VR: openxr_loader.dll not usable; VR disabled");
        disabled = true;
        return false;
    }

    const std::vector<const char*> enabled_extensions = InstanceExtensions("XR_KHR_vulkan_enable");
    XrInstanceCreateInfo instance_info{XR_TYPE_INSTANCE_CREATE_INFO};
    std::snprintf(instance_info.applicationInfo.applicationName,
                  XR_MAX_APPLICATION_NAME_SIZE, "Eglantine");
    instance_info.applicationInfo.applicationVersion = 1;
    instance_info.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    instance_info.enabledExtensionCount = static_cast<uint32_t>(enabled_extensions.size());
    instance_info.enabledExtensionNames = enabled_extensions.data();
    const bool adopted = VrRuntime::Instance().Ready();
    d.borrowed_instance = adopted;
    if (adopted) {
        d.instance = reinterpret_cast<XrInstance>(VrRuntime::Instance().InstanceHandle());
        d.system = static_cast<XrSystemId>(VrRuntime::Instance().SystemHandle());
        LOG_INFO(Render_Vulkan, "VR: reusing the runtime XR instance from Vulkan setup");
    }
    XrResult result = adopted ? XR_SUCCESS : d.CreateInstance(&instance_info, &d.instance);
    if (XR_FAILED(result)) {
        LogXr("xrCreateInstance", result);
        Shutdown();
        d.next_attempt = now + std::chrono::seconds{3};
        return false;
    }

    XrSystemGetInfo system_info{XR_TYPE_SYSTEM_GET_INFO};
    system_info.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    // Link reconnects can invalidate the cached system ID even when the shared instance survives.
    result = d.GetSystem(d.instance, &system_info, &d.system);
    if (XR_FAILED(result)) {
        // Normally XR_ERROR_FORM_FACTOR_UNAVAILABLE while Link is down; try again shortly.
        static bool logged{};
        if (!logged) {
            logged = true;
            LOG_INFO(Render_Vulkan, "VR: no headset yet ({}); waiting for Link", static_cast<int>(result));
        }
        Shutdown();
        d.next_attempt = now + std::chrono::seconds{3};
        return false;
    }

    PFN_xrVoidFunction raw{};
    d.GetInstanceProcAddr(d.instance,
                          adopted ? "xrGetVulkanGraphicsRequirements2KHR"
                                  : "xrGetVulkanGraphicsRequirementsKHR",
                          &raw);
    d.GetVulkanRequirements = reinterpret_cast<PfnGetVulkanRequirements>(raw);
    if (d.GetVulkanRequirements == nullptr) {
        LOG_ERROR(Render_Vulkan, "VR: XR_KHR_vulkan_enable entry point missing");
        Shutdown();
        disabled = true;
        return false;
    }

    XrGraphicsRequirementsVulkanKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
    d.GetVulkanRequirements(d.instance, d.system, &requirements);

    const auto optional = [&d](const char* name) {
        PFN_xrVoidFunction function{};
        return XR_SUCCEEDED(d.GetInstanceProcAddr(d.instance, name, &function)) ? function
                                                                                : nullptr;
    };
    d.EnumerateRefreshRates = reinterpret_cast<PFN_xrEnumerateDisplayRefreshRatesFB>(
        optional("xrEnumerateDisplayRefreshRatesFB"));
    d.GetRefreshRate =
        reinterpret_cast<PFN_xrGetDisplayRefreshRateFB>(optional("xrGetDisplayRefreshRateFB"));
    d.RequestRefreshRate = reinterpret_cast<PFN_xrRequestDisplayRefreshRateFB>(
        optional("xrRequestDisplayRefreshRateFB"));

    raw = nullptr;
    if (!adopted) {
        d.GetInstanceProcAddr(d.instance, "xrGetVulkanGraphicsDeviceKHR", &raw);
    }
    d.GetVulkanDevice1 = reinterpret_cast<PfnGetVulkanDevice1>(raw);

    // XR_KHR_vulkan_enable requires the runtime-nominated physical device and its own instance
    // extensions; report both so a rejection is diagnosable instead of a bare -38.
    // Extension entry points come from the instance, not from the loader's exports.
    PFN_xrVoidFunction ext_raw{};
    if (!adopted) {
        d.GetInstanceProcAddr(d.instance, "xrGetVulkanInstanceExtensionsRequiredKHR", &ext_raw);
    }
    const auto required_instance_ext =
        RequiredList(reinterpret_cast<PfnGetRequired>(ext_raw), d.instance);
    ext_raw = nullptr;
    if (!adopted) {
        d.GetInstanceProcAddr(d.instance, "xrGetVulkanDeviceExtensionsRequiredKHR", &ext_raw);
    }
    const auto required_device_ext =
        RequiredList(reinterpret_cast<PfnGetRequired>(ext_raw), d.instance);
    if (!required_instance_ext.empty() || !required_device_ext.empty()) {
        std::string joined;
        for (const auto& name : required_instance_ext) {
            joined += " " + name;
        }
        std::string joined_device;
        for (const auto& name : required_device_ext) {
            joined_device += " " + name;
        }
        LOG_INFO(Render_Vulkan, "VR: runtime instance extensions:{}", joined.empty() ? " none" : joined);
        LOG_INFO(Render_Vulkan, "VR: runtime device extensions:{}",
                 joined_device.empty() ? " none" : joined_device);
    }
    if (d.GetVulkanDevice1 != nullptr) {
        VkPhysicalDevice runtime_phys = VK_NULL_HANDLE;
        const XrResult device_result =
            d.GetVulkanDevice1(d.instance, d.system, device.GetInstance(), &runtime_phys);
        LOG_INFO(Render_Vulkan,
                 "VR: runtime device query {} (runtime={:#x} emulator={:#x})",
                 static_cast<int>(device_result),
                 reinterpret_cast<uintptr_t>(runtime_phys),
                 reinterpret_cast<uintptr_t>(static_cast<VkPhysicalDevice>(device.GetPhysical())));
    }

    // XR_KHR_vulkan_enable takes the application's own instance and device, which is exactly what
    // the emulator already owns.
    XrGraphicsBindingVulkanKHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR};
    binding.instance = device.GetInstance();
    binding.physicalDevice = static_cast<VkPhysicalDevice>(device.GetPhysical());
    binding.device = *device.GetLogical();
    binding.queueFamilyIndex = device.GetGraphicsFamily();
    binding.queueIndex = d.detached ? 1 : 0;
    XrSessionCreateInfo session_info{XR_TYPE_SESSION_CREATE_INFO};
    session_info.next = &binding;
    session_info.systemId = d.system;
    result = d.CreateSession(d.instance, &session_info, &d.session);
    if (XR_FAILED(result)) {
        LogXr("xrCreateSession", result);
        Shutdown();
        d.next_attempt = now + std::chrono::seconds{3};
        return false;
    }

    XrReferenceSpaceCreateInfo space_info{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    space_info.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    space_info.poseInReferenceSpace = {{0, 0, 0, 1}, {0, 0, 0}};
    result = d.CreateReferenceSpace(d.session, &space_info, &d.space);
    if (XR_FAILED(result)) {
        LogXr("xrCreateReferenceSpace", result);
        Shutdown();
        disabled = true;
        return false;
    }

    uint32_t view_count = 0;
    d.EnumerateViewConfig(d.instance, d.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0,
                          &view_count, nullptr);
    d.view_config.assign(view_count, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    d.EnumerateViewConfig(d.instance, d.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                          view_count, &view_count, d.view_config.data());
    if (view_count != 2) {
        LOG_ERROR(Render_Vulkan, "VR: expected a stereo view configuration, got {}", view_count);
        Shutdown();
        disabled = true;
        return false;
    }

    for (auto& eye : d.eyes) {
        eye.width = static_cast<int32_t>(d.view_config[0].recommendedImageRectWidth);
        eye.height = static_cast<int32_t>(d.view_config[0].recommendedImageRectHeight);
        XrSwapchainCreateInfo swapchain_info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        swapchain_info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT |
                                    XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT |
                                    XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        // The runtime prefers sRGB formats; the blit converts from the game's format.
        swapchain_info.format = VK_FORMAT_R8G8B8A8_SRGB;
        swapchain_info.sampleCount = 1;
        swapchain_info.width = eye.width;
        swapchain_info.height = eye.height;
        swapchain_info.faceCount = 1;
        swapchain_info.arraySize = 1;
        swapchain_info.mipCount = 1;
        result = d.CreateSwapchain(d.session, &swapchain_info, &eye.swapchain);
        if (XR_FAILED(result)) {
            LogXr("xrCreateSwapchain", result);
            Shutdown();
            return false;
        }
        uint32_t image_count = 0;
        d.EnumerateSwapchainImages(eye.swapchain, 0, &image_count, nullptr);
        eye.images.assign(image_count, XrSwapchainImageVulkanKHR{XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
        d.EnumerateSwapchainImages(eye.swapchain, image_count, &image_count,
                                   reinterpret_cast<XrSwapchainImageBaseHeader*>(eye.images.data()));

        d.FitContent(eye);
    }
    if (d.detached && !d.CreateDetached()) {
        Shutdown();
        disabled = true;
        return false;
    }

    LOG_INFO(Render_Vulkan,
             "VR: session ready, eye {}x{}, content {}x{} at ({}, {})",
             d.eyes[0].width, d.eyes[0].height, d.eyes[0].content_extent.width,
             d.eyes[0].content_extent.height, d.eyes[0].content_offset.x,
             d.eyes[0].content_offset.y);
    if (d.detached) {
        LOG_INFO(Render_Vulkan, "VR: detached hand-over: the runtime has a queue of its own; "
                                "finished pictures are copied to it from {} slots",
                 d.slots.size());
    }
    d.ReadRefreshRates();
    if (const float hz = EnvFloat("EDEN_VR_REFRESH_HZ"); hz > 0) {
        VideoCommon::VR::xr_refresh.request.store(hz);
    }
    active = true;
    return true;
#else
    (void)device;
    (void)scheduler;
    (void)source_format;
    (void)source_extent;
    disabled = true;
    return false;
#endif
}

#ifdef EGLANTINE_HAS_OPENXR
namespace {

XrQuaternionf QMul(const XrQuaternionf& a, const XrQuaternionf& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

XrQuaternionf QConj(const XrQuaternionf& q) {
    return {-q.x, -q.y, -q.z, q.w};
}

XrVector3f QRot(const XrQuaternionf& q, const XrVector3f& v) {
    const XrVector3f t{2.0f * (q.y * v.z - q.z * v.y), 2.0f * (q.z * v.x - q.x * v.z),
                       2.0f * (q.x * v.y - q.y * v.x)};
    return {v.x + q.w * t.x + (q.y * t.z - q.z * t.y), v.y + q.w * t.y + (q.z * t.x - q.x * t.z),
            v.z + q.w * t.z + (q.x * t.y - q.y * t.x)};
}

XrVector3f Add(const XrVector3f& a, const XrVector3f& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

XrVector3f Sub(const XrVector3f& a, const XrVector3f& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

XrVector3f Scale(const XrVector3f& a, float k) {
    return {a.x * k, a.y * k, a.z * k};
}

// Rotation about +Y only, so recentring never tilts the horizon.
XrQuaternionf YawOnly(const XrQuaternionf& q) {
    const XrVector3f forward = QRot(q, {0, 0, -1});
    const float yaw = std::atan2(-forward.x, -forward.z);
    return {0, std::sin(yaw * 0.5f), 0, std::cos(yaw * 0.5f)};
}

// Row-major rigid matrix for column vectors, the convention of VideoCommon::VR::Matrix.
VideoCommon::VR::Matrix PoseMatrix(const XrQuaternionf& q, const XrVector3f& t) {
    const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    const float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    return {1 - 2 * (yy + zz), 2 * (xy - wz),     2 * (xz + wy),     t.x,
            2 * (xy + wz),     1 - 2 * (xx + zz), 2 * (yz - wx),     t.y,
            2 * (xz - wy),     2 * (yz + wx),     1 - 2 * (xx + yy), t.z,
            0,                 0,                 0,                 1};
}

} // namespace

bool VrPresenter::Impl::LocateEyes(const VideoCommon::VR::VrTuning::Snapshot& tuning,
                                  Frustums& frustums) {
    auto& d = *this;
    if (d.last_display_time == 0) {
        return false;
    }
    std::array<XrView, 2> views{XrView{XR_TYPE_VIEW}, XrView{XR_TYPE_VIEW}};
    XrViewState state{XR_TYPE_VIEW_STATE};
    XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
    locate.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    // The eye is shown one or two headset frames from now.
    locate.displayTime = d.last_display_time + 2 * d.display_period;
    locate.space = d.space;
    uint32_t located = 0;
    if (XR_FAILED(d.LocateViews(d.session, &locate, &state, 2, &located, views.data())) ||
        located != 2 || (state.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT) == 0) {
        return false;
    }
    for (size_t e = 0; e < 2; ++e) {
        const XrFovf& f = views[e].fov;
        frustums[e] = {{std::tan(f.angleLeft), std::tan(f.angleRight), std::tan(f.angleUp),
                        std::tan(f.angleDown)},
                       true};
    }
    const XrQuaternionf head = views[0].pose.orientation;
    XrVector3f centre = Scale(Add(views[0].pose.position, views[1].pose.position), 0.5f);
    const bool valid_position = (state.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT) != 0;
    if (!valid_position) {
        centre = Scale(Add(d.last_eye_pose[0].position, d.last_eye_pose[1].position), 0.5f);
    }

    const uint32_t recenter = VideoCommon::VR::vr_tuning.recenter.load();
    if (!d.have_reference || recenter != d.seen_recenter) {
        d.reference = {YawOnly(head), centre};
        d.have_reference = true;
        d.seen_recenter = recenter;
        LOG_INFO(Render_Vulkan, "VR: view recentred");
    }

    // Eye offset from the head centre in head space, so IPD can be scaled on its own.
    const XrQuaternionf orientation = tuning.rotation ? head : d.reference.orientation;
    const XrVector3f position = tuning.position ? centre : d.reference.position;
    for (size_t eye = 0; eye < views.size(); ++eye) {
        const auto& previous = d.last_eye_pose[eye];
        const XrVector3f eye_local = valid_position
            ? Scale(QRot(QConj(head), Sub(views[eye].pose.position, centre)), tuning.ipd_scale)
            : QRot(QConj(previous.orientation), Sub(previous.position, centre));
        d.last_eye_pose[eye] = {orientation, Add(position, QRot(orientation, eye_local))};
    }
    return true;
}

void VrPresenter::Impl::LatchNext() {
    auto& d = *this;
    const auto tuning = VideoCommon::VR::vr_tuning.Get();
    Frustums located{};
    if (!d.null_runtime && !d.LocateEyes(tuning, located)) {
        return;
    }
    // The next frame to start must show the other eye than the frame being drawn now.
    const uint64_t drawing = VideoCommon::VR::camera_override.ActiveSerial();
    const auto& drawing_latch = d.latches[drawing % d.latches.size()];
    const int eye = drawing != 0 && drawing_latch.serial == drawing ? (drawing_latch.eye ^ 1)
                                                                    : d.next_eye;
    d.next_eye = eye ^ 1;
    XrPosef pose = d.last_eye_pose[eye];
    const bool live = VideoCommon::VR::geometry_probe.Snapshot().continuous;
    std::scoped_lock sample{VideoCommon::VR::headset_sample_mutex};
    d.located_frustums = located;
    VideoCommon::VR::geometry_probe.SetHeadsetFrustums(located);
    if (live) {
        pose.position = Scale(Add(pose.position, d.last_eye_pose[eye ^ 1].position), 0.5f);
        std::array<VideoCommon::VR::GeometryEyePose, 2> poses{};
        for (size_t e = 0; e < 2; ++e) {
            const auto& p = d.last_eye_pose[e];
            poses[e] = {{p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w},
                        {p.position.x, p.position.y, p.position.z}};
        }
        VideoCommon::VR::geometry_probe.SetHeadsetPoses(poses);
    }

    // The camera moves by the eye pose relative to the recentred seat, in the mounted camera's
    // space: OpenXR view space and the game's camera space are both X right, Y up, Z back.
    const XrQuaternionf inverse = QConj(d.reference.orientation);
    const XrQuaternionf relative_q = QMul(inverse, pose.orientation);
    const XrVector3f relative_t =
        Scale(QRot(inverse, Sub(pose.position, d.reference.position)), tuning.units_per_meter);

    VideoCommon::VR::CameraOffset offset = tuning.mount;
    offset.has_head = true;
    offset.head = PoseMatrix(relative_q, relative_t);

    const uint64_t serial = d.next_serial++;
    d.latches[serial % d.latches.size()] = Latch{serial, eye, pose};
    VideoCommon::VR::camera_override.Set(true, offset, serial);
}

void VrPresenter::Impl::AdvanceFrame() {
    PollEvents();
    if (session == XR_NULL_HANDLE || !running) {
        return;
    }
    LatchNext();
}

void VrPresenter::Impl::PollEvents() {
    if (session == XR_NULL_HANDLE) {
        return;
    }
    auto& d = *this;

    // Keep the session responsive; the headset can end it at any time.
    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    while (d.PollEvent(d.instance, &event) == XR_SUCCESS) {
        if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            const auto* changed = reinterpret_cast<const XrEventDataSessionStateChanged*>(&event);
            LOG_INFO(Render_Vulkan, "VR: session state {}", static_cast<int>(changed->state));
            if (changed->state == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
                begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                d.BeginSession(d.session, &begin);
                d.running = true;
                d.have_reference = false;
            } else if (changed->state == XR_SESSION_STATE_STOPPING) {
                d.EndSession(d.session);
                d.running = false;
                std::scoped_lock sample{VideoCommon::VR::headset_sample_mutex};
                VideoCommon::VR::camera_override.Set(false);
                VideoCommon::VR::geometry_probe.SetHeadsetFrustums({});
                stereo_present.ready = false;
            } else if (changed->state == XR_SESSION_STATE_LOSS_PENDING ||
                       changed->state == XR_SESSION_STATE_EXITING) {
                d.running = false;
                d.restart_session = true;
                std::scoped_lock sample{VideoCommon::VR::headset_sample_mutex};
                VideoCommon::VR::camera_override.Set(false);
                VideoCommon::VR::geometry_probe.SetHeadsetFrustums({});
                stereo_present.ready = false;
            }
        } else if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            // Holding the Oculus button recentres the runtime; follow it.
            VideoCommon::VR::vr_tuning.recenter.fetch_add(1);
        } else if (event.type == XR_TYPE_EVENT_DATA_DISPLAY_REFRESH_RATE_CHANGED_FB) {
            const auto* changed =
                reinterpret_cast<const XrEventDataDisplayRefreshRateChangedFB*>(&event);
            LOG_INFO(Render_Vulkan, "VR: display refresh rate changed from {} to {} Hz",
                     changed->fromDisplayRefreshRate, changed->toDisplayRefreshRate);
            VideoCommon::VR::xr_refresh.current.store(changed->toDisplayRefreshRate);
        }
        event = {XR_TYPE_EVENT_DATA_BUFFER};
    }
    d.ApplyRefreshRequest();
}

void VrPresenter::Impl::ReadRefreshRates() {
    auto& refresh = VideoCommon::VR::xr_refresh;
    const bool supported = EnumerateRefreshRates != nullptr && GetRefreshRate != nullptr &&
                           RequestRefreshRate != nullptr && session != XR_NULL_HANDLE;
    refresh.supported.store(supported);
    refresh.offered_count.store(0);
    if (!supported) {
        LOG_INFO(Render_Vulkan, "VR: the runtime does not offer display refresh rates");
        return;
    }
    uint32_t count = 0;
    std::vector<float> rates;
    if (XR_SUCCEEDED(EnumerateRefreshRates(session, 0, &count, nullptr)) && count != 0) {
        rates.resize(count);
        if (XR_FAILED(EnumerateRefreshRates(session, count, &count, rates.data()))) {
            count = 0;
        }
        rates.resize(count);
    }
    std::string joined;
    const size_t kept = std::min<size_t>(rates.size(), VideoCommon::VR::XrRefresh::MAX_RATES);
    for (size_t i = 0; i < kept; ++i) {
        refresh.offered[i].store(rates[i]);
        joined += fmt::format(" {:g}", rates[i]);
    }
    refresh.offered_count.store(static_cast<int>(kept));
    float current = 0;
    if (XR_SUCCEEDED(GetRefreshRate(session, &current))) {
        refresh.current.store(current);
    }
    LOG_INFO(Render_Vulkan, "VR: display refresh rate {:g} Hz; the headset offers{}", current,
             joined.empty() ? " none" : joined);
}

void VrPresenter::Impl::ApplyRefreshRequest() {
    auto& refresh = VideoCommon::VR::xr_refresh;
    if (refresh.request.load(std::memory_order_relaxed) <= 0) {
        return;
    }
    const float wanted = refresh.request.exchange(0);
    if (wanted <= 0 || RequestRefreshRate == nullptr || session == XR_NULL_HANDLE) {
        return;
    }
    const XrResult result = RequestRefreshRate(session, wanted);
    refresh.requested.store(wanted);
    refresh.result.store(static_cast<int>(result));
    float current = 0;
    if (GetRefreshRate != nullptr && XR_SUCCEEDED(GetRefreshRate(session, &current))) {
        refresh.current.store(current);
    }
    LOG_INFO(Render_Vulkan, "VR: display refresh rate {:g} Hz requested: result {}, now {:g} Hz",
             wanted, static_cast<int>(result), current);
}

void VrPresenter::Impl::FitContent(Eye& eye) const {
    // Fit the game's aspect inside the eye image instead of stretching it.
    const float game_aspect = static_cast<float>(source_extent.width) /
                              static_cast<float>(std::max(source_extent.height, 1u));
    eye.content_extent.width = static_cast<uint32_t>(eye.width);
    eye.content_extent.height = static_cast<uint32_t>(eye.height);
    if (eye.content_extent.width / static_cast<float>(eye.content_extent.height) > game_aspect) {
        eye.content_extent.width =
            static_cast<uint32_t>(static_cast<float>(eye.content_extent.height) * game_aspect);
    } else {
        eye.content_extent.height =
            static_cast<uint32_t>(static_cast<float>(eye.content_extent.width) / game_aspect);
    }
    eye.content_offset.x = static_cast<int32_t>((eye.width - eye.content_extent.width) / 2);
    eye.content_offset.y = static_cast<int32_t>((eye.height - eye.content_extent.height) / 2);
}

bool VrPresenter::Impl::CreateDetached() {
    auto& d = *this;
    try {
        d.xr_queue = d.device->GetAuxGraphicsQueue();
        d.xr_pool = d.device->GetLogical().CreateCommandPool({
            .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .pNext = nullptr,
            .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
            .queueFamilyIndex = d.device->GetGraphicsFamily(),
        });
        d.xr_cmds = d.xr_pool.Allocate(1);
        d.xr_fence = d.device->GetLogical().CreateFence({
            .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
        });
        const VkExtent2D extent{static_cast<uint32_t>(d.eyes[0].width),
                                static_cast<uint32_t>(d.eyes[0].height)};
        for (Slot& slot : d.slots) {
            slot = Slot{};
            for (vk::Image& image : slot.image) {
                image = d.allocator->CreateImage(EyeImageInfo(extent));
            }
        }
    } catch (const vk::Exception& exception) {
        LOG_ERROR(Render_Vulkan, "VR: detached hand-over: {}", exception.what());
        d.DestroyDetached();
        return false;
    }
    d.writing_slot = -1;
    d.withdraw = false;
    return true;
}

void VrPresenter::Impl::DestroyDetached() {
    auto& d = *this;
    std::scoped_lock link{d.link_mutex};
    for (Slot& slot : d.slots) {
        slot = Slot{};
    }
    d.writing_slot = -1;
    d.xr_cmds = vk::CommandBuffers{};
    d.xr_pool = vk::CommandPool{};
    d.xr_fence = vk::Fence{};
    for (size_t e = 0; e < d.null_images.size(); ++e) {
        if (!d.null_images[e].empty()) {
            d.null_images[e].clear();
            d.eyes[e].images.clear();
        }
    }
}

bool VrPresenter::Impl::SlotFinished(const Slot& slot) const {
    if (slot.semaphore == VK_NULL_HANDLE) {
        return true;
    }
    uint64_t value = 0;
    return device->GetDispatchLoader().vkGetSemaphoreCounterValue(
               *device->GetLogical(), slot.semaphore, &value) == VK_SUCCESS &&
           value >= slot.value;
}

bool VrPresenter::Impl::CopySlot(const Slot& slot, const std::array<VkImage, 2>& target,
                                 size_t count) {
    auto& d = *this;
    const VkCommandBuffer handle = d.xr_cmds[0];
    const vk::CommandBuffer cmd{handle, d.device->GetDispatchLoader()};
    if (cmd.TryBegin({
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .pNext = nullptr,
            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
            .pInheritanceInfo = nullptr,
        }) != VK_SUCCESS) {
        return false;
    }
    // A pair fills each eye's image; a flat picture is in the content rectangle of the left.
    const VkRect2D rect =
        slot.pair ? VkRect2D{{0, 0},
                             {static_cast<uint32_t>(d.eyes[0].width),
                              static_cast<uint32_t>(d.eyes[0].height)}}
                  : VkRect2D{d.eyes[0].content_offset, d.eyes[0].content_extent};
    const VkImageSubresourceLayers layers{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    for (size_t e = 0; e < count; ++e) {
        // The presenting thread left the slot's image as it leaves the runtime's.
        VkImageMemoryBarrier source{
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = 0,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = *slot.image[e],
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
        };
        VkImageMemoryBarrier destination = source;
        destination.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        destination.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        destination.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        destination.image = target[e];
        cmd.PipelineBarrier(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                            source);
        cmd.PipelineBarrier(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                            destination);
        const VkImageCopy copy{
            .srcSubresource = layers,
            .srcOffset = {rect.offset.x, rect.offset.y, 0},
            .dstSubresource = layers,
            .dstOffset = {rect.offset.x, rect.offset.y, 0},
            .extent = {rect.extent.width, rect.extent.height, 1},
        };
        cmd.CopyImage(*slot.image[e], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target[e],
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, copy);
        source.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        source.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        source.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        source.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        // The runtime takes its images back in the layout it handed them out in.
        destination.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        destination.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        destination.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        destination.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        cmd.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, source);
        cmd.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, destination);
    }
    if (cmd.TryEnd() != VK_SUCCESS || d.xr_fence.TryReset() != VK_SUCCESS) {
        return false;
    }
    std::scoped_lock completion{d.completion_mutex};
    if (!slot.semaphore && slot.value != 0 && !d.null_runtime) {
        return false;
    }
    const bool wait_source = slot.semaphore != VK_NULL_HANDLE;
    const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    const VkTimelineSemaphoreSubmitInfo timeline{
        .sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO,
        .pNext = nullptr,
        .waitSemaphoreValueCount = 1,
        .pWaitSemaphoreValues = &slot.value,
        .signalSemaphoreValueCount = 0,
        .pSignalSemaphoreValues = nullptr,
    };
    const VkSubmitInfo submit{
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .pNext = wait_source ? &timeline : nullptr,
        .waitSemaphoreCount = wait_source ? 1u : 0u,
        .pWaitSemaphores = wait_source ? &slot.semaphore : nullptr,
        .pWaitDstStageMask = wait_source ? &wait_stage : nullptr,
        .commandBufferCount = 1,
        .pCommandBuffers = &handle,
        .signalSemaphoreCount = 0,
        .pSignalSemaphores = nullptr,
    };
    if (d.xr_queue.Submit(submit, *d.xr_fence) != VK_SUCCESS) {
        return false;
    }
    // Only this copy is ever on the queue. It is waited for so that the command buffer can be
    // used again; the runtime would wait for it in xrEndFrame anyway.
    const VkResult wait = d.xr_fence.Wait(2'000'000'000);
    if (wait != VK_SUCCESS) {
        LOG_ERROR(Render_Vulkan, "VR: the hand-over copy did not finish ({}, slot semaphore {}, pending {}/copying {}/free {}); hand-over stopped",
                  static_cast<int>(wait), slot.semaphore != VK_NULL_HANDLE,
                  std::count_if(d.slots.begin(), d.slots.end(), [](const Slot& s) { return s.state == Slot::State::Pending; }),
                  std::count_if(d.slots.begin(), d.slots.end(), [](const Slot& s) { return s.state == Slot::State::Copying; }),
                  std::count_if(d.slots.begin(), d.slots.end(), [](const Slot& s) { return s.state == Slot::State::Free; }));
        d.handover_broken = true;
        return false;
    }
    return true;
}

void VrPresenter::Impl::DumpHandover(const std::array<VkImage, 2>& target, size_t count,
                                     bool pair) {
    auto& d = *this;
    const VkExtent2D extent{static_cast<uint32_t>(d.eyes[0].width),
                            static_cast<uint32_t>(d.eyes[0].height)};
    const VkDeviceSize size = VkDeviceSize{extent.width} * extent.height * 4;
    const std::string dump_dir = VideoCommon::VR::DumpDir();
    const uint64_t index = d.dump_index++;
    for (size_t e = 0; e < count; ++e) {
        try {
            const VkBufferCreateInfo ci{
                .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                .size = size,
                .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            };
            vk::Buffer buffer = d.allocator->CreateBuffer(ci, MemoryUsage::Download);
            const VkCommandBuffer handle = d.xr_cmds[0];
            const vk::CommandBuffer cmd{handle, d.device->GetDispatchLoader()};
            cmd.Begin({
                .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                .pNext = nullptr,
                .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
                .pInheritanceInfo = nullptr,
            });
            VkImageMemoryBarrier barrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = target[e],
                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
            };
            cmd.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                0, barrier);
            VkBufferImageCopy copy{};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            copy.imageExtent = {extent.width, extent.height, 1};
            cmd.CopyImageToBuffer(target[e], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, *buffer,
                                  vk::Span(&copy, 1));
            std::swap(barrier.srcAccessMask, barrier.dstAccessMask);
            std::swap(barrier.oldLayout, barrier.newLayout);
            cmd.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                0, barrier);
            cmd.End();
            d.xr_fence.Reset();
            const VkSubmitInfo submit{
                .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                .pNext = nullptr,
                .waitSemaphoreCount = 0,
                .pWaitSemaphores = nullptr,
                .pWaitDstStageMask = nullptr,
                .commandBufferCount = 1,
                .pCommandBuffers = &handle,
                .signalSemaphoreCount = 0,
                .pSignalSemaphores = nullptr,
            };
            if (d.xr_queue.Submit(submit, *d.xr_fence) != VK_SUCCESS ||
                d.xr_fence.Wait(2'000'000'000) != VK_SUCCESS) {
                d.handover_broken = true;
                return;
            }
            buffer.Invalidate();
            const std::string stem =
                fmt::format("{}/handover_{:03}_eye{}", dump_dir, index, e);
            {
                std::ofstream raw(stem + ".rgba", std::ios::binary);
                const auto bytes = buffer.Mapped();
                raw.write(reinterpret_cast<const char*>(bytes.data()),
                          static_cast<std::streamsize>(std::min<size_t>(bytes.size(), size)));
            }
            std::ofstream meta(stem + ".txt");
            meta << fmt::format("width {} height {} pair {} content {} {} {} {}\n", extent.width,
                                extent.height, pair ? 1 : 0, d.eyes[0].content_offset.x,
                                d.eyes[0].content_offset.y, d.eyes[0].content_extent.width,
                                d.eyes[0].content_extent.height);
            LOG_INFO(Render_Vulkan, "VR: handed-over picture written to {}.rgba", stem);
        } catch (const vk::Exception& exception) {
            LOG_ERROR(Render_Vulkan, "VR: hand-over dump: {}", exception.what());
            return;
        }
    }
}

void VrPresenter::Impl::PublishFinished() {
    auto& d = *this;
    auto& timing = VideoCommon::VR::xr_timing;
    using Timing = VideoCommon::VR::XrTiming;
    Slot* chosen = nullptr;
    {
        std::scoped_lock link{d.link_mutex};
        if (std::exchange(d.withdraw, false)) {
            d.shown.valid = false;
        }
        if (d.handover_broken) {
            return;
        }
        // The newest finished picture; finished older ones are skipped, and so is one that
        // finishes after a newer picture was shown.
        for (Slot& slot : d.slots) {
            if (slot.state != Slot::State::Pending) {
                continue;
            }
            if (!d.SlotFinished(slot)) {
                continue;
            }
            if (slot.order < d.published_order) {
                slot.state = Slot::State::Free;
                timing.handover_superseded.fetch_add(1, std::memory_order_relaxed);
            } else {
                if (chosen != nullptr) {
                    Slot& older = slot.order < chosen->order ? slot : *chosen;
                    older.state = Slot::State::Free;
                    timing.handover_superseded.fetch_add(1, std::memory_order_relaxed);
                }
                if (chosen == nullptr || slot.order > chosen->order) {
                    chosen = &slot;
                }
            }
        }
        if (chosen == nullptr) {
            return;
        }
        d.published_order = chosen->order;
        chosen->state = Slot::State::Copying;
    }
    // (Only this thread touches a slot that is being copied.)
    const auto begin = std::chrono::steady_clock::now();
    const size_t count = chosen->pair ? 2 : 1;
    std::array<VkImage, 2> target{};
    size_t acquired_count = 0;
    bool ok = true;
    for (size_t e = 0; e < count && ok; ++e) {
        uint32_t index = 0;
        if (d.null_runtime) {
            index = d.null_index[e];
            d.null_index[e] = (index + 1) % static_cast<uint32_t>(d.eyes[e].images.size());
        } else {
            XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            ok = XR_SUCCEEDED(d.AcquireSwapchainImage(d.eyes[e].swapchain, &acquire, &index));
            if (!ok) {
                break;
            }
            ++acquired_count;
            XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            wait.timeout = XR_INFINITE_DURATION;
            ok = d.WaitSwapchainImage(d.eyes[e].swapchain, &wait) == XR_SUCCESS;
        }
        target[e] = d.eyes[e].images[index].image;
    }
    std::uint64_t copy_us = 0;
    if (ok) {
        const auto copy_begin = std::chrono::steady_clock::now();
        ok = d.CopySlot(*chosen, target, count);
        copy_us = Timing::Since(copy_begin);
    }
    if (ok && VideoCommon::VR::handover_dump_request.exchange(0) != 0) {
        d.DumpHandover(target, count, chosen->pair);
    }
    bool released = true;
    for (size_t e = 0; e < acquired_count; ++e) {
        XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        released &= XR_SUCCEEDED(d.ReleaseSwapchainImage(d.eyes[e].swapchain, &release));
    }
    d.shown.valid = ok && released;
    d.shown.pair = chosen->pair;
    if (d.shown.valid) {
        ++d.shown.serial;
        for (size_t e = 0; e < 2; ++e) {
            d.shown.pose[e] = chosen->pose[e];
            d.shown.fov[e] = chosen->fov[e];
        }
    }
    const std::uint64_t age = Timing::Since(chosen->released);
    {
        std::scoped_lock link{d.link_mutex};
        chosen->state = Slot::State::Free;
    }
    const std::uint64_t spent = Timing::Since(begin);
    timing.handovers.fetch_add(1, std::memory_order_relaxed);
    timing.handover_us.fetch_add(spent, std::memory_order_relaxed);
    Timing::Max(timing.handover_max_us, spent);
    timing.handover_copy_us.fetch_add(copy_us, std::memory_order_relaxed);
    Timing::Max(timing.handover_copy_max_us, copy_us);
    timing.handover_age_us.fetch_add(age, std::memory_order_relaxed);
    Timing::Max(timing.handover_age_max_us, age);
}

void VrPresenter::Impl::NoteFrame(bool ended, bool show, int end_result) {
    auto& d = *this;
    if (ended && show) {
        if (!d.shown.pair) {
            VideoCommon::VR::vr_tuning.panels.fetch_add(1);
        } else if (d.shown.serial != d.shown_submitted) {
            // A pair the headset had not been given before.
            ++d.pairs_shown;
            VideoCommon::VR::geometry_probe.live_submitted.fetch_add(1);
        }
        d.shown_submitted = d.shown.serial;
    }
    ++d.xr_frames;
    VideoCommon::VR::vr_tuning.pairs.fetch_add(1);
    if (d.xr_frames == 1 || d.xr_frames % 600 == 0 || !ended) {
        LOG_INFO(Render_Vulkan,
                 "VR: {} headset frames submitted, {} of them new eye pairs (last xrEndFrame "
                 "{}, showing {}, display period {:.2f} ms)",
                 d.xr_frames, d.pairs_shown, end_result,
                 !show ? "nothing" : d.shown.pair ? "a pair" : "a panel",
                 static_cast<double>(d.display_period) / 1e6);
    }
}

void VrPresenter::Impl::FrameLoop(std::stop_token stop) {
    Common::SetCurrentThreadName("VrFrames");
    auto& d = *this;
    auto& timing = VideoCommon::VR::xr_timing;
    using Timing = VideoCommon::VR::XrTiming;
    if (d.null_runtime) {
        // No runtime: finished pictures are handed over at a Quest 2's default rate.
        constexpr std::chrono::microseconds period{13889};
        d.display_period = std::chrono::duration_cast<std::chrono::nanoseconds>(period).count();
        auto next = std::chrono::steady_clock::now();
        while (!stop.stop_requested()) {
            next += period;
            std::this_thread::sleep_until(next);
            d.PublishFinished();
            timing.frames.fetch_add(1, std::memory_order_relaxed);
            d.NoteFrame(true, d.shown.valid, 0);
        }
        return;
    }
    while (!stop.stop_requested()) {
        d.PollEvents();
        if (!d.running) {
            std::this_thread::sleep_for(std::chrono::milliseconds{20});
            continue;
        }
        XrFrameState frame{XR_TYPE_FRAME_STATE};
        const auto wait_begin = std::chrono::steady_clock::now();
        if (XR_FAILED(d.WaitFrame(d.session, nullptr, &frame))) {
            std::this_thread::sleep_for(std::chrono::milliseconds{5});
            continue;
        }
        timing.wait_frame_us.fetch_add(Timing::Since(wait_begin), std::memory_order_relaxed);
        {
            const auto lock_begin = std::chrono::steady_clock::now();
            const std::unique_lock<std::mutex> queue = d.LockQueue();
            const auto locked = std::chrono::steady_clock::now();
            timing.begin_lock_us.fetch_add(Timing::Between(lock_begin, locked),
                                           std::memory_order_relaxed);
            const XrResult begun = d.BeginFrame(d.session, nullptr);
            timing.begin_us.fetch_add(Timing::Since(locked), std::memory_order_relaxed);
            if (XR_FAILED(begun)) {
                continue;
            }
        }
        d.last_display_time = frame.predictedDisplayTime;
        d.display_period = frame.predictedDisplayPeriod;
        // The head as of this frame, for the game frame that starts next. Without live pairs
        // the camera is left alone (the picture is a panel), but the lenses' frustums are still
        // published: live pairs wait for them.
        if (VideoCommon::VR::geometry_probe.Snapshot().continuous) {
            d.LatchNext();
        } else {
            Frustums located{};
            if (d.null_runtime || d.LocateEyes(VideoCommon::VR::vr_tuning.Get(), located)) {
                std::scoped_lock sample{VideoCommon::VR::headset_sample_mutex};
                d.located_frustums = located;
                VideoCommon::VR::geometry_probe.SetHeadsetFrustums(located);
            }
        }
        if (d.detached) {
            d.PublishFinished();
        }

        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
        end.displayTime = frame.predictedDisplayTime;
        end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        std::array<XrCompositionLayerProjectionView, 2> layer_views{};
        XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        XrCompositionLayerQuad panel{XR_TYPE_COMPOSITION_LAYER_QUAD};
        const XrCompositionLayerBaseHeader* layers[1]{};
        // Detached, only this thread writes what is shown.
        std::unique_lock<std::mutex> link;
        if (!d.detached) {
            link = std::unique_lock<std::mutex>{d.link_mutex};
        }
        const bool show = frame.shouldRender != XR_FALSE && d.shown.valid;
        if (show && d.shown.pair) {
            for (size_t e = 0; e < 2; ++e) {
                layer_views[e].type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
                // The pose and frustum the pair was rendered with: the compositor reprojects it
                // to where the eye is at each of the frames it is shown for.
                layer_views[e].pose = d.shown.pose[e];
                layer_views[e].fov = d.shown.fov[e];
                layer_views[e].subImage.swapchain = d.eyes[e].swapchain;
                layer_views[e].subImage.imageRect.extent = {d.eyes[e].width, d.eyes[e].height};
            }
            projection.space = d.space;
            projection.viewCount = 2;
            projection.views = layer_views.data();
            layers[0] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection);
        } else if (show) {
            // A flat picture (menus, loading): a panel that stays in front of the head.
            const XrVector3f centre =
                Scale(Add(d.last_eye_pose[0].position, d.last_eye_pose[1].position), .5f);
            panel.space = d.space;
            panel.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
            panel.subImage.swapchain = d.eyes[0].swapchain;
            panel.subImage.imageRect.offset = {d.eyes[0].content_offset.x,
                                               d.eyes[0].content_offset.y};
            panel.subImage.imageRect.extent = {
                static_cast<int32_t>(d.eyes[0].content_extent.width),
                static_cast<int32_t>(d.eyes[0].content_extent.height)};
            panel.pose.orientation = d.last_eye_pose[0].orientation;
            panel.pose.position = Add(
                centre, QRot(panel.pose.orientation,
                             {0, 0, -VideoCommon::VR::vr_tuning.panel_distance.load()}));
            panel.size = {2 * VideoCommon::VR::UiPanelHalfWidth,
                          2 * VideoCommon::VR::UiPanelHalfHeight};
            layers[0] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&panel);
        }
        if (show) {
            end.layerCount = 1;
            end.layers = layers;
        }
        XrResult end_result{};
        {
            const auto lock_begin = std::chrono::steady_clock::now();
            const std::unique_lock<std::mutex> queue = d.LockQueue();
            const auto locked = std::chrono::steady_clock::now();
            timing.end_lock_us.fetch_add(Timing::Between(lock_begin, locked),
                                         std::memory_order_relaxed);
            end_result = d.EndFrame(d.session, &end);
            const std::uint64_t spent = Timing::Since(locked);
            timing.end_us.fetch_add(spent, std::memory_order_relaxed);
            Timing::Max(timing.end_max_us, spent);
            timing.frames.fetch_add(1, std::memory_order_relaxed);
        }
        d.NoteFrame(XR_SUCCEEDED(end_result), show, static_cast<int>(end_result));
    }
}

void VrPresenter::Impl::BlitInto(int eye, VkImage image, VkExtent2D extent, bool fill) {
    auto& d = *this;
    auto& target = d.eyes[eye];
    uint32_t image_index = 0;
    XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (XR_FAILED(d.AcquireSwapchainImage(target.swapchain, &acquire, &image_index))) {
        return;
    }
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout = XR_INFINITE_DURATION;
    if (XR_FAILED(d.WaitSwapchainImage(target.swapchain, &wait))) {
        return;
    }
    const VkImage destination = target.images[image_index].image;

    // The destination is a runtime image we do not own: only transition and blit it here.
    d.scheduler->RequestOutsideRenderPassOperationContext();
    const VkOffset2D dst_offset = fill ? VkOffset2D{0, 0} : target.content_offset;
    const VkExtent2D dst_extent = fill ? VkExtent2D{static_cast<uint32_t>(target.width),
                                                    static_cast<uint32_t>(target.height)}
                                       : target.content_extent;
    d.scheduler->Record([image, extent, destination, dst_offset,
                         dst_extent](vk::CommandBuffer cmdbuf) {
        VkImageMemoryBarrier to_dst{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_dst.srcAccessMask = 0;
        to_dst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_dst.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_dst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_dst.image = destination;
        to_dst.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                               0, {}, {}, vk::Span(&to_dst, 1));

        VkImageMemoryBarrier from_src{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        from_src.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        from_src.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        from_src.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        from_src.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        from_src.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        from_src.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        from_src.image = image;
        from_src.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                               0, {}, {}, vk::Span(&from_src, 1));

        const VkImageBlit blit{
            .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .srcOffsets = {{0, 0, 0},
                           {static_cast<int32_t>(extent.width), static_cast<int32_t>(extent.height), 1}},
            .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .dstOffsets = {{dst_offset.x, dst_offset.y, 0},
                           {dst_offset.x + static_cast<int32_t>(dst_extent.width),
                            dst_offset.y + static_cast<int32_t>(dst_extent.height), 1}},
        };
        cmdbuf.BlitImage(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, destination,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, vk::Span(&blit, 1), VK_FILTER_LINEAR);

        // Restore the layout the desktop path expects for the source.
        VkImageMemoryBarrier back = from_src;
        back.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        back.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        back.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        back.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                               0, {}, {}, vk::Span(&back, 1));

        VkImageMemoryBarrier to_colour = to_dst;
        to_colour.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_colour.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        to_colour.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_colour.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                               VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, {}, {},
                               vk::Span(&to_colour, 1));
    });
    // The runtime image must be fully written before it is released.
    d.scheduler->Finish();

    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    d.ReleaseSwapchainImage(target.swapchain, &release);
}

void VrPresenter::Impl::Dump(VkImage image, VkExtent2D extent, const char* kind, uint64_t serial,
                             int eye, const XrPosef& pose, const XrFovf& fov) {
    auto& d = *this;
    if (d.allocator == nullptr) {
        return;
    }
    const VkDeviceSize size = VkDeviceSize{extent.width} * extent.height * 4;
    const VkBufferCreateInfo ci{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size,
        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    vk::Buffer buffer = d.allocator->CreateBuffer(ci, MemoryUsage::Download);
    const VkBuffer target = *buffer;
    d.scheduler->RequestOutsideRenderPassOperationContext();
    d.scheduler->Record([image, extent, target](vk::CommandBuffer cmdbuf) {
        VkImageMemoryBarrier to_src{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        to_src.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        to_src.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        to_src.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        to_src.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        to_src.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_src.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_src.image = image;
        to_src.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                               0, {}, {}, vk::Span(&to_src, 1));
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {extent.width, extent.height, 1};
        cmdbuf.CopyImageToBuffer(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target,
                                 vk::Span(&copy, 1));
        VkImageMemoryBarrier back = to_src;
        back.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        back.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        back.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        back.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                               0, {}, {}, vk::Span(&back, 1));
    });
    d.scheduler->Finish();
    buffer.Invalidate();

    const std::string stem = fmt::format("{}/{:03}_{}_eye{}_s{}", VideoCommon::VR::DumpDir(),
                                         d.dump_index++, kind, eye, serial);
    {
        std::ofstream raw(stem + ".rgba", std::ios::binary);
        const auto bytes = buffer.Mapped();
        raw.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(std::min<size_t>(bytes.size(), size)));
    }
    std::ofstream meta(stem + ".txt");
    meta << fmt::format("width {} height {} format {}\nkind {} eye {} serial {}\n"
                        "pos {} {} {}\nquat {} {} {} {}\nfov {} {} {} {}\n"
                        "ref_pos {} {} {}\nref_quat {} {} {} {}\n",
                        extent.width, extent.height, static_cast<int>(d.format), kind, eye,
                        serial, pose.position.x, pose.position.y, pose.position.z,
                        pose.orientation.x, pose.orientation.y, pose.orientation.z,
                        pose.orientation.w, fov.angleLeft, fov.angleRight, fov.angleUp,
                        fov.angleDown, d.reference.position.x, d.reference.position.y,
                        d.reference.position.z, d.reference.orientation.x,
                        d.reference.orientation.y, d.reference.orientation.z,
                        d.reference.orientation.w);
}
#endif

bool VrPresenter::EnsureStartedExternal(const Device& device, Scheduler& scheduler,
                                        std::mutex& queue_mutex, VkExtent2D source_extent) {
#ifdef EGLANTINE_HAS_OPENXR
    impl->external = true;
    impl->queue_mutex = &queue_mutex;
    if (!EnsureStarted(device, scheduler, VK_FORMAT_R8G8B8A8_SRGB, source_extent)) {
        return false;
    }
    if (!impl->frame_thread.joinable()) {
        impl->frame_thread =
            std::jthread{[state = impl.get()](std::stop_token stop) { state->FrameLoop(stop); }};
        LOG_INFO(Render_Vulkan, "VR: frames are submitted by a thread of the presenter");
    }
    return true;
#else
    (void)device;
    (void)scheduler;
    (void)queue_mutex;
    (void)source_extent;
    return false;
#endif
}

bool VrPresenter::AcquireExternal(bool pair, ExternalImages& out) {
#ifdef EGLANTINE_HAS_OPENXR
    auto& d = *impl;
    if (!active || !d.running || (d.session == XR_NULL_HANDLE && !d.null_runtime) ||
        d.restart_session) {
        return false;
    }
    if (d.detached) {
        // A slot of the presenter's own: the runtime is not called from this thread.
        std::scoped_lock link{d.link_mutex};
        Impl::Slot* chosen = nullptr;
        for (Impl::Slot& slot : d.slots) {
            if (slot.state == Impl::Slot::State::Free) {
                chosen = &slot;
                break;
            }
        }
        if (chosen == nullptr) {
            // The oldest finished picture that was not shown yet makes room. One the GPU has
            // not finished is left alone, or with the GPU far behind none would ever be shown.
            for (Impl::Slot& slot : d.slots) {
                if (slot.state == Impl::Slot::State::Pending && d.SlotFinished(slot) &&
                    (chosen == nullptr || slot.order < chosen->order)) {
                    chosen = &slot;
                }
            }
            if (chosen != nullptr) {
                VideoCommon::VR::xr_timing.handover_superseded.fetch_add(
                    1, std::memory_order_relaxed);
            }
        }
        if (chosen == nullptr || d.handover_broken) {
            VideoCommon::VR::xr_timing.handover_no_slot.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        chosen->state = Impl::Slot::State::Writing;
        d.writing_slot = static_cast<int>(chosen - d.slots.data());
        out.image = {*chosen->image[0], *chosen->image[1]};
        out.extent = {static_cast<uint32_t>(d.eyes[0].width),
                      static_cast<uint32_t>(d.eyes[0].height)};
        out.content = {d.eyes[0].content_offset, d.eyes[0].content_extent};
        return true;
    }
    const size_t count = pair ? 2 : 1;
    bool ok = true;
    for (size_t e = 0; e < count && ok; ++e) {
        uint32_t index = 0;
        auto& timing = VideoCommon::VR::xr_timing;
        using Timing = VideoCommon::VR::XrTiming;
        {
            const auto lock_begin = std::chrono::steady_clock::now();
            std::scoped_lock link{d.link_mutex};
            std::scoped_lock queue{*d.queue_mutex};
            const auto locked = std::chrono::steady_clock::now();
            timing.acquire_lock_us.fetch_add(Timing::Between(lock_begin, locked),
                                             std::memory_order_relaxed);
            XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            ok = XR_SUCCEEDED(d.AcquireSwapchainImage(d.eyes[e].swapchain, &acquire, &index));
            d.acquired[e] = ok;
            timing.acquire_us.fetch_add(Timing::Since(locked), std::memory_order_relaxed);
            timing.acquires.fetch_add(1, std::memory_order_relaxed);
        }
        if (ok) {
            const auto wait_begin = std::chrono::steady_clock::now();
            XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            wait.timeout = XR_INFINITE_DURATION;
            ok = d.WaitSwapchainImage(d.eyes[e].swapchain, &wait) == XR_SUCCESS;
            out.image[e] = d.eyes[e].images[index].image;
            const std::uint64_t spent = Timing::Since(wait_begin);
            timing.wait_image_us.fetch_add(spent, std::memory_order_relaxed);
            Timing::Max(timing.wait_image_max_us, spent);
        }
    }
    if (!ok) {
        // Nothing was written: what the headset was shown last is withdrawn with them.
        ReleaseExternal(pair, false, {}, {});
        return false;
    }
    out.extent = {static_cast<uint32_t>(d.eyes[0].width), static_cast<uint32_t>(d.eyes[0].height)};
    out.content = {d.eyes[0].content_offset, d.eyes[0].content_extent};
    return true;
#else
    (void)pair;
    (void)out;
    return false;
#endif
}

void VrPresenter::ForgetExternal() {
#ifdef EGLANTINE_HAS_OPENXR
    auto& d = *impl;
    std::scoped_lock link{d.link_mutex, d.completion_mutex};
    for (Impl::Slot& slot : d.slots) {
        if (slot.state == Impl::Slot::State::Pending) {
            slot.state = Impl::Slot::State::Free;
            slot.semaphore = VK_NULL_HANDLE;
        } else if (slot.state == Impl::Slot::State::Copying) {
            slot.semaphore = VK_NULL_HANDLE;
        }
    }
#endif
}

void VrPresenter::ReleaseExternal(bool pair, bool submitted,
                                  const std::array<VideoCommon::VR::GeometryEyePose, 2>& poses,
                                  const std::array<VideoCommon::VR::EyeFrustum, 2>& frustums,
                                  ExternalCompletion completion) {
#ifdef EGLANTINE_HAS_OPENXR
    auto& d = *impl;
    auto& timing = VideoCommon::VR::xr_timing;
    using Timing = VideoCommon::VR::XrTiming;
    if (d.detached) {
        std::scoped_lock link{d.link_mutex};
        if (d.writing_slot < 0) {
            return;
        }
        Impl::Slot& slot = d.slots[static_cast<size_t>(std::exchange(d.writing_slot, -1))];
        if (!submitted) {
            // Nothing was written: what the headset was shown last is withdrawn.
            slot.state = Impl::Slot::State::Free;
            d.withdraw = true;
            return;
        }
        slot.pair = pair;
        for (size_t e = 0; e < 2; ++e) {
            const auto& p = poses[e];
            const auto& t = frustums[e].tangent;
            slot.pose[e] = {{p.orientation[0], p.orientation[1], p.orientation[2], p.orientation[3]},
                            {p.position[0], p.position[1], p.position[2]}};
            slot.fov[e] = {std::atan(t[0]), std::atan(t[1]), std::atan(t[2]), std::atan(t[3])};
        }
        slot.semaphore = completion.semaphore;
        slot.value = completion.value;
        slot.order = ++d.slot_order;
        slot.released = std::chrono::steady_clock::now();
        slot.state = Impl::Slot::State::Pending;
        return;
    }
    auto lock_begin = std::chrono::steady_clock::now();
    std::scoped_lock link{d.link_mutex};
    bool released = true;
    for (size_t e = 0; e < 2; ++e) {
        if (!std::exchange(d.acquired[e], false) || d.session == XR_NULL_HANDLE) {
            continue;
        }
        std::scoped_lock queue{*d.queue_mutex};
        const auto locked = std::chrono::steady_clock::now();
        timing.release_lock_us.fetch_add(Timing::Between(lock_begin, locked),
                                         std::memory_order_relaxed);
        XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        released &= XR_SUCCEEDED(d.ReleaseSwapchainImage(d.eyes[e].swapchain, &release));
        const std::uint64_t spent = Timing::Since(locked);
        timing.release_us.fetch_add(spent, std::memory_order_relaxed);
        Timing::Max(timing.release_max_us, spent);
        timing.releases.fetch_add(1, std::memory_order_relaxed);
        lock_begin = std::chrono::steady_clock::now();
    }
    d.shown.valid = submitted && released;
    d.shown.pair = pair;
    if (!d.shown.valid) {
        return;
    }
    ++d.shown.serial;
    for (size_t e = 0; e < 2; ++e) {
        const auto& p = poses[e];
        const auto& t = frustums[e].tangent;
        d.shown.pose[e] = {{p.orientation[0], p.orientation[1], p.orientation[2], p.orientation[3]},
                           {p.position[0], p.position[1], p.position[2]}};
        d.shown.fov[e] = {std::atan(t[0]), std::atan(t[1]), std::atan(t[2]), std::atan(t[3])};
    }
#else
    (void)pair;
    (void)submitted;
    (void)poses;
    (void)frustums;
    (void)completion;
#endif
}

void VrPresenter::SubmitEye(VkImage image, VkFormat format, VkExtent2D extent) {
#ifdef EGLANTINE_HAS_OPENXR
    (void)format;
    if (!active) {
        return;
    }
    auto& d = *impl;
    auto& tuning = VideoCommon::VR::vr_tuning;
    if (!d.running) {
        // Session events are only polled here; without this the session never begins.
        d.AdvanceFrame();
        return;
    }

    // Which camera setting was this frame actually rendered with? Frames can be presented twice
    // or rendered ahead, so the eye is taken from the serial, never from a frame counter.
    const auto camera_frame = VideoCommon::VR::camera_override.PopFrame();
    const uint64_t serial = camera_frame.serial;
    const auto settings = tuning.Get();
    XrFovf fov{settings.fov[0] * kDegreesToRadians, settings.fov[1] * kDegreesToRadians,
                settings.fov[2] * kDegreesToRadians, settings.fov[3] * kDegreesToRadians};
    if (settings.game_fov && camera_frame.has_projection) {
        const auto angles = VideoCommon::VR::CameraFieldOfView(camera_frame.projection);
        fov = {angles[0], angles[1], angles[2], angles[3]};
    }
    // A captured same-frame pair is the only source of genuinely different eye images today; show
    // it with the frustum it was rendered with instead of duplicating the mono frame.
    // Hold it: one capture is a still pair, but it is a real per-eye render rather than a duplicate.
    d.submit_panel = false;
    if (stereo_present.ready) {
        if (stereo_present.serial != d.held_serial) {
            // Keep the eye poses from when the pair arrived, so the still stays fixed in the
            // world and the compositor reprojects it as the head moves.
            d.held_serial = stereo_present.serial;
            d.held_pose[0] = d.last_eye_pose[0];
            d.held_pose[1] = d.last_eye_pose[1];
            if (stereo_present.continuous) {
                for (size_t e = 0; e < 2; ++e) {
                    const auto& p = stereo_present.poses[e];
                    d.held_pose[e] = {{p.orientation[0], p.orientation[1], p.orientation[2],
                                       p.orientation[3]},
                                      {p.position[0], p.position[1], p.position[2]}};
                }
            }
        }
        const bool own_frustums = stereo_present.fov[0].valid && stereo_present.fov[1].valid;
        for (int e = 0; e < 2; ++e) {
            const auto& t = stereo_present.fov[e].tangent;
            d.BlitInto(e, stereo_present.image[e], stereo_present.extent, own_frustums);
            d.submitted_pose[e] = d.held_pose[e];
            d.submitted_fov[e] = own_frustums ? XrFovf{std::atan(t[0]), std::atan(t[1]),
                                                       std::atan(t[2]), std::atan(t[3])}
                                              : fov;
            d.fresh[e] = true;
        }
        d.submit_full = own_frustums;
        d.SubmitPair();
        d.AdvanceFrame();
        return;
    }
    if (image == VK_NULL_HANDLE) {
        // A headset-only submit has no canonical fallback if the pair was withdrawn meanwhile.
        d.AdvanceFrame();
        return;
    }
    d.submit_full = false;
    const bool live = VideoCommon::VR::geometry_probe.Snapshot().continuous;
    if (serial == 0 && !live) {
        // Nothing newly rendered with a VR camera: a repeated present, or a frame without the
        // 3D camera at all (menus, loading). Only the latter is shown, after a short wait.
        tuning.duplicates.fetch_add(1);
        if (++d.stalled_composites < 30) {
            d.AdvanceFrame();
            return;
        }
    }
    const auto& latch = d.latches[serial % d.latches.size()];
    if (live || serial == 0 || latch.serial != serial) {
        // Missing live pairs must not enter the legacy alternating-eye path. A single quad lets
        // the runtime project the flat image through each lens at the same depth/size as the UI.
        if (serial != 0 && latch.serial != serial) {
            tuning.stale.fetch_add(1);
        }
        tuning.mono.fetch_add(1);
        if (tuning.dump_frames.load() > 0) {
            tuning.dump_frames.fetch_sub(1);
            d.Dump(image, extent, "mono", serial, -1, d.last_eye_pose[0], fov);
        }
        d.BlitInto(0, image, extent);
        const auto centre = Scale(Add(d.last_eye_pose[0].position, d.last_eye_pose[1].position), .5f);
        d.panel_pose.orientation = d.last_eye_pose[0].orientation;
        d.panel_pose.position = Add(
            centre, QRot(d.panel_pose.orientation,
                         {0, 0, -VideoCommon::VR::vr_tuning.panel_distance.load()}));
        d.submit_panel = true;
        d.fresh[0] = d.fresh[1] = true;
        d.consumed_serial = serial;
        d.SubmitPair();
        d.AdvanceFrame();
        return;
    }
    d.stalled_composites = 0;
    d.consumed_serial = serial;

    const bool swap = tuning.Get().swap_eyes;
    const int eye = latch.eye ^ (swap ? 1 : 0);
    if (tuning.dump_frames.load() > 0) {
        tuning.dump_frames.fetch_sub(1);
        d.Dump(image, extent, "stereo", serial, eye, latch.pose, fov);
    }
    d.BlitInto(eye, image, extent);
    d.submitted_pose[eye] = latch.pose;
    d.submitted_fov[eye] = fov;
    d.fresh[eye] = true;
    if (d.fresh[0] && d.fresh[1]) {
        d.SubmitPair();
    }
    d.AdvanceFrame();
#else
    (void)image;
    (void)format;
    (void)extent;
#endif
}

#ifdef EGLANTINE_HAS_OPENXR
void VrPresenter::Impl::SubmitPair() {
    auto& d = *this;
    XrFrameState frame{XR_TYPE_FRAME_STATE};
    if (XR_FAILED(d.WaitFrame(d.session, nullptr, &frame))) {
        return;
    }
    if (XR_FAILED(d.BeginFrame(d.session, nullptr))) {
        return;
    }
    d.last_display_time = frame.predictedDisplayTime;
    d.display_period = frame.predictedDisplayPeriod;

    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
    end.displayTime = frame.predictedDisplayTime;
    end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    std::array<XrCompositionLayerProjectionView, 2> layer_views{};
    XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    XrCompositionLayerQuad panel{XR_TYPE_COMPOSITION_LAYER_QUAD};
    const XrCompositionLayerBaseHeader* layers[] = {
        reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection)};
    if (frame.shouldRender != XR_FALSE && d.submit_panel) {
        panel.space = d.space;
        panel.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        panel.subImage.swapchain = eyes[0].swapchain;
        panel.subImage.imageRect.offset = {eyes[0].content_offset.x, eyes[0].content_offset.y};
        panel.subImage.imageRect.extent = {static_cast<int32_t>(eyes[0].content_extent.width),
                                          static_cast<int32_t>(eyes[0].content_extent.height)};
        panel.pose = d.panel_pose;
        panel.size = {2 * VideoCommon::VR::UiPanelHalfWidth, 2 * VideoCommon::VR::UiPanelHalfHeight};
        layers[0] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&panel);
        end.layerCount = 1;
        end.layers = layers;
    } else if (frame.shouldRender != XR_FALSE) {
        for (size_t e = 0; e < 2; ++e) {
            layer_views[e].type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
            // The pose and field of view each image was rendered with, so the compositor can
            // reproject it to where the eye is now.
            layer_views[e].pose = d.submitted_pose[e];
            layer_views[e].fov = d.submitted_fov[e];
            layer_views[e].subImage.swapchain = eyes[e].swapchain;
            XrRect2Di rect{};
            if (submit_full) {
                rect.extent = {eyes[e].width, eyes[e].height};
            } else {
                rect.offset = {eyes[e].content_offset.x, eyes[e].content_offset.y};
                rect.extent.width = static_cast<int32_t>(eyes[e].content_extent.width);
                rect.extent.height = static_cast<int32_t>(eyes[e].content_extent.height);
            }
            layer_views[e].subImage.imageRect = rect;
            layer_views[e].subImage.imageArrayIndex = 0;
        }
        projection.space = d.space;
        projection.viewCount = 2;
        projection.views = layer_views.data();
        end.layerCount = 1;
        end.layers = layers;
    }
    const XrResult end_result = d.EndFrame(d.session, &end);
    if (XR_SUCCEEDED(end_result) && frame.shouldRender != XR_FALSE && d.submit_panel) {
        VideoCommon::VR::vr_tuning.panels.fetch_add(1);
    }
    if (XR_SUCCEEDED(end_result) && frame.shouldRender != XR_FALSE &&
        stereo_present.ready && stereo_present.continuous &&
        d.held_serial != d.live_submitted_serial) {
        d.live_submitted_serial = d.held_serial;
        VideoCommon::VR::geometry_probe.live_submitted.fetch_add(1);
    }
    ++xr_frames;
    VideoCommon::VR::vr_tuning.pairs.fetch_add(1);
    if (xr_frames == 1 || xr_frames % 600 == 0 || XR_FAILED(end_result)) {
        LOG_INFO(Render_Vulkan, "VR: {} stereo frames submitted (last xrEndFrame {})", xr_frames,
                 static_cast<int>(end_result));
    }
    fresh[0] = fresh[1] = false;
}
#endif

} // namespace Vulkan

namespace Vulkan {

#ifdef EGLANTINE_HAS_OPENXR
namespace {
struct XrRuntimeState {
    XrInstance instance{XR_NULL_HANDLE};
    XrSystemId system{XR_NULL_SYSTEM_ID};
    decltype(&xrCreateInstance) create_instance{};
    decltype(&xrDestroyInstance) destroy_instance{};
    decltype(&xrGetSystem) get_system{};
    decltype(&xrGetInstanceProcAddr) get_proc{};
    PfnCreateVulkanInstance create_vulkan_instance{};
    PfnGetVulkanDevice get_vulkan_device{};
    PfnCreateVulkanDevice create_vulkan_device{};
    PfnGetVulkanRequirements get_requirements{};
    bool tried{};
    bool ready{};
};
XrRuntimeState& State() {
    static XrRuntimeState state;
    return state;
}

bool CreateDeviceThroughRuntime(VkPhysicalDevice physical, const VkDeviceCreateInfo& create,
                                PFN_vkGetInstanceProcAddr get_instance_proc_addr,
                                VkDevice& out_device) {
    auto& state = State();
    if (!state.ready || state.create_vulkan_device == nullptr) {
        return false;
    }
    XrVulkanDeviceCreateInfoKHR info{XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR};
    info.systemId = state.system;
    info.pfnGetInstanceProcAddr = get_instance_proc_addr;
    info.vulkanPhysicalDevice = physical;
    info.vulkanCreateInfo = &create;
    VkResult vk_result = VK_SUCCESS;
    const XrResult result =
        state.create_vulkan_device(state.instance, &info, &out_device, &vk_result);
    if (XR_FAILED(result) || vk_result != VK_SUCCESS) {
        LOG_ERROR(Render_Vulkan, "VR: xrCreateVulkanDeviceKHR failed ({} / {})",
                  static_cast<int>(result), static_cast<int>(vk_result));
        out_device = VK_NULL_HANDLE;
        return false;
    }
    LOG_INFO(Render_Vulkan, "VR: Vulkan device created through the OpenXR runtime");
    return true;
}
} // namespace
#endif

bool VrRuntime::Requested() {
    static const bool requested = Common::Switch::Get("EDEN_VR_STEREO") != nullptr;
    return requested;
}

VrRuntime& VrRuntime::Instance() {
    static VrRuntime runtime;
    return runtime;
}

bool VrRuntime::CreateVulkanInstance(u32 api_version, const std::vector<const char*>& layers,
                                     const std::vector<const char*>& extensions,
                                     PFN_vkGetInstanceProcAddr get_instance_proc_addr,
                                     VkInstance& out_instance) {
    out_instance = VK_NULL_HANDLE;
#ifdef EGLANTINE_HAS_OPENXR
    if (!Requested()) {
        return false;
    }
    auto& state = State();
    LOG_INFO(Render_Vulkan, "VR: creating the Vulkan instance through the OpenXR runtime");
    if (!state.tried) {
        state.tried = true;
        state.create_instance = LoadXr<decltype(&xrCreateInstance)>("xrCreateInstance");
        state.destroy_instance = LoadXr<decltype(&xrDestroyInstance)>("xrDestroyInstance");
        state.get_system = LoadXr<decltype(&xrGetSystem)>("xrGetSystem");
        state.get_proc = LoadXr<decltype(&xrGetInstanceProcAddr)>("xrGetInstanceProcAddr");
        if (state.create_instance == nullptr || state.get_proc == nullptr) {
            LOG_ERROR(Render_Vulkan, "VR: openxr_loader.dll not usable");
            return false;
        }
        // The runtime creates the instance and device itself, which is XR_KHR_vulkan_enable2.
        const std::vector<const char*> enabled = InstanceExtensions("XR_KHR_vulkan_enable2");
        XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
        std::snprintf(info.applicationInfo.applicationName, XR_MAX_APPLICATION_NAME_SIZE,
                      "Eglantine");
        info.applicationInfo.applicationVersion = 1;
        info.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
        info.enabledExtensionCount = static_cast<uint32_t>(enabled.size());
        info.enabledExtensionNames = enabled.data();
        const XrResult created = state.create_instance(&info, &state.instance);
        if (XR_FAILED(created)) {
            LOG_ERROR(Render_Vulkan, "VR: xrCreateInstance failed ({}); is the Link runtime up?",
                      static_cast<int>(created));
            state.instance = XR_NULL_HANDLE;
            return false;
        }
        // Wait a little for the headset: the device has to come from the runtime at boot, so a
        // headset that wakes later cannot be attached to this process any more.
        const float wait_seconds = EnvFloat("EDEN_VR_WAIT_SECONDS", 30.0f);
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::milliseconds{static_cast<int>(wait_seconds * 1000.0f)};
        XrSystemGetInfo sys{XR_TYPE_SYSTEM_GET_INFO};
        sys.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        XrResult system_result = state.get_system(state.instance, &sys, &state.system);
        bool logged_wait = false;
        while (XR_FAILED(system_result) && std::chrono::steady_clock::now() < deadline) {
            if (!logged_wait) {
                logged_wait = true;
                LOG_INFO(Render_Vulkan, "VR: waiting up to {}s for the headset ({})",
                         wait_seconds, static_cast<int>(system_result));
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{500});
            system_result = state.get_system(state.instance, &sys, &state.system);
        }
        if (XR_FAILED(system_result)) {
            LOG_WARNING(Render_Vulkan, "VR: no headset at startup ({}); VR is off for this run",
                        static_cast<int>(system_result));
            state.system = XR_NULL_SYSTEM_ID;
            state.destroy_instance(state.instance);
            state.instance = XR_NULL_HANDLE;
            return false;
        }
        PFN_xrVoidFunction raw{};
        state.get_proc(state.instance, "xrCreateVulkanInstanceKHR", &raw);
        state.create_vulkan_instance = reinterpret_cast<PfnCreateVulkanInstance>(raw);
        raw = nullptr;
        state.get_proc(state.instance, "xrGetVulkanGraphicsDevice2KHR", &raw);
        state.get_vulkan_device = reinterpret_cast<PfnGetVulkanDevice>(raw);
        raw = nullptr;
        state.get_proc(state.instance, "xrCreateVulkanDeviceKHR", &raw);
        state.create_vulkan_device = reinterpret_cast<PfnCreateVulkanDevice>(raw);
        raw = nullptr;
        state.get_proc(state.instance, "xrGetVulkanGraphicsRequirements2KHR", &raw);
        state.get_requirements = reinterpret_cast<PfnGetVulkanRequirements>(raw);
        if (state.create_vulkan_instance == nullptr || state.get_vulkan_device == nullptr ||
            state.create_vulkan_device == nullptr || state.get_requirements == nullptr) {
            LOG_ERROR(Render_Vulkan, "VR: XR_KHR_vulkan_enable2 entry points missing");
            state.destroy_instance(state.instance);
            state.instance = XR_NULL_HANDLE;
            state.system = XR_NULL_SYSTEM_ID;
            return false;
        }
        // enable2 requires the requirements query before any Vulkan object is created.
        XrGraphicsRequirementsVulkanKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
        state.get_requirements(state.instance, state.system, &requirements);
        LOG_INFO(Render_Vulkan, "VR: headset found; runtime Vulkan API {}.{} - {}.{}",
                 XR_VERSION_MAJOR(requirements.minApiVersionSupported),
                 XR_VERSION_MINOR(requirements.minApiVersionSupported),
                 XR_VERSION_MAJOR(requirements.maxApiVersionSupported),
                 XR_VERSION_MINOR(requirements.maxApiVersionSupported));
        state.ready = true;
    }
    if (!state.ready) {
        return false;
    }
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Eglantine";
    app.apiVersion = api_version;
    VkInstanceCreateInfo create{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    create.pApplicationInfo = &app;
    create.enabledLayerCount = static_cast<u32>(layers.size());
    create.ppEnabledLayerNames = layers.data();
    create.enabledExtensionCount = static_cast<u32>(extensions.size());
    create.ppEnabledExtensionNames = extensions.data();
    XrVulkanInstanceCreateInfoKHR xr_create{XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR};
    xr_create.systemId = state.system;
    xr_create.pfnGetInstanceProcAddr = get_instance_proc_addr;
    xr_create.vulkanCreateInfo = &create;
    VkResult vk_result = VK_SUCCESS;
    const XrResult result =
        state.create_vulkan_instance(state.instance, &xr_create, &out_instance, &vk_result);
    if (XR_FAILED(result) || vk_result != VK_SUCCESS) {
        LOG_ERROR(Render_Vulkan, "VR: xrCreateVulkanInstanceKHR failed ({} / {})",
                  static_cast<int>(result), static_cast<int>(vk_result));
        out_instance = VK_NULL_HANDLE;
        return false;
    }
    LOG_INFO(Render_Vulkan, "VR: Vulkan instance created through the OpenXR runtime");
    vk::SetDeviceCreateOverride(&CreateDeviceThroughRuntime);
    return true;
#else
    (void)api_version;
    (void)layers;
    (void)extensions;
    (void)get_instance_proc_addr;
    return false;
#endif
}

bool VrRuntime::Ready() const {
#ifdef EGLANTINE_HAS_OPENXR
    return State().ready;
#else
    return false;
#endif
}

void* VrRuntime::InstanceHandle() const {
#ifdef EGLANTINE_HAS_OPENXR
    // The instance outlives a failed system lookup: the headset may appear later, and only one
    // XR instance may exist per process.
    return State().instance != XR_NULL_HANDLE ? reinterpret_cast<void*>(State().instance) : nullptr;
#else
    return nullptr;
#endif
}

unsigned long long VrRuntime::SystemHandle() const {
#ifdef EGLANTINE_HAS_OPENXR
    return State().system != XR_NULL_SYSTEM_ID ? static_cast<unsigned long long>(State().system) : 0ull;
#else
    return 0ull;
#endif
}

bool VrRuntime::PickPhysicalDevice(VkInstance instance, VkPhysicalDevice& out_device) {
    out_device = VK_NULL_HANDLE;
#ifdef EGLANTINE_HAS_OPENXR
    auto& state = State();
    if (!state.ready || state.get_vulkan_device == nullptr) {
        return false;
    }
    XrVulkanGraphicsDeviceGetInfoKHR info{XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR};
    info.systemId = state.system;
    info.vulkanInstance = instance;
    if (XR_FAILED(state.get_vulkan_device(state.instance, &info, &out_device))) {
        out_device = VK_NULL_HANDLE;
        return false;
    }
    return out_device != VK_NULL_HANDLE;
#else
    (void)instance;
    return false;
#endif
}

} // namespace Vulkan
