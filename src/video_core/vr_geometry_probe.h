// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "video_core/vr_camera_override.h"

namespace VideoCommon::VR {

inline bool IsGeometryProbeTarget(unsigned width, unsigned height, unsigned colors,
                                  unsigned images, bool has_depth) {
    return colors >= 1 && colors <= 4 && has_depth && images == colors + 1 &&
           width >= 640 && height >= 360 && width <= 4096 && height <= 2400 &&
           std::abs(static_cast<float>(width) / height - 16.0f / 9.0f) <= .02f;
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
    // Diagnostic: omit draws whose private eye upload matches the full bank-8 camera layout.
    bool skip_bank8{};
    bool continuous{};
    unsigned live_frame_limit{600};
    bool replay_postprocess{};
};

struct GeometryEyePose {
    std::array<float, 4> orientation{0, 0, 0, 1};
    std::array<float, 3> position{};
};

inline bool ShouldRenderGeometryEyes(const GeometryProbeSettings& settings, bool capturing,
                                     bool headset_ready) {
    return settings.enabled && (capturing || (settings.continuous && headset_ready));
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
    std::atomic<std::uint64_t> frames{}, draws{}, skipped{}, no_camera{}, seen_capturing{}, seen_active{}, prepare_ok{};

private:
    mutable std::mutex mutex;
    GeometryProbeSettings settings;
    std::array<EyeFrustum, 2> headset{};
    std::array<GeometryEyePose, 2> poses{};
};

inline GeometryProbeControl geometry_probe;

} // namespace VideoCommon::VR
