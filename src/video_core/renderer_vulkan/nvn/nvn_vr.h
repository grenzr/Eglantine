// SPDX-License-Identifier: GPL-3.0-or-later

// Stereo (VR) rendering on the NVN replay.
//
// The game's own render is the left eye, drawn with the left eye's camera. A render target that an
// eye-dependent draw reached owns a host-only "eye twin" (Storage::eye): the same image again, for
// the right eye. A pass over such targets is recorded twice: the draw path's in-pass commands go
// to the open command buffer and, through a tee'd dispatch table, to a secondary command buffer
// that runs in a second render pass over the twins right after the first. The two differ only in
// their descriptors: camera uniform banks are private per-eye copies, and a sampled texture that
// has a current twin is read from the twin.

#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <unordered_map>
#include <vector>

#include "common/common_types.h"
#include "common/container/unordered_map.h"
#include "video_core/vr_camera_override.h"
#include "video_core/vr_geometry_probe.h"
#include "video_core/vr_look_around.h"
#include "video_core/vr_race_camera.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan::Nvn {

struct Storage;

/// Where the tee'd dispatch table sends a second copy of an in-pass command (replay thread).
struct TeeTarget {
    const vk::DeviceDispatch* real{};
    VkCommandBuffer eye{};
};
extern thread_local TeeTarget tee_target;

/// `tee`: `real` with the commands a draw records inside a render pass (binds, dynamic state,
/// push constants, draws, attachment clears) replaced by thunks that also record them into
/// `tee_target.eye`. Descriptor pushes are not tee'd: the draw path records each eye's own.
void BuildTeeDispatch(const vk::DeviceDispatch& real, vk::DeviceDispatch& tee);

struct VrState {
    /// The frame being replayed renders a right eye (settings and frustums, read at each present).
    bool active{};
    /// Stereo is wanted, but the last frames were not drawn with the camera behind the kart (a
    /// menu, a scene before or after a race): the frame is the game's own, and its cameras are
    /// looked at for that camera (DrawContext::WatchChaseCamera).
    bool watch{};
    /// The frame so far has drawn with the camera behind the kart, or with a main camera that
    /// is another; the presents on end that had the one, had only the other, had none.
    bool chase_seen{};
    /// Diagnostic (stereo_flatwatch): the stereo counters at the last frame boundary, what the
    /// last frame added to them, and the image each of the last two presents showed.
    struct FrameMark {
        u64 eye_passes{}, mono_passes{}, camera_copies{}, eye_copies{}, eye_dispatches{};
    };
    FrameMark mark{}, frame_before{};
    u64 presented_image{}, presented_before{};
    bool presented_pair{}, presented_pair_before{};
    u32 reject_lines{};
    bool other_seen{};
    VideoCommon::VR::RaceCamera race_camera;
    VideoCommon::VR::LookAround look;
    VideoCommon::VR::SteadyHeading heading;
    VideoCommon::VR::CameraOffset base{};
    float separation{};
    std::array<VideoCommon::VR::Matrix, 2> seat{};
    u32 seats{};
    u32 scene_camera_draws{};
    VkExtent2D scene_viewport{};
    u64 watch_address{};
    u64 watch_seq{~u64{0}};
    /// This frame's passes and dispatches are logged (stereo_trace).
    bool trace{};
    /// Diagnostic (stereo_show): the both-eyes passes of the frame so far, and the target of the
    /// chosen one.
    u32 eye_pass_index{};
    int show_bound{};
    std::shared_ptr<Storage> show_target;
    u32 trace_cameras{};
    u32 trace_unsnap_logs{};
    /// Each eye's camera (vr_camera_override.h): [0] also records the game's own cameras.
    std::array<VideoCommon::VR::ProbeEyeContext, 2> eye{};
    std::array<VideoCommon::VR::EyeFrustum, 2> frustum{};
    std::array<VideoCommon::VR::GeometryEyePose, 2> poses{};

