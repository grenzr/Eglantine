// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <vector>
#include "video_core/vr_replay_plan.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"

namespace Vulkan {

class Device;
class Scheduler;

// One diagnostic draw at a time. Scratch survives until the captured frame's GPU work completes.
class StereoBufferReplay {
public:
    enum class Mode { Collect, Left, Right };
    struct Binding {
        VkBuffer buffer;
        VkDeviceAddress address;
        VkDeviceSize offset, size;
    };
    class Scope {
    public:
        Scope(StereoBufferReplay& owner, Mode mode);
        ~Scope();
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
    private:
        StereoBufferReplay* previous;
    };

    StereoBufferReplay(const Device& device, MemoryAllocator& allocator, Scheduler& scheduler);
    void BeginDraw();
    bool Prepare();
    bool Valid() const { return valid; }
    void ClearAfterWait();
    Binding Bind(Binding binding, bool written, bool storage);
    static StereoBufferReplay* Active();
    void Reject();
    u64 Bytes() const { return bytes; }
    u64 Groups() const { return groups; }

private:
    struct Group {
        VkBuffer source;
        VkDeviceSize begin, end;
        std::array<vk::Buffer, 2> eyes;
        std::array<VkDeviceAddress, 2> addresses{};
    };
    const Device& device;
    MemoryAllocator& allocator;
    Scheduler& scheduler;
    VideoCommon::VR::ReplayBufferPlan plan;
    std::vector<Group> active_groups;
    std::vector<Group> retired_groups;
    Mode mode{Mode::Collect};
    bool valid{true};
    u64 bytes{}, groups{};
    static constexpr u64 MaxBytes = 128ULL * 1024 * 1024;
};

} // namespace Vulkan
