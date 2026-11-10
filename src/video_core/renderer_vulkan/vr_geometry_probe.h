// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_stereo_buffer_replay.h"
#include "video_core/renderer_vulkan/vk_stereo_image_replay.h"
#include "video_core/renderer_vulkan/vk_stereo_present.h"
#include "video_core/vr_geometry_probe.h"

namespace Vulkan {

class FrameDump;

// A bounded diagnostic, not the headset renderer. Replays only safe graphics draws into
// private attachment pairs during a requested frame dump. Lighting compute is not duplicated.
class GeometryStereoProbe {
public:
    GeometryStereoProbe(const Device& device, MemoryAllocator& allocator, Scheduler& scheduler,
                        TextureCacheRuntime& runtime);
    void BeginFrame();
    bool Prepare(const Framebuffer& source, bool camera_draw = true);
    bool PreparePostProcess(const Framebuffer& source);
    bool ReplayPostProcess() const { return settings.replay_postprocess; }
    /// Remembers which target camera draws render to, so the next captured frame can start its
    /// eyes at the first draw on that target rather than at the first camera draw.
    void NoteCameraTarget(const Framebuffer& source);
    /// Snapshots the clear that the canonical draw is about to consume, before Prepare ends the
    /// source render pass. RequestEyeRenderpass applies the same clear to each private eye.
    void CaptureDeferredClear(const Framebuffer& source);
    void RequestEyeRenderpass(size_t eye);
    bool Matches(const Framebuffer& source) const;
    bool Active() const { return settings.enabled; }
    bool Rendering(bool capturing) const {
        return VideoCommon::VR::ShouldRenderGeometryEyes(settings, capturing, headset_ready);
    }
    bool ReplayAll() const { return settings.replay_all; }
    bool ReplayClears() const { return settings.replay_clears; }
    bool SkipBank8() const { return settings.skip_bank8; }
    void NoteImmediateClear() { ++mirrored_clears; }
    Framebuffer* EyeFramebuffer(size_t eye) {
        return post_target ? post_target->eyes.at(eye).framebuffer.get()
                           : eyes.at(eye).framebuffer.get();
    }
    Framebuffer* SceneEyeFramebuffer(size_t eye) { return eyes.at(eye).framebuffer.get(); }
    VideoCommon::VR::CameraOffset EyeOffset(size_t eye) const;
    const VideoCommon::VR::EyeFrustum& EyeFrustum(size_t eye) const { return eye_frustum[eye]; }
    void NoteDraw() {
        ++draws;
        if (post_target) {
            ++post_draws;
            if (post_target->extent.width == extent.width &&
                post_target->extent.height == extent.height &&
                post_target->format == source_key.color_formats[0]) {
                final_post_target = post_target;
            }
        }
    }
    void NoteSkip() { ++skipped; }
    void NoteCanonicalCameraDraw() { ++canonical_camera_draws; }
    void NoteUnsafeSkip() { ++unsafe_skips; }
    void NoteEyeDraw(size_t eye, bool transformed) {
        ++(transformed ? transformed_draws : unchanged_draws)[eye];
    }
    void NoteTransformSkip(size_t eye) { ++transform_skips[eye]; }
    void NoteBankDraw(size_t eye, unsigned bank) { ++bank_draws[eye].at(bank); }
    void NoteNoCamera();
    u64 DebugFrame() const { return frame; }
    u64 DebugDraws() const { return draws; }
    u64 DebugSkipped() const { return skipped; }
    void NotePrepareFailed(const Framebuffer& source);
    /// Captures the eye color images when the canonical capture crosses a pass boundary.
    void CaptureProgress(FrameDump& dump, const Framebuffer& source);
    void FinishFrame(FrameDump& dump);
    StereoBufferReplay& Storage() { return storage; }
    StereoImageReplay& Images() { return images; }

private:
    void Destroy(bool keep_images = false);
    void ReleasePresented();

    struct Eye {
        std::array<vk::Image, 9> images;
        std::array<vk::ImageView, 9> views;
        std::unique_ptr<Framebuffer> framebuffer; // destroyed before its attachments
    };
    struct PostTarget {
        VkImage source{};
        VkExtent2D extent{};
        VideoCore::Surface::PixelFormat format{};
        VideoCore::Surface::PixelFormat depth_format{VideoCore::Surface::PixelFormat::Invalid};
        std::array<Eye, 2> eyes;
    };
    std::vector<std::unique_ptr<PostTarget>> post_targets;
    PostTarget* post_target{};
    PostTarget* final_post_target{};
    u64 post_draws{}, post_bytes{};
    const Device& device;
    MemoryAllocator& allocator;
    Scheduler& scheduler;
    TextureCacheRuntime& runtime;
    StereoBufferReplay storage;
    StereoImageReplay images;
    VideoCommon::VR::GeometryProbeSettings settings;
    std::array<VideoCommon::VR::EyeFrustum, 2> eye_frustum{};
    std::array<Eye, 2> eyes;
    std::array<vk::Image, 2> presented; // handed to the headset presenter, freed on replacement
    bool have_presented{};
    std::array<VkImage, 9> source_images{};
    RenderPassKey source_key{};
    VkExtent2D extent{};
    u32 num_images{};
    std::array<VkImage, 9> camera_target{}, next_camera_target{};
    u64 next_camera_pixels{};
    Scheduler::RenderPassClear draw_clear{};
    bool has_draw_clear{};
    std::array<bool, 2> eye_clear_pending{};
    u64 frame{}, draws{}, skipped{}, no_camera{}, present_serial{}, mirrored_clears{};
    u64 progress_serial{}, canonical_camera_draws{}, unsafe_skips{};
    std::array<u64, 2> transformed_draws{}, unchanged_draws{}, transform_skips{};
    std::array<std::array<u64, 9>, 2> bank_draws{};
    u64 best_pixels{};
    u32 best_area{}, best_height_hint{}, best_colors{}, best_images{}, best_samples{}, best_format{};
    bool best_resolve{}, best_rescaled{};
    bool reported{};
    bool headset_ready{};
    bool was_continuous{};
    unsigned live_frames_remaining{};
    VideoCommon::VR::CameraOffset frame_base{};
    std::array<VideoCommon::VR::GeometryEyePose, 2> frame_poses{};
};

} // namespace Vulkan
