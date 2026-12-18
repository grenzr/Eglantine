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
    void BeginFrame(bool capturing);
    bool Prepare(const Framebuffer& source, bool camera_draw = true);
    bool PreparePostProcess(const Framebuffer& source, GPUVAddr color_address,
                            bool allow_ui_bootstrap = false);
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
    bool RetargetLens() const { return settings.retarget_lens; }
    bool RetargetSky() const { return settings.retarget_sky; }
    bool RetargetUi() const { return settings.retarget_ui; }
    /// This frame's canonical render is the left eye; only the right eye is replayed.
    bool CanonicalLeft() const { return canonical_left_frame; }
    bool CameraCompute() const { return settings.camera_compute; }
    /// Points an eye or canonical scope's previous-frame cameras at the rendered history.
    void ApplyHistory(VideoCommon::VR::ProbeEyeScope& scope) const {
        if (settings.history_camera) {
            scope.History(history_offset, history_frustum);
        }
    }
    void NoteOffscreenPrerender(const Framebuffer& source) {
        const auto area = source.RenderArea();
        ui_prerender_seen |= area.width == 64 && area.height == 64;
    }
    bool UiPrerenderSeen() const { return ui_prerender_seen; }
    bool SkipUiBackgroundPass() const {
        return post_target != nullptr && post_target->skip_initial_pass;
    }
    float UiEyeX(size_t eye) const;
    void NoteUiCameraDraw(size_t eye, bool matched) {
        ui_camera_draws.at(eye) += matched ? 1 : 0;
    }
    void NoteScreenLensDraw(size_t eye, bool matched) {
        screen_lens_draws.at(eye) += matched ? 1 : 0;
    }
    void NoteInverseCameraDraw(size_t eye, bool matched) {
        inverse_camera_draws.at(eye) += matched ? 1 : 0;
    }
    void NoteCameraFormDraw(size_t eye, bool matched) {
        camera_form_draws.at(eye) += matched ? 1 : 0;
    }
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
            if (post_target->eyes[0].images[0] && post_target->extent.width == extent.width &&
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
    void NotePresentedImage(const ImageView& view, VkExtent2D display_extent);
    StereoBufferReplay& Storage() { return storage; }
    StereoImageReplay& Images() { return images; }

private:
    struct PostTarget;
    void Destroy();
    void WaitForImages();
    // GPU completion must cover all working images and the previous headset blit.
    void ClearWorkingAfterWait();
    void ReleasePresented();
    void ReleasePresentedAfterWait();
    vk::Image AcquireImage(const VkImageCreateInfo& info);
    void RecycleImageAfterWait(vk::Image& image);
    void ResolveUiBackground(PostTarget& target);

    struct PooledImage {
        VkImageCreateInfo info;
        VkImage handle;
        vk::Image idle; // empty while owned by a working target or the presenter
        u64 bytes;
    };
    std::vector<PooledImage> image_pool;
    u64 image_pool_bytes{};

    struct Eye {
        std::array<vk::Image, 9> images;
        std::array<vk::ImageView, 9> views;
        std::unique_ptr<Framebuffer> framebuffer; // destroyed before its attachments
    };
    struct PostTarget {
        std::array<VkImage, 9> source_images{};
        GPUVAddr color_address{};
        RenderPassKey key{};
        u32 colors{};
        u32 color_layers{1};
        VkExtent2D extent{};
        VideoCore::Surface::PixelFormat format{};
        VideoCore::Surface::PixelFormat depth_format{VideoCore::Surface::PixelFormat::Invalid};
        bool skip_initial_pass{};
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
    VkExtent2D display_extent{};
    u32 num_images{};
    std::array<VkImage, 9> camera_target{}, next_camera_target{};
    u64 next_camera_pixels{};
    Scheduler::RenderPassClear draw_clear{};
    bool has_draw_clear{};
    std::array<bool, 2> eye_clear_pending{};
    u64 frame{}, draws{}, skipped{}, no_camera{}, present_serial{}, mirrored_clears{};
    u64 progress_serial{}, canonical_camera_draws{}, unsafe_skips{};
    std::array<u64, 2> transformed_draws{}, unchanged_draws{}, transform_skips{};
    std::array<u64, 2> screen_lens_draws{}, inverse_camera_draws{}, camera_form_draws{};
    std::array<u64, 2> ui_camera_draws{};
    std::array<std::array<u64, 9>, 2> bank_draws{};
    u64 best_pixels{};
    u32 best_area{}, best_height_hint{}, best_colors{}, best_images{}, best_samples{}, best_format{};
    bool best_resolve{}, best_rescaled{};
    bool reported{};
    bool ui_prerender_seen{};
    bool headset_ready{};
    bool was_continuous{};
    bool canonical_left_frame{};
    bool canonical_rendered{}; // the canonical images hold canonical_offset's view
    VideoCommon::VR::CameraOffset canonical_offset{}, history_offset{};
    VideoCommon::VR::EyeFrustum canonical_frustum{}, history_frustum{};
    unsigned live_frames_remaining{};
    unsigned live_frame_limit{};
    VideoCommon::VR::CameraOffset frame_base{};
    std::array<VideoCommon::VR::GeometryEyePose, 2> frame_poses{};
};

} // namespace Vulkan