    /// The tee of `tee_real`: the table the open recording sends its commands through (the
    /// command stream's, or the direct one of a present). Replay thread.
    vk::DeviceDispatch tee_dld{};
    const vk::DeviceDispatch* tee_real{};
    std::vector<vk::CommandBuffers> eye_cmd_allocations;
    std::vector<VkCommandBuffer> free_eye_cmds; ///< under Impl::free_commands_mutex

    /// A camera bank's two private copies, for as long as the submission's arena lives and the
    /// guest bytes stay what they were.
    struct CameraCopy {
        u64 address{};
        u32 size{};
        u8 bank{};
        u8 flags{};
        bool matched{}; ///< false: looked at and not a camera
        /// Original bytes, kept only when no snapshot range backs the copy (so a later lookup can
        /// check the content directly).
        std::vector<u8> source;
        /// Where the submission's uniform snapshot holds the source bytes and that range's
        /// mutation generation (null: the bytes came from elsewhere or with an inline update).
        const u8* stable{};
        u64 stable_gen{};
        /// Guest-memory write epoch for a copy whose bytes are not in a uniform snapshot.
        const std::atomic<u64>* watch_epoch{};
        u64 watch_epoch_value{};
        std::array<VkDescriptorBufferInfo, 2> info{};
    };
    std::vector<CameraCopy> camera_cache;
    Common::unordered_map<u64, size_t> camera_index;
    u64 camera_cache_seq{~u64{0}};
    u32 camera_cache_cursor{};
    struct CameraWatch {
        u64 address{};
        u64 size{};
        u64 track{};
        std::shared_ptr<const std::atomic<u64>> write_epoch;
    };
    std::vector<CameraWatch> camera_watches;
    /// Last camera-bank answer for each (stage, uniform slot), valid while the binding and the
    /// bytes backing it are unchanged. 0 empty, 1 not a camera, 2 a matched camera copy.
    struct CameraSlotCache {
        u64 seq{~u64{0}};
        u64 address{};
        u32 size{};
        u8 bank{};
        u8 flags{};
        u8 result{};
        u8 has_snapshot{};
        u32 snapshot_index{};
        u64 stable_gen{};
        const std::atomic<u64>* watch_epoch{};
        u64 watch_epoch_value{};
        u64 written_gen{};
        u8 overlap_free{};
        u32 copy_slot{};
        std::array<VkDescriptorBufferInfo, 2> info{};
    };
    std::array<std::array<CameraSlotCache, 32>, 8> camera_slot_cache{};
    /// (trace) Camera bank lookups: all, found by snapshot, found by content, new.
    /// Then, of a traced frame's slow lookups: not in the snapshot, no snapshot, under an
    /// inline update, first seen or changed.
    std::array<u64, 8> camera_stats{};
    std::array<u64, 16> bank_matches{}; ///< camera copies made by uniform bank

    /// The headset's images this present writes (VrPresenter's external hand-over).
    struct Headset {
        bool acquired{};
        bool pair{}; ///< false: a flat picture in `content` of the left image
        std::array<VkImage, 2> image{};
        VkExtent2D extent{};
        VkRect2D content{};
    } headset;
    /// Pictures the size of a headset image, [the source is sRGB][eye]: an eye is scaled into
    /// one, which is then copied bit for bit into the runtime's sRGB image (the game's pixels
    /// are display values whatever the format of its target).
    std::array<std::array<vk::Image, 2>, 2> headset_scratch;
    VkExtent2D headset_scratch_extent{};
    std::array<std::array<vk::Image, 2>, 2> headset_wide;
    /// Diagnostic (EDEN_VR_FAKE_HEADSET): images of the replay's own stand in for the headset's,
    /// so the hand-over can be looked at without one (stereo_dbg 4096: screenshots show them).
    /// They are UNORM: a screenshot then reads the values the headset would display.
    std::array<vk::Image, 2> fake_headset;
    bool fake_headset_pair{};
};

} // namespace Vulkan::Nvn
