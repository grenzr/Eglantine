// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <exception>
#include <utility>

#include "common/logging.h"
#include "common/settings.h"
#include "common/thread.h"
#include "video_core/renderer_vulkan/nvn/nvn_frame_gen.h"
#include "video_core/renderer_vulkan/vk_present_manager.h"
#include "video_core/vulkan_common/vulkan_device.h"

#ifdef HAS_LSFG
#include "video_core/renderer_vulkan/present/frame_gen.h"
#include "video_core/renderer_vulkan/present/fsr3_frame_gen.h"
#include "video_core/renderer_vulkan/present/lsfg_chain.h"
#include "video_core/renderer_vulkan/present/lsfg_shaders.h"
#endif

namespace Vulkan::Nvn {

struct PresentFrameGen::Chain {
    Target target{};
#ifdef HAS_LSFG
    std::optional<LsfgShaders> shaders;
    std::optional<LsfgChain> lsfg;
    std::optional<Fsr3FrameGen> fsr3;
#endif
};

PresentFrameGen::PresentFrameGen() = default;

PresentFrameGen::~PresentFrameGen() = default;

bool PresentFrameGen::IsBuilding() const {
    return build.valid() &&
           build.wait_for(std::chrono::seconds{0}) != std::future_status::ready;
}

void PresentFrameGen::Reset() {
#ifdef HAS_LSFG
    pacer.Reset();
#endif
    chain.reset();
    failed.reset();
    if (build.valid() && !IsBuilding()) {
        build = {};
    }
    peak_guest_extent = {};
    warm_streak = 0;
    last_generations = 0;
}

bool PresentFrameGen::SelectChain(const Device& device, MemoryAllocator& allocator,
                                  const Target& wanted) {
#ifdef HAS_LSFG
    if (chain && chain->target != wanted) {
        chain.reset();
    }
    if (build.valid() && !IsBuilding()) {
        auto finished = std::move(build);
        try {
            auto built = finished.get();
            if (!built) {
                failed = build_target;
            } else if (built->target == wanted) {
                chain = std::move(built);
                frame_count = 0;
                warm_streak = 0;
                LOG_INFO(Render_Vulkan, "[nvn] frame generation ({}) ready for {}x{}",
                         FrameGenTypeName(wanted.type), wanted.width, wanted.height);
            }
        } catch (const std::exception& exception) {
            failed = build_target;
            LOG_WARNING(Render_Vulkan, "[nvn] frame generation ({}) unavailable: {}",
                        FrameGenTypeName(build_target->type), exception.what());
        }
    }
    if (chain) {
        return true;
    }
    if (build.valid() || failed == wanted) {
        return false;
    }
    build_target = wanted;
    build = std::async(std::launch::async, [&device, &allocator, wanted] {
        Common::SetCurrentThreadName("NvnFrameGenInit");
        auto created = std::make_shared<Chain>();
        created->target = wanted;
        const VkExtent2D extent{wanted.width, wanted.height};
        if (wanted.type == Settings::FrameGenType::Fsr3) {
            created->fsr3.emplace(device, allocator, extent, wanted.format);
            return created;
        }
        created->shaders.emplace(device);
        if (!created->shaders->IsValid()) {
            return std::shared_ptr<Chain>{};
        }
        created->lsfg.emplace(device, allocator, *created->shaders, extent, wanted.format,
                              wanted.flow_scale);
        return created;
    });
#endif
    return false;
}

size_t PresentFrameGen::Process(const Device& device, MemoryAllocator& allocator,
                                const Frame& frame, VkExtent2D guest_extent,
                                const PresentRecording& recording, size_t max_extra_frames) {
    const Settings::FrameGenType type = Settings::values.frame_gen_type.GetValue();
    const PresentFrameGenAction action =
        ClassifyPresentFrameGen(Settings::values.frame_gen.GetValue(), type);
    if (action == PresentFrameGenAction::Off) {
        Reset();
        return 0;
    }
    if (action == PresentFrameGenAction::NotApplied || !frame.storage_view) {
        if (not_applied_warning.ShouldWarn(type)) {
            LOG_WARNING(Render_Vulkan,
                        "[nvn] frame generation ({}) is not available for these frames; they are "
                        "presented as they are",
                        FrameGenTypeName(type));
        }
        Reset();
        return 0;
    }
#ifdef HAS_LSFG
    const FrameGenPlan plan = pacer.Plan(max_extra_frames);
    peak_guest_extent.width = std::max(peak_guest_extent.width, guest_extent.width);
    peak_guest_extent.height = std::max(peak_guest_extent.height, guest_extent.height);
    const VkExtent2D extent{frame.width, frame.height};
    const Target wanted{
        .type = type,
        .width = extent.width,
        .height = extent.height,
        .format = frame.format,
        .flow_scale = FrameGenFlowScale(peak_guest_extent, extent),
    };
    if (!SelectChain(device, allocator, wanted)) {
        return 0;
    }

    const u64 count = frame_count++;
    last_count = count;
    last_generations = plan.generations;
    const bool warm = plan.warm && count + 1 >= LSFG_REQUIRED_FRAMES;
    warm_streak = warm ? warm_streak + 1 : 0;

    vk::CommandBuffer cmdbuf = recording.cmdbuf;
    if (chain->fsr3) {
        chain->fsr3->RecordProcess(device, cmdbuf, *frame.image, count);
    } else {
        CopyPresentedFrame(cmdbuf, *frame.image, chain->lsfg->Input(count), extent);
        if (warm) {
            chain->lsfg->DispatchShared(cmdbuf, count);
        }
    }
    const VkMemoryBarrier frame_done{
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .pNext = nullptr,
        .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
    };
    cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                           0, frame_done);
    recording.keepalive->push_back(chain);
    return warm_streak >= LSFG_RECURRENCE_FRAMES ? plan.generations : 0;
#else
    return 0;
#endif
}

void PresentFrameGen::GenerateInto(const Device& device, const PresentRecording& recording,
                                   const Frame& destination, size_t generation) {
#ifdef HAS_LSFG
    if (!chain || !destination.storage_view || generation >= last_generations) {
        return;
    }
    vk::CommandBuffer cmdbuf = recording.cmdbuf;
    if (chain->fsr3) {
        chain->fsr3->RecordGenerate(device, cmdbuf, *destination.image, *destination.storage_view,
                                    LsfgTimestamp(generation, last_generations),
                                    chain->target.flow_scale, *recording.keepalive);
    } else {
        chain->lsfg->SetTarget(device, last_generations, generation, destination.index,
                               *destination.storage_view);
        chain->lsfg->DispatchGeneration(cmdbuf, last_count, last_generations, generation,
                                        destination.index, *destination.image,
                                        VkExtent2D{destination.width, destination.height});
    }
    const VkMemoryBarrier generated{
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .pNext = nullptr,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT,
    };
    cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                           VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, generated);
#endif
}

}
