// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <string>

#include "video_core/vr_camera_override.h"

namespace VideoCommon::VR {

/// Where the VR diagnostics write their files (forward slashes, no trailing one): the directory
/// EDEN_VR_DUMP_DIR names, or "vr-dump" in the emulator's dump directory. It is created.
[[nodiscard]] std::string DumpDir();

inline bool IsGeometryProbeTarget(unsigned width, unsigned height, unsigned colors,
                                  unsigned images, bool has_depth) {
    return colors >= 1 && colors <= 4 && has_depth && images == colors + 1 &&
           width >= 640 && height >= 360 && width <= 4096 && height <= 2400 &&
           std::abs(static_cast<float>(width) / height - 16.0f / 9.0f) <= .02f;
}

// `screen_chain` also admits small screen-proportional levels such as a bloom pyramid.
inline bool IsStereoDependencyTarget(unsigned width, unsigned height, unsigned colors,
                                      unsigned images, bool has_depth,
                                      bool two_color = false, bool screen_chain = false) {
    const bool chain = screen_chain && width >= 32 && height >= 16 && width < 640 &&
                       width * 10 >= height * 16 && width * 10 <= height * 20;
    return (colors <= 1 || (colors == 2 && two_color)) && images != 0 &&
           images == colors + (has_depth ? 1u : 0u) &&
           ((width >= 640 && height >= 360 && width <= 4096 && height <= 2400) ||
            (width == 480 && height == 270) || chain);
}

// Course selection has no 3D scene framebuffer. Its validated fullscreen UI pass must be allowed
// to seed private colour images, or the whole screen falls back to one identical image per eye.
inline bool IsStereoUiBootstrapTarget(unsigned width, unsigned height, unsigned colors,
                                      unsigned images, bool has_depth) {
    return width == 1920 && height == 1080 && colors == 1 && images == 1 && !has_depth;
}

struct GeometryProbeSettings {
    bool enabled{};
    float separation{0.064f}; // diagnostic game units; not a calibrated headset IPD
    CameraOffset mount{};
    EyeFrustum fov{}; // optional synthetic headset frustum for the private eyes
    // Start the eyes at the first draw on the scene target and repeat every replay-safe draw
    // into them, not only camera draws. Otherwise whatever the canonical frame drew before the
    // first camera draw stays in both eyes from the canonical view.
    bool replay_all{true};
    // Mirror deferred canonical attachment clears into each private eye render pass. Without this,
    // later scene passes load the previous eye pass and leave translucent canonical-view leftovers.
    bool replay_clears{true};
    // Copy the canonical attachments before replay. Disable for an A/B that starts each eye from
    // black and cleared depth, proving whether leftover canonical pixels cause ghosting.
    bool canonical_seed{true};
    bool clear_seed_color{}; // diagnostic: preserve the actual depth/stencil seed, clear color only
    // Diagnostic: omit draws whose private eye upload matches the full bank-8 camera layout.
    bool skip_bank8{};
    bool continuous{};
    unsigned live_frame_limit{600}; // 0: run until explicitly disabled or the process exits
    bool replay_postprocess{};
    bool retarget_lens{true};
    bool replay_mask{true};
    bool retarget_sky{true};
    // Diagnostic: run the live path from the fallback frustum without a headset session.
    bool bench{};
    bool reuse_images{true};
    bool retarget_ui{true};
    // Experimental: the guest's own render becomes the left eye and only the right is replayed.
    bool canonical_left{};
    // Experimental: previous-frame cameras describe the render the sampled history came from.
    bool history_camera{};
    // Experimental: replay image-only compute that read the main camera (e.g. froxel volumes).
    bool camera_compute{};
    // Experimental: replay small screen-proportional dependent passes (bloom pyramid).
    bool screen_chain{};
};

// Needs a scene target from the previous frame: pure UI screens keep their two-eye bootstrap.
inline bool UseCanonicalLeft(const GeometryProbeSettings& settings, bool rendering,
                             bool scene_target_seen) {
    return settings.canonical_left && rendering && scene_target_seen;
}

struct GeometryEyePose {
    std::array<float, 4> orientation{0, 0, 0, 1};
    std::array<float, 3> position{};
};

inline EyeFrustum MirrorFrustum(EyeFrustum frustum) {
    const float left = frustum.tangent[0];
    frustum.tangent[0] = -frustum.tangent[1];
    frustum.tangent[1] = -left;
    return frustum;
}

inline bool LiveFrustumsReady(const GeometryProbeSettings& settings,
                              const std::array<EyeFrustum, 2>& headset) {
    return (headset[0].valid && headset[1].valid) || (settings.bench && settings.fov.valid);
}

inline bool ShouldRenderGeometryEyes(const GeometryProbeSettings& settings, bool capturing,
                                     bool headset_ready) {
    return settings.enabled && (capturing || (settings.continuous && headset_ready));
}

inline bool ConsumeLiveFrame(unsigned& remaining) {
    return remaining != 0 && --remaining == 0;
}

class GeometryProbeControl {
public:
    void Set(const GeometryProbeSettings& value) {
        std::scoped_lock lock{mutex};
        settings = value;
    }
    GeometryProbeSettings Snapshot() const {
        std::scoped_lock lock{mutex};
        return settings;
    }
    /// The headset's own per-eye lens frustums. The two eyes are mirror images; rendering and
    /// submitting one shared frustum for both is what stopped the pair from fusing.
    void SetHeadsetFrustums(const std::array<EyeFrustum, 2>& value) {
        std::scoped_lock lock{mutex};
        headset = value;
    }
    std::array<EyeFrustum, 2> HeadsetFrustums() const {
        std::scoped_lock lock{mutex};
        return headset;
    }
    void SetHeadsetPoses(const std::array<GeometryEyePose, 2>& value) {
        std::scoped_lock lock{mutex};
        poses = value;
    }
    std::array<GeometryEyePose, 2> HeadsetPoses() const {
        std::scoped_lock lock{mutex};
        return poses;
    }
    std::atomic<std::uint64_t> live_frames{}, live_missing{}, live_submitted{}, live_guest_frame{};
    std::atomic<std::uint64_t> post_frames{}, post_draws{};
    std::atomic<std::uint64_t> canonical_frames{}, canonical_missing{};
    std::atomic<std::uint64_t> wait_calls{}, wait_us{};
    std::atomic<std::uint64_t> image_reuses{}, image_allocations{}, image_pool_bytes{};
    std::atomic<std::uint64_t> frames{}, draws{}, skipped{}, no_camera{}, seen_capturing{}, seen_active{}, prepare_ok{};

private:
    mutable std::mutex mutex;
    GeometryProbeSettings settings;
    std::array<EyeFrustum, 2> headset{};
    std::array<GeometryEyePose, 2> poses{};
};

inline GeometryProbeControl geometry_probe;

/// Stereo rendering on the NVN replay (renderer_vulkan/nvn/nvn_vr.h): diagnostics and counters.
struct NvnStereoControl {
    /// Which eye the window and its screenshots show: 0 the left (the game's own render), 1 the
    /// right (the eye twin of the presented texture, when it is current).
    std::atomic<int> present_eye{0};
    /// Frames still to be logged pass by pass (stereo_trace).
    std::atomic<int> trace{0};
    /// Experiment switches (stereo_dbg): bit 0 zeroes the left eye's camera copies, bit 1 the
    /// right eye's.
    std::atomic<int> debug{0};
    /// Diagnostic (stereo_show): screenshots show the target of this both-eyes pass of the frame
    /// (1-based, in stereo_trace order; 0: the presented picture), in the eye of `present_eye`.
    std::atomic<int> show{0};
    /// Diagnostic (stereo_stop): the right eye is left as it is after this both-eyes pass of the
    /// frame (0: off); the half-size copy of the scene is still made.
    std::atomic<int> stop{0};
    /// While stereo is on, the replay hands its recording to the GPU every `submit_us`
    /// microseconds, and no sooner than `submit_pass_us` into an open pass (stereo_submit; 0:
    /// the flat policy). A frame is twice the GPU work, so the GPU has to start on it earlier:
    /// measured in one session at the Mario Bros. Circuit start line, 41.6 eye pairs per second
    /// with the flat policy and 46-47 with these.
    std::atomic<int> submit_us{700};
    std::atomic<int> submit_pass_us{1500};
    std::atomic<std::uint64_t> frames{}, pairs{}, eye_passes{}, mono_passes{}, eye_draws{};
    std::atomic<std::uint64_t> seeds{}, invalidations{}, flagged{}, camera_copies{};
    std::atomic<std::uint64_t> eye_dispatches{}, eye_copies{};
    /// Right-eye twins of images nothing used any more, given back by the storage trim.
    std::atomic<std::uint64_t> twins_released{};
    /// Old stereo render-target owners demoted under device memory pressure once idle.
    std::atomic<std::uint64_t> stale_targets_released{};
    /// Camera copies that were the 2D interface's or a menu preview's, put onto the panel.
    std::atomic<std::uint64_t> ui_cameras{};
    /// Stereo is rendered only while the game draws with the camera behind the kart; the title
    /// screen, the menus and the scenes before and after a race go to the headset as the flat
    /// picture the game draws (stereo_raceonly, default on). `race`: what the last frame was.
    std::atomic<bool> race_only{true};
    std::atomic<int> race{0};
    /// Presents whose frame drew with that camera, with other main cameras only, with none.
    std::atomic<std::uint64_t> chase_presents{}, other_presents{}, blank_presents{};
    /// Diagnostic (stereo_refs): the projections of the cameras the last frame was drawn with,
    /// newest first, as {p0, p5, p2, p6, p10, p11}; p0 = 0 where there is none.
    std::mutex refs_mutex;
    std::array<std::array<float, 6>, 4> refs{};
    /// Diagnostic (stereo_refs): perspective projections found in a compact camera bank during
    /// stereo_trace that no eye camera was made for, so that what was drawn with them is the
    /// same in both eyes. `reason` 1: not one of the main camera's projections; 2: the bank is
    /// not the camera's (its view is not rigid, or its view-projection is not their product).
    struct Reject {
        std::array<float, 6> p{};
        std::uint32_t size{};
        int reason{};
        std::uint64_t count{}, frame{};
    };
    std::array<Reject, 12> rejects{};
    /// Frames drawn in stereo for which no main camera was found.
    std::atomic<std::uint64_t> race_blank_presents{};
    /// Pictures handed to the headset flat while stereo was on: the presented image had no
    /// current right-eye twin. flat_trace (stereo_flatwatch): how many of them are still to be
    /// explained in the log, each with a pass-by-pass trace of the frame after it.
    std::atomic<std::uint64_t> race_flat_presents{};
    std::atomic<int> flat_trace{0};
    struct PictureSize {
        std::uint32_t width{}, height{}, low{}, high{};
        std::uint64_t changes{}, height_sum{}, samples{}, missing{};

