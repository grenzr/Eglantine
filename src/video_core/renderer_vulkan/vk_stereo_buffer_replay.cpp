// SPDX-License-Identifier: GPL-3.0-or-later

#include "video_core/renderer_vulkan/vk_stereo_buffer_replay.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/vulkan_common/vulkan_device.h"

namespace Vulkan {
namespace {
thread_local StereoBufferReplay* active_replay{};
}

StereoBufferReplay::Scope::Scope(StereoBufferReplay& owner, Mode mode_)
    : previous{active_replay} {
    owner.mode = mode_;
    active_replay = &owner;
}

StereoBufferReplay::Scope::~Scope() { active_replay = previous; }
StereoBufferReplay* StereoBufferReplay::Active() { return active_replay; }

StereoBufferReplay::StereoBufferReplay(const Device& device_, MemoryAllocator& allocator_,
                                       Scheduler& scheduler_)
    : device{device_}, allocator{allocator_}, scheduler{scheduler_} {}

void StereoBufferReplay::BeginDraw() {
    for (auto& group : active_groups) {
        retired_groups.push_back(std::move(group));
    }
    active_groups.clear();
    plan = {};
    valid = true;
}

void StereoBufferReplay::Reject() {
    valid = false;
    plan.Reject();
}

StereoBufferReplay::Binding StereoBufferReplay::Bind(Binding binding, bool written, bool storage) {
    if (mode == Mode::Collect) {
        if (storage) {
            plan.Add(reinterpret_cast<uintptr_t>(binding.buffer), binding.offset, binding.size,
                     written);
        }
        return binding;
    }
    if (binding.buffer == VK_NULL_HANDLE) {
        return binding;
    }
    for (const auto& group : active_groups) {
        if (group.source != binding.buffer) {
            continue;
        }
        if (!written && (binding.offset >= group.end ||
                         (binding.offset <= group.begin &&
                          binding.size <= group.begin - binding.offset))) {
            return binding;
        }
        if (binding.offset < group.begin || binding.size > group.end - group.begin ||
            binding.offset - group.begin > group.end - group.begin - binding.size) {
            // A uniform alias outside the snapshotted range is unsafe too: do not submit this eye.
            Reject();
            return binding;
        }
        const size_t eye = mode == Mode::Left ? 0 : 1;
        return {*group.eyes[eye], group.addresses[eye], binding.offset - group.begin, binding.size};
    }
    if (written) {
        Reject();
    }
    return binding;
}

bool StereoBufferReplay::Prepare() {
    if (!valid || !plan.Fits(MaxBytes - bytes)) {
        return false;
    }
    scheduler.RequestOutsideRenderPassOperationContext();
    for (const auto& range : plan.Ranges()) {
        if (!range.written) {
            continue;
        }
        Group group{reinterpret_cast<VkBuffer>(static_cast<uintptr_t>(range.handle)), range.begin,
                    range.end, {}, {}};
        const VkDeviceSize size = range.end - range.begin;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = size;
        info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                     VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        if (device.IsBufferDeviceAddressSupported()) {
            info.usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        }
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        for (size_t eye = 0; eye < 2; ++eye) {
            group.eyes[eye] = allocator.CreateBuffer(info, MemoryUsage::DeviceLocal);
            if (device.IsBufferDeviceAddressSupported()) {
                group.addresses[eye] = device.GetLogical().GetBufferDeviceAddress(*group.eyes[eye]);
            }
        }
        bytes += 2 * size;
        ++groups;
        active_groups.push_back(std::move(group));
    }
    // All allocations are owned before any command references them.
    for (const auto& group : active_groups) {
        for (size_t eye = 0; eye < 2; ++eye) {
            const VkBuffer src = group.source, dst = *group.eyes[eye];
            const VkDeviceSize begin = group.begin, size = group.end - group.begin;
            scheduler.Record([src, dst, begin, size](vk::CommandBuffer cmdbuf) {
                const VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                    VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT};
                cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, 0, vk::Span(&before, 1), {}, {});
                const VkBufferCopy copy{begin, 0, size};
                cmdbuf.CopyBuffer(src, dst, vk::Span(&copy, 1));
                const VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                    VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
                cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, vk::Span(&after, 1), {}, {});
            });
        }
    }
    return true;
}

void StereoBufferReplay::ClearAfterWait() {
    active_groups.clear();
    retired_groups.clear();
    bytes = groups = 0;
}

} // namespace Vulkan
