// SPDX-License-Identifier: GPL-3.0-or-later
//
// Experimental in-emulator VR presenter (frame-sequential stereo).
//
//  * The game renders one full frame per eye, alternately. Each eye gets correct parallax and a
//    head-tracked camera, but the two eyes are one game frame apart in time.
//  * The eye image is the game's composited output mapped through a projection layer using the
//    game's field of view, letterboxed so the aspect stays correct.
//  * OpenXR is resolved with LoadLibrary/GetProcAddress, so the emulator has no link dependency.

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <memory>
#include <vector>

#include "common/common_types.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

class Device;
class MemoryAllocator;
class Scheduler;

/// Creates the Vulkan instance/device through the OpenXR runtime when EDEN_VR_STEREO is set.
/// Runtimes reject application-created instances for XR_KHR_vulkan_enable unless they created
/// them, so this has to happen before the renderer's own instance exists.
class VrRuntime {
public:
    static VrRuntime& Instance();
    static bool Requested();

    bool CreateVulkanInstance(u32 api_version, const std::vector<const char*>& layers,
                              const std::vector<const char*>& extensions,
                              PFN_vkGetInstanceProcAddr get_instance_proc_addr,
                              VkInstance& out_instance);
    bool PickPhysicalDevice(VkInstance instance, VkPhysicalDevice& out_device);

    /// Handles of the runtime instance created for Vulkan, so the presenter can reuse it instead
    /// of creating a second XR instance in the same process.
    bool Ready() const;
    void* InstanceHandle() const;
    unsigned long long SystemHandle() const;
};

class VrPresenter {
public:
    VrPresenter();
    ~VrPresenter();

    VrPresenter(const VrPresenter&) = delete;
    VrPresenter& operator=(const VrPresenter&) = delete;

    /// True when EDEN_VR_STEREO is set. Cheap to call every frame.
    static bool Requested();

    /// Creates the XR session against the emulator's own Vulkan objects. Any failure disables
    /// the presenter for the rest of the process and leaves normal rendering untouched.
    bool EnsureStarted(const Device& device, Scheduler& scheduler, VkFormat source_format,
                       VkExtent2D source_extent);

    bool Active() const {
        return active;
    }

    /// Used only for diagnostic eye-image dumps (vr_dump).
    void SetAllocator(const MemoryAllocator* allocator);

    /// Copies the finished game image into this frame's eye swapchain, then latches the next eye
    /// and its camera offset for the frame the guest is about to draw.
    /// A null image submits only an available private pair, never a mono fallback.
    void SubmitEye(VkImage image, VkFormat format, VkExtent2D extent);

    void Shutdown();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    bool active{};
    bool disabled{};
};

} // namespace Vulkan