        void Observe(std::uint32_t w, std::uint32_t h) {
            if (!w || !h) {
                ++missing;
                return;
            }
            if (samples && (w != width || h != height)) {
                ++changes;
            }
            width = w;
            height = h;
            low = low ? (std::min)(low, h) : h;
            high = (std::max)(high, h);
            height_sum += h;
            ++samples;
        }
    };
    std::mutex picture_mutex;
    PictureSize crop_size, scene_size;
    /// stereo_flatwatch also: frames without a main camera while stereo was on that are still
    /// to be described in the log (what they drew and presented, next to the frame before).
    std::atomic<int> blank_trace{0};
    /// Diagnostic: graphics draw binding states compared with the previous draw of the pass.
    std::atomic<std::uint64_t> dbg_draws{}, dbg_same_pipe{}, dbg_same_tex{}, dbg_same_uni{},
        dbg_same_all{};
    std::atomic<std::uint64_t> dbg_pipe_fast{}, dbg_pipe_memo{}, dbg_pipe_new{};
    std::atomic<std::uint64_t> dbg_img_hit{}, dbg_img_build{};
    /// Early fence (stereo_fence; 0: off): during a stereo race, a game wait for a submission's
    /// sync is satisfied once the replay has recorded that submission, as long as all but the last
    /// `early_fence` submissions are complete on the GPU. The game then starts its next submit
    /// while the GPU finishes the tail of this frame. 4 leaves at most the frame being finished
    /// outstanding: the previous frame's present is complete.
    std::atomic<int> early_fence{4};
    std::atomic<std::uint64_t> replayed_seq{0}, early_fence_hits{0};
    /// Experiment (stereo_fence <window> 1): a wait is satisfied once the replay has recorded the
    /// submission of the wait before it, so the game submits its next frame while the replay
    /// still records this one. Timestamp reports of the frame are then not yet previewed.
    std::atomic<int> early_fence_lag{0};
    std::atomic<std::uint64_t> fence_last{0}, fence_prev{0};
    /// Diagnostic (vr_vram_squeeze <MiB>): taken off the device memory budget the replay sees,
    /// to reproduce offline the budget another program (a headset compositor) leaves it.
    std::atomic<std::uint64_t> vram_squeeze_mib{0};
    /// Diagnostic (vr_vram_cap <MiB>): the most device memory budget the replay sees, whatever
    /// Windows grants. Windows moves its grant by over 1 GiB between runs, which a comparison
    /// must not depend on. 0: no cap.
    std::atomic<std::uint64_t> vram_cap_mib{0};
    /// Storage trim under device memory pressure (vr_pressure <reserve %> <idle presents>): the
    /// share of the device budget kept free before the trim counts pressure, and how long a
    /// device-local guest image must have been idle to be shed for it.
    std::atomic<std::uint32_t> pressure_reserve_pct{15}, pressure_idle_presents{60};
    /// Diagnostic (vr_vma_dump): the next heartbeat writes the replay allocator's detailed
    /// statistics (every allocation with its size, usage and kind) to the file named by
    /// EDEN_VR_VMA_DUMP, or vma-dump.json in the working directory.
    std::atomic<int> vma_dump_request{0};
    /// Diagnostic (vr_timeline <0|1>): the frame timeline of EDEN_NX2_NVN_TIMELINE, switched at
    /// run time so a few seconds of one scene can be logged.
    std::atomic<bool> timeline{false};
    /// Sparse texture residency (vr_sparse). same_flight_async: a bind for an image the current
    /// submission already used is handed to the GPU like any other instead of being waited for.
    /// Waiting drains everything the replay has submitted: with a headset's compositor sharing
    /// the GPU that took 20-70 ms a bind, in bursts, wherever a track streams in new ground.
    /// pending_cap: binds in flight before the replay waits for one (upstream: off and 8).
    std::atomic<bool> sparse_same_flight_async{true};
    std::atomic<std::uint32_t> sparse_pending_cap{64};
    /// Pool contents (vr_upload). async: the copy of a pool's bytes into its GPU buffer is
    /// submitted and not waited for; its staging buffer lives until the GPU has finished the
    /// next submission. The wait was for everything the replay had submitted before it: 2-9 ms
    /// a time with a headset's compositor on the GPU, and up to 561 ms. pending_mib: staging
    /// that may be held that way before an upload waits as upstream does (which is: always).
    std::atomic<bool> pool_upload_async{true};
    std::atomic<std::uint32_t> pool_upload_pending_mib{256};
    /// Diagnostic (vr_turbo 0): pauses the GPU clock-boost load of the force-max-clock setting.
    std::atomic<int> turbo_paused{0};
    /// Diagnostic: why the replay did or did not hand a piece of a submission to the GPU early.
    std::atomic<std::uint64_t> es_calls{}, es_cond{}, es_inline{}, es_clears{}, es_time{},
        es_pass{}, es_flat{}, es_pieces{}, es_piece_us{}, es_suspends{};
};
/// Held while the head's eye poses and the camera offset made from them are written (the
/// presenter, once a headset frame) or read (the replay, at a frame's start), so the cameras a
/// frame is rendered with and the poses it is submitted with come from one sample of the head.
inline std::mutex headset_sample_mutex;

inline NvnStereoControl nvn_stereo;

/// Diagnostic (vr_xr): where the hand-over to the headset runtime spends wall time, in
/// microseconds and calls. `*_lock_us` is the wait for the presenter's and the Vulkan queue's
/// mutexes, the rest is the time inside the call. submit_*: the replay's own queue submits.
struct XrTiming {
    std::atomic<std::uint64_t> frames{}, wait_frame_us{}, begin_lock_us{}, begin_us{},
        end_lock_us{}, end_us{}, end_max_us{};
    std::atomic<std::uint64_t> acquires{}, acquire_lock_us{}, acquire_us{}, wait_image_us{},
        wait_image_max_us{};
    std::atomic<std::uint64_t> releases{}, release_lock_us{}, release_us{}, release_max_us{};
    std::atomic<std::uint64_t> submits{}, submit_lock_us{}, submit_us{}, submit_lock_max_us{},
        submit_max_us{};
    /// Sparse residency binds: handed to the GPU, or waited for by the replay because the image
    /// was already used by the submission (same_flight) or too many were pending (full).
    std::atomic<std::uint64_t> sparse_async{}, sparse_same_flight{}, sparse_full{},
        sparse_wait_us{}, sparse_wait_max_us{}, sparse_starved{}, sparse_image_waits{},
        sparse_image_wait_us{};
    /// Other places the replay waits for the GPU to catch up: a segment it needs finished, and
    /// one-off command buffers submitted and waited for at once.
    std::atomic<std::uint64_t> segment_waits{}, segment_wait_us{}, segment_wait_max_us{},
        immediate_waits{}, immediate_wait_us{}, immediate_wait_max_us{};
    /// One-off command buffers submitted and not waited for (pool contents, vr_upload).
    std::atomic<std::uint64_t> deferred_submits{};
    /// The detached hand-over (EDEN_VR_XR_QUEUE): pictures copied into the runtime's images on
    /// the runtime's own queue. handover_us: the whole hand-over (acquire, copy, release);
    /// copy: the copy's submit until the GPU finished it; age: from the replay's release of a
    /// picture to its hand-over; superseded: finished pictures skipped for a newer one;
    /// no_slot: presents that found no free picture slot (not shown).
    std::atomic<std::uint64_t> handovers{}, handover_us{}, handover_max_us{}, handover_copy_us{},
        handover_copy_max_us{}, handover_age_us{}, handover_age_max_us{}, handover_superseded{},
        handover_no_slot{};

    static std::uint64_t Since(std::chrono::steady_clock::time_point from) {
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                              std::chrono::steady_clock::now() - from)
                                              .count());
    }
    static std::uint64_t Between(std::chrono::steady_clock::time_point from,
                                 std::chrono::steady_clock::time_point to) {
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(to - from).count());
    }
    static void Max(std::atomic<std::uint64_t>& max, std::uint64_t value) {
        if (value > max.load(std::memory_order_relaxed)) {
            max.store(value, std::memory_order_relaxed);
        }
    }
};
inline XrTiming xr_timing;

/// Diagnostic (vr_handover_dump): the detached hand-over writes the next picture it gives the
/// runtime, as the runtime's image holds it, to DumpDir().
inline std::atomic<int> handover_dump_request{0};

/// The headset's display refresh rate (vr_refresh, XR_FB_display_refresh_rate). The game makes
/// 60 frames a second: at 72 Hz every sixth headset frame repeats a game frame, at 120 Hz each
/// game frame is shown exactly twice.
struct XrRefresh {
    static constexpr int MAX_RATES = 8;
    std::atomic<bool> supported{false};
    std::array<std::atomic<float>, MAX_RATES> offered{};
    std::atomic<int> offered_count{0};
    std::atomic<float> current{0};
    /// Rate to ask the runtime for, taken by the thread that polls the session. 0: none.
    std::atomic<float> request{0};
    /// The last rate asked for and the runtime's XrResult for it.
    std::atomic<float> requested{0};
    std::atomic<int> result{0};
};
inline XrRefresh xr_refresh;

/// Wakes game threads blocked in a sync wait so they re-check it (see early_fence).
inline std::mutex early_fence_wake_mutex;
inline std::function<void()> early_fence_wake;

} // namespace VideoCommon::VR
