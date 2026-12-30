// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <span>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace VideoCommon::VR {

using Matrix = std::array<float, 16>;

inline constexpr float UiPanelDistance = 2.0f;
inline constexpr float UiPanelHalfWidth = .8f * UiPanelDistance;
inline constexpr float UiPanelHalfHeight = .45f * UiPanelDistance;

inline Matrix Identity() {
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

inline Matrix Multiply(const Matrix& a, const Matrix& b) {
    Matrix result{};
    for (size_t row = 0; row < 4; ++row) {
        for (size_t col = 0; col < 4; ++col) {
            for (size_t k = 0; k < 4; ++k) {
                result[row * 4 + col] += a[row * 4 + k] * b[k * 4 + col];
            }
        }
    }
    return result;
}

inline Matrix RigidInverse(const Matrix& a) {
    Matrix result = Identity();
    for (size_t row = 0; row < 3; ++row) {
        for (size_t col = 0; col < 3; ++col) {
            result[row * 4 + col] = a[col * 4 + row];
            result[row * 4 + 3] -= a[col * 4 + row] * a[col * 4 + 3];
        }
    }
    return result;
}

// A headset eye's frustum, as tangents of the OpenXR angles. Applied to a private copy of the
// game's projection the way Wiicompiled VR does it: replace only the four frustum terms and keep
// the game's depth rows, so its near/far mapping and depth test stay valid.
struct EyeFrustum {
    std::array<float, 4> tangent{}; // left, right, up, down
    bool valid{};
    bool operator==(const EyeFrustum&) const = default;
};

struct CameraOffset {
    float yaw{}, pitch{}, roll{}; // radians; positive yaw looks right
    float right{}, up{}, forward{}; // game units, relative to the unmodified camera
    // Optional rigid head/eye transform applied after the mount above, in the mounted camera's
    // space (X right, Y up, Z back, translation in game units), e.g. a tracked headset eye.
    bool has_head{};
    Matrix head{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    // Per-eye asymmetric projection terms. Rendering both eyes with the game's own symmetric
    // lens is why they previously looked like the same view.
    EyeFrustum frustum{};
    bool operator==(const CameraOffset&) const = default;
};

inline Matrix LocalTransform(const CameraOffset& offset) {
    const float cy = std::cos(offset.yaw), sy = std::sin(offset.yaw);
    const float cp = std::cos(offset.pitch), sp = std::sin(offset.pitch);
    const float cr = std::cos(offset.roll), sr = std::sin(offset.roll);
    const Matrix yaw{cy, 0, -sy, 0, 0, 1, 0, 0, sy, 0, cy, 0, 0, 0, 0, 1};
    const Matrix pitch{1, 0, 0, 0, 0, cp, -sp, 0, 0, sp, cp, 0, 0, 0, 0, 1};
    const Matrix roll{cr, -sr, 0, 0, sr, cr, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    Matrix result = Multiply(Multiply(yaw, pitch), roll);
    result[3] = offset.right;
    result[7] = offset.up;
    result[11] = -offset.forward; // view space looks along -Z
    return offset.has_head ? Multiply(result, offset.head) : result;
}

// General 4x4 inverse in double precision; returns false when singular.
inline bool Invert(const Matrix& in, std::array<double, 16>& out) {
    std::array<double, 16> a{};
    for (size_t i = 0; i < 16; ++i) {
        a[i] = in[i];
    }
    std::array<double, 16> inv{};
    inv = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    for (size_t col = 0; col < 4; ++col) {
        size_t pivot = col;
        for (size_t row = col + 1; row < 4; ++row) {
            if (std::abs(a[row * 4 + col]) > std::abs(a[pivot * 4 + col])) {
                pivot = row;
            }
        }
        if (std::abs(a[pivot * 4 + col]) < 1e-12) {
            return false;
        }
        for (size_t k = 0; k < 4; ++k) {
            std::swap(a[col * 4 + k], a[pivot * 4 + k]);
            std::swap(inv[col * 4 + k], inv[pivot * 4 + k]);
        }
        const double scale = 1.0 / a[col * 4 + col];
        for (size_t k = 0; k < 4; ++k) {
            a[col * 4 + k] *= scale;
            inv[col * 4 + k] *= scale;
        }
        for (size_t row = 0; row < 4; ++row) {
            if (row == col) {
                continue;
            }
            const double factor = a[row * 4 + col];
            for (size_t k = 0; k < 4; ++k) {
                a[row * 4 + k] -= factor * a[col * 4 + k];
                inv[row * 4 + k] -= factor * inv[col * 4 + k];
            }
        }
    }
    out = inv;
    return true;
}

// Per-object model-view-projection matrices (VP * model) baked with the game camera. A block is
// one exactly when inverse(VP) * block is affine; it is then rebuilt as new VP * model.
inline size_t RetargetObjectMatrices(std::span<std::uint8_t> bytes, size_t begin,
                                     const Matrix& old_vp, const Matrix& new_vp,
                                     const Matrix& old_previous_vp,
                                     const Matrix& new_previous_vp, bool have_previous) {
    std::array<double, 16> inverse_vp{}, inverse_previous_vp{};
    if (!Invert(old_vp, inverse_vp)) {
        return 0;
    }
    have_previous = have_previous && Invert(old_previous_vp, inverse_previous_vp);
    const auto retarget = [](const std::array<double, 16>& inverse, const Matrix& block,
                             const Matrix& target, Matrix& out) {
        std::array<double, 16> model{};
        for (size_t row = 0; row < 4; ++row) {
            for (size_t col = 0; col < 4; ++col) {
                double sum = 0;
                for (size_t k = 0; k < 4; ++k) {
                    sum += inverse[row * 4 + k] * block[k * 4 + col];
                }
                model[row * 4 + col] = sum;
            }
        }
        const double tolerance = 2e-3 * (1.0 + std::abs(model[3]) * 1e-4 +
                                         std::abs(model[7]) * 1e-4 + std::abs(model[11]) * 1e-4);
        if (std::abs(model[12]) > tolerance || std::abs(model[13]) > tolerance ||
            std::abs(model[14]) > tolerance || std::abs(model[15] - 1.0) > tolerance) {
            return false;
        }
        model[12] = model[13] = model[14] = 0;
        model[15] = 1;
        for (size_t row = 0; row < 4; ++row) {
            for (size_t col = 0; col < 4; ++col) {
                double sum = 0;
                for (size_t k = 0; k < 4; ++k) {
                    sum += static_cast<double>(target[row * 4 + k]) * model[k * 4 + col];
                }
                out[row * 4 + col] = static_cast<float>(sum);
            }
        }
        return true;
    };
    size_t count = 0;
    for (size_t at = begin; at + 64 <= bytes.size();) {
        Matrix block;
        std::memcpy(block.data(), bytes.data() + at, 64);
        bool finite = true, zero = true;
        for (float value : block) {
            finite = finite && std::isfinite(value);
            zero = zero && value == 0.0f;
        }
        Matrix out;
        if (finite && !zero &&
            (retarget(inverse_vp, block, new_vp, out) ||
             (have_previous && retarget(inverse_previous_vp, block, new_previous_vp, out)))) {
            std::memcpy(bytes.data() + at, out.data(), 64);
            ++count;
            at += 64;
        } else {
            at += 16;
        }
    }
    return count;
}

inline bool IsRigidView(const Matrix& view) {
    for (float value : view) {
        if (!std::isfinite(value) || std::abs(value) > 1.0e7f) {
            return false;
        }
    }
    for (size_t row = 0; row < 3; ++row) {
        for (size_t other = row; other < 3; ++other) {
            float dot = 0;
            for (size_t col = 0; col < 3; ++col) {
                dot += view[row * 4 + col] * view[other * 4 + col];
            }
            if (std::abs(dot - (row == other ? 1.0f : 0.0f)) > 0.002f) {
                return false;
            }
        }
    }
    return std::abs(view[12]) < 0.0001f && std::abs(view[13]) < 0.0001f &&
           std::abs(view[14]) < 0.0001f && std::abs(view[15] - 1) < 0.0001f;
}

inline bool HasChaseLensShift(const Matrix& projection) {
    return projection[6] <= -.15f && projection[6] >= -.25f;
}

// The game's look-behind camera is in use: like the camera behind the kart it steps through
// intermediate near planes, but it has no lens shift to be known by (vr_look_around.h).
inline std::atomic<bool> look_behind_camera{};

inline bool IsMainCameraProjection(const Matrix& projection, bool driving) {
    for (float value : projection) {
        if (!std::isfinite(value)) {
            return false;
        }
    }
    // The main camera is 16:9 perspective, not the square minimap/reflection camera or an
    // orthographic shadow/UI camera. Zoom and boosts may change both focal lengths.
    if (projection[0] < .3f || projection[0] > 3.0f ||
        std::abs(projection[5] / projection[0] - 16.0f / 9.0f) > .005f ||
        std::abs(projection[2]) > .02f || std::abs(projection[6]) > .5f ||
        projection[10] > -.999f || projection[10] < -1.02f) {
        return false;
    }
    const Matrix shape{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0};
    for (size_t i : {1U, 3U, 4U, 7U, 8U, 9U, 12U, 13U, 14U, 15U}) {
        if (std::abs(projection[i] - shape[i]) > .0001f) {
            return false;
        }
    }
    // The chase camera also steps through intermediate near planes during a race.
    // Keep the stricter test for other 16:9 cameras, including menu previews.
    const float near_plane = projection[11] / (projection[10] - 1.0f);
    return std::abs(near_plane - .1f) < .002f || std::abs(near_plane - .2f) < .004f ||
           std::abs(near_plane - 1.0f) < .01f ||
           ((driving || HasChaseLensShift(projection)) && near_plane >= .1f &&
            near_plane <= 1.0f);
}

inline bool IsMainCameraProjection(const Matrix& projection) {
    return IsMainCameraProjection(projection, look_behind_camera.load(std::memory_order_relaxed));
}

// MKW's camera behind the kart, and no other of its cameras, is drawn with its lens shifted down
// (p6 = -0.18), which puts the kart below the middle of the screen. The cameras of the title
// screen, the menus' backdrops and previews, the fly-over before a race and the scenes after it
// have none; while the fly-over turns into the driving camera the shift grows from 0. Field of
// view (it widens with speed) and near plane (0.1 to 1) vary while driving, the shift does not.
inline bool IsChaseProjection(const Matrix& projection) {
    return HasChaseLensShift(projection) && IsMainCameraProjection(projection);
}

inline std::array<float, 4> CameraFieldOfView(const Matrix& projection) {
    // Angles left, right, up, down in radians, matching OpenXR's convention.
    return {std::atan((projection[2] - 1.0f) / projection[0]),
            std::atan((projection[2] + 1.0f) / projection[0]),
            std::atan((projection[6] + 1.0f) / projection[5]),
            std::atan((projection[6] - 1.0f) / projection[5])};
}

inline bool ProjectionTerms(const EyeFrustum& frustum, std::array<float, 4>& terms) {
    if (!frustum.valid) {
        return false;
    }
    const float left = frustum.tangent[0], right = frustum.tangent[1];
    const float up = frustum.tangent[2], down = frustum.tangent[3];
    for (float value : {left, right, up, down}) {
        if (!std::isfinite(value) || std::abs(value) >= 1.55f) {
            return false;
        }
    }
    if (right - left <= 0.02f || up - down <= 0.02f) {
        return false;
    }
    terms = {2 / (right - left), (right + left) / (right - left),
             2 / (up - down), (up + down) / (up - down)};
    return true;
}

/// Keeps the depth row and every off-axis zero of the game's projection.
inline bool ComposeEyeProjection(const Matrix& base, const EyeFrustum& frustum, Matrix& out) {
    std::array<float, 4> terms{};
    if (!ProjectionTerms(frustum, terms)) {
        return false;
    }
    out = base;
    out[0] = terms[0];
    out[2] = terms[1];
    out[5] = terms[2];
    out[6] = terms[3];
    return true;
}

inline bool InvertMatrix4(const Matrix& in, Matrix& out) {
    std::array<double, 16> inverse{};
    if (!Invert(in, inverse)) {
        return false;
    }
    for (size_t i = 0; i < 16; ++i) {
        out[i] = static_cast<float>(inverse[i]);
        if (!std::isfinite(out[i])) {
            return false;
        }
    }
    return true;
}

// Character/vehicle selection renders its preview models with this exact camera. It is a menu
// preview, not the driver's world camera: applying the driver translation gives the model extreme
// disparity. Map its original NDC onto the same nominal 2 m panel as the 2D interface instead.
inline bool IsMenuPreviewProjection(const Matrix& p) {
    return IsMainCameraProjection(p) && std::abs(p[0] - 2.0992775f) < 1e-4f &&
           std::abs(p[5] - 3.7320509f) < 1e-4f && std::abs(p[2]) < 1e-5f &&
           std::abs(p[6]) < 1e-5f && std::abs(p[10] + 1.00002f) < 1e-5f &&
           std::abs(p[11] + .200002f) < 1e-5f;
}

inline bool ComposePanelProjection(const Matrix& original, const EyeFrustum& frustum,
                                   float eye_x, Matrix& out) {
    std::array<float, 4> p;
    if (!frustum.valid || !std::isfinite(eye_x) || !ProjectionTerms(frustum, p)) {
        return false;
    }
    Matrix remap = Identity();
    remap[0] = p[0] * UiPanelHalfWidth / UiPanelDistance;
    remap[5] = p[2] * UiPanelHalfHeight / UiPanelDistance;
    remap[3] = -p[1] - p[0] * eye_x / UiPanelDistance;
    remap[7] = -p[3];
    out = Multiply(remap, original);
    return true;
}

// Only the two MKW 1.0 camera-bank layouts established by frame captures are accepted.
// This changes a private uniform-stream copy, never guest or cached GPU memory.
// Large compact banks also carry the previous frame's camera block (view 0x150, VP 0x180,
// projection 0x1c0, camera 0x200) for motion vectors. It gets `previous_offset`, the offset the
// previous frame was rendered with: in frame-sequential stereo that is the other eye.
// A non-null panel_eye_x selects the strictly validated menu-preview mapping above.
// With a previous_offset, previous_frustum is the lens the history was rendered with (null or
// invalid: the game's own); otherwise the history takes the current offset and frustum.
inline bool TransformCameraBank(std::span<std::uint8_t> bytes, unsigned bank,
                                const CameraOffset& offset,
                                const CameraOffset* previous_offset = nullptr,
                                const EyeFrustum* frustum = nullptr,
                                bool retarget_lens = true,
                                const float* panel_eye_x = nullptr,
                                const EyeFrustum* previous_frustum = nullptr) {
    const bool compact = bank == 4;
    if ((!compact && bank != 8) || bytes.size() < (compact ? 0xb0U : 0xc0U)) {
        return false;
    }
    const size_t projection_offset = compact ? 0x70 : 0x40;
    const size_t vp_offset = compact ? 0x30 : 0x80;
    Matrix view = Identity(), projection{}, old_vp{};
    std::memcpy(view.data(), bytes.data(), compact ? 48 : 64);
    std::memcpy(projection.data(), bytes.data() + projection_offset, 64);
    std::memcpy(old_vp.data(), bytes.data() + vp_offset, 64);
    if (!IsRigidView(view)) {
        return false;
    }
    if (!IsMainCameraProjection(projection) ||
        (panel_eye_x != nullptr && !IsMenuPreviewProjection(projection))) {
        return false;
    }
    const bool panel = panel_eye_x != nullptr;
    const Matrix calculated_vp = Multiply(projection, view);
    for (size_t i = 0; i < 16; ++i) {
        if (!std::isfinite(old_vp[i]) ||
            std::abs(old_vp[i] - calculated_vp[i]) > 0.01f + std::abs(old_vp[i]) * 0.003f) {
            return false;
        }
    }
    const Matrix camera = panel ? RigidInverse(view)
                                : Multiply(RigidInverse(view), LocalTransform(offset));
    const Matrix new_view = panel ? view : RigidInverse(camera);
    Matrix eye_projection = projection;
    Matrix inverse_eye_projection;
    const bool use_frustum = frustum != nullptr && frustum->valid;
    if (use_frustum &&
        (!(panel ? ComposePanelProjection(projection, *frustum, *panel_eye_x, eye_projection)
                 : ComposeEyeProjection(projection, *frustum, eye_projection)) ||
         !InvertMatrix4(eye_projection, inverse_eye_projection))) {
        return false;
    }
    if (panel && !use_frustum) {
        return false;
    }
    const Matrix new_vp = Multiply(eye_projection, new_view);
    std::memcpy(bytes.data(), new_view.data(), compact ? 48 : 64);
    std::memcpy(bytes.data() + vp_offset, new_vp.data(), 64);
    if (use_frustum) {
        std::memcpy(bytes.data() + projection_offset, eye_projection.data(), 64);
    }
    const auto store = [&](size_t at, const void* data, size_t count) {
        if (at + count <= bytes.size()) {
            std::memcpy(bytes.data() + at, data, count);
        }
    };
    if (compact) {
        store(0xb0, camera.data(), 48);
        if (use_frustum && retarget_lens && !panel && bytes.size() >= 0x120) {
            // Captured MKW bank 4 duplicates its lens here. Position-reconstruction shaders
            // multiply NDC by these reciprocals, independently of the projection matrix.
            std::array<float, 5> lens{};
            std::memcpy(lens.data(), bytes.data() + 0x10c, sizeof(lens));
            const std::array expected{projection[0], 1.0f / projection[0],
                1.0f / projection[5], 2.0f * std::atan(1.0f / projection[5]), projection[5]};
            bool matches = true;
            for (size_t i = 0; i < lens.size(); ++i) {
                matches = matches && std::isfinite(lens[i]) &&
                          std::abs(lens[i] - expected[i]) < 1e-4f;
            }
            if (matches) {
                const std::array replacement{eye_projection[0], 1.0f / eye_projection[0],
                    1.0f / eye_projection[5], 2.0f * std::atan(1.0f / eye_projection[5]),
                    eye_projection[5]};
                std::memcpy(bytes.data() + 0x10c, replacement.data(), sizeof(replacement));
            }
        }
        if (bytes.size() >= 0x230) {
            Matrix previous_view = Identity(), previous_projection{}, old_previous_vp{};
            std::memcpy(previous_view.data(), bytes.data() + 0x150, 48);
            std::memcpy(previous_projection.data(), bytes.data() + 0x1c0, 64);
            std::memcpy(old_previous_vp.data(), bytes.data() + 0x180, 64);
            Matrix new_previous_vp = old_previous_vp;
            const bool have_previous = IsRigidView(previous_view);
            const EyeFrustum* history_frustum =
                previous_offset != nullptr ? previous_frustum : frustum;
            const bool history_lens = history_frustum != nullptr && history_frustum->valid;
            if (have_previous) {
                const Matrix previous_camera = panel ? RigidInverse(previous_view) : Multiply(
                    RigidInverse(previous_view),
                    LocalTransform(previous_offset != nullptr ? *previous_offset : offset));
                const Matrix new_previous_view = panel ? previous_view : RigidInverse(previous_camera);
                Matrix previous_eye_projection = previous_projection;
                if (history_lens) {
                    Matrix inverse_previous_projection;
                    if (!(panel ? ComposePanelProjection(previous_projection, *history_frustum,
                                                         *panel_eye_x, previous_eye_projection)
                                : ComposeEyeProjection(previous_projection, *history_frustum,
                                                       previous_eye_projection)) ||
                        !InvertMatrix4(previous_eye_projection, inverse_previous_projection)) {
                        return false;
                    }
                }
                new_previous_vp = Multiply(previous_eye_projection, new_previous_view);
                std::memcpy(bytes.data() + 0x150, new_previous_view.data(), 48);
                std::memcpy(bytes.data() + 0x180, new_previous_vp.data(), 64);
                if (history_lens) {
                    std::memcpy(bytes.data() + 0x1c0, previous_eye_projection.data(), 64);
                }
                std::memcpy(bytes.data() + 0x200, previous_camera.data(), 48);
            }
            // Later blocks also contain other cameras' matrices. Do not infer their role from
            // inverse(VP) * matrix being affine: that is insufficient to identify a camera.
        }
    } else {
        store(0xc0, camera.data(), 64);
        if (bytes.size() >= 0x180) {
            Matrix inverse_projection = inverse_eye_projection;
            if (use_frustum) {
                store(0x100, inverse_projection.data(), 64);
            } else {
                std::memcpy(inverse_projection.data(), bytes.data() + 0x100, 64);
            }
            const Matrix inverse_vp = Multiply(camera, inverse_projection);
            store(0x140, inverse_vp.data(), 64);
        }
        Matrix rotation = camera;
        rotation[3] = rotation[7] = rotation[11] = 0;
        store(0x180, rotation.data(), 64);
        const std::array<float, 4> back{camera[2], camera[6], camera[10], 0};
        const std::array<float, 3> position{camera[3], camera[7], camera[11]};
        store(0x1c0, back.data(), 16);
        store(0x1d0, position.data(), 12);
    }
    return true;
}

inline bool TransformScreenLensBank(std::span<std::uint8_t> bytes, const Matrix& original,
                                    const EyeFrustum& frustum) {
    Matrix projected{};
    if (bytes.size() < 0x3e10 || !IsMainCameraProjection(original) ||
        !ComposeEyeProjection(original, frustum, projected)) {
        return false;
    }
    std::array<float, 4> centre{};
    std::array<float, 2> inverse_extent{};
    std::memcpy(centre.data(), bytes.data() + 0x3e00, sizeof(centre));
    std::memcpy(inverse_extent.data(), bytes.data() + 0x3dd0, sizeof(inverse_extent));
    for (float value : centre) {
        if (!std::isfinite(value)) {
            return false;
        }
    }
    if (!(inverse_extent[0] > 0 && inverse_extent[0] < 1) ||
        !(inverse_extent[1] > 0 && inverse_extent[1] < 1) ||
        std::abs(inverse_extent[1] / inverse_extent[0] - 16.0f / 9.0f) > .02f ||
        std::abs(centre[0] - original[2] * .5f) > 1e-5f ||
        std::abs(centre[1] - original[6] * .5f) > 1e-5f ||
        std::abs(centre[2] - .5f) > 1e-5f || std::abs(centre[3]) > 1e-5f) {
        return false;
    }
    // Native reconstruction adds these to UV before 2*UV-1, then uses bank 4's 1/fx,1/fy.
    const std::array replacement{projected[2] * .5f, projected[6] * .5f};
    std::memcpy(bytes.data() + 0x3e00, replacement.data(), sizeof(replacement));
    return true;
}

// MKW sky/atmosphere draws rebuild view rays per pixel from an inverse main-camera projection
// followed directly by the 3x4 camera-to-world matrix (bank 4 at 0x00/0x40, bank 3 at
// 0xe0/0x120). Each such pair gets the eye's inverse projection and camera.
inline size_t TransformInverseCameraBlocks(std::span<std::uint8_t> bytes,
                                           const CameraOffset& offset,
                                           const EyeFrustum* frustum = nullptr) {
    size_t count = 0;
    const auto load = [&](size_t offset) {
        float value;
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    };
    for (size_t at = 0; at + 0x70 <= bytes.size();) {
        // A perspective inverse has nine structural zeros and row 2 ending in -1. Reject the
        // many unrelated aligned blocks before copying or attempting a general inverse.
        bool inverse_shape =
            load(at) > 0 && load(at + 5 * 4) > 0 && std::abs(load(at + 11 * 4) + 1) < 1e-5f;
        if (inverse_shape) {
            for (size_t i : {1u, 2u, 4u, 6u, 8u, 9u, 10u, 12u, 13u}) {
                inverse_shape = inverse_shape && std::abs(load(at + i * 4)) < 1e-6f;
            }
        }
        if (!inverse_shape) {
            at += 16;
            continue;
        }
        Matrix inverse_projection, projection, camera = Identity();
        std::memcpy(inverse_projection.data(), bytes.data() + at, 64);
        std::memcpy(camera.data(), bytes.data() + at + 0x40, 48);
        if (!InvertMatrix4(inverse_projection, projection) ||
            !IsMainCameraProjection(projection) || !IsRigidView(camera)) {
            at += 16;
            continue;
        }
        Matrix eye_inverse_projection = inverse_projection;
        if (frustum != nullptr && frustum->valid) {
            Matrix eye_projection;
            if (!ComposeEyeProjection(projection, *frustum, eye_projection) ||
                !InvertMatrix4(eye_projection, eye_inverse_projection)) {
                return count;
            }
        }
        const Matrix eye_camera = Multiply(camera, LocalTransform(offset));
        std::memcpy(bytes.data() + at, eye_inverse_projection.data(), 64);
        std::memcpy(bytes.data() + at + 0x40, eye_camera.data(), 48);
        ++count;
        at += 0x70;
    }
    return count;
}

// The frame's original main camera, from the last validated bank-4 upload.
struct CameraReference {
    Matrix view = Identity();
    Matrix projection{};
    bool valid{};
    bool operator==(const CameraReference&) const = default;
};

// Other passes (effects, shadow mask, sun, fog) carry copies of the main camera in their own
// layouts. A 16-byte aligned block equal to one of the reference camera's forms is replaced with
// the same form of the eye camera: view, camera-to-world (3x4 rows suffice for these two),
// projection, view-projection, their inverses, and the transposed 4x4 forms.
struct CameraForm {
    Matrix from, to;
    size_t rows;
};

inline std::vector<CameraForm> BuildCameraForms(std::span<const CameraReference> references,
                                               const CameraOffset& offset,
                                               const EyeFrustum* frustum) {
    const auto transpose = [](const Matrix& m) {
        Matrix t;
        for (size_t row = 0; row < 4; ++row) {
            for (size_t col = 0; col < 4; ++col) {
                t[col * 4 + row] = m[row * 4 + col];
            }
        }
        return t;
    };
    // A frame can draw with several main cameras that differ only in depth range; all forms are
    // matched in one pass so a replaced block is never matched again by another reference.
    std::vector<CameraForm> forms;
    forms.reserve(references.size() * 13);
    for (const CameraReference& reference : references) {
        if (!reference.valid) {
            continue;
        }
        const Matrix camera = RigidInverse(reference.view);
        const Matrix eye_camera = Multiply(camera, LocalTransform(offset));
        const Matrix eye_view = RigidInverse(eye_camera);
        Matrix eye_projection = reference.projection;
        if (frustum != nullptr && frustum->valid &&
            !ComposeEyeProjection(reference.projection, *frustum, eye_projection)) {
            continue;
        }
        Matrix inverse_projection, eye_inverse_projection;
        if (!InvertMatrix4(reference.projection, inverse_projection) ||
            !InvertMatrix4(eye_projection, eye_inverse_projection)) {
            continue;
        }
        const size_t first = forms.size();
        forms.push_back({reference.view, eye_view, 3});
        forms.push_back({camera, eye_camera, 3});
        forms.push_back({reference.projection, eye_projection, 4});
        forms.push_back({Multiply(reference.projection, reference.view),
                         Multiply(eye_projection, eye_view), 4});
        forms.push_back({inverse_projection, eye_inverse_projection, 4});
        forms.push_back({Multiply(camera, inverse_projection),
                         Multiply(eye_camera, eye_inverse_projection), 4});
        // Screen UV (origin top-left) and view depth to world, as MKW's half-resolution shadow
        // receivers hold it: [R * A | camera position], A mapping UV to the view-space ray.
        const auto uv_to_world = [](const Matrix& c, const Matrix& p) {
            const float a00 = -2.0f / p[0], a02 = (1.0f - p[2]) / p[0];
            const float a11 = 2.0f / p[5], a12 = -(1.0f + p[6]) / p[5];
            Matrix m = Identity();
            for (size_t row = 0; row < 3; ++row) {
                m[row * 4] = c[row * 4] * a00;
                m[row * 4 + 1] = c[row * 4 + 1] * a11;
                m[row * 4 + 2] = c[row * 4] * a02 + c[row * 4 + 1] * a12 + c[row * 4 + 2];
                m[row * 4 + 3] = c[row * 4 + 3];
            }
            return m;
        };
        const size_t single = forms.size();
        for (size_t i = first; i < single; ++i) {
            forms.push_back({transpose(forms[i].from), transpose(forms[i].to), 4});
        }
        forms.push_back({uv_to_world(camera, reference.projection),
                         uv_to_world(eye_camera, eye_projection), 3});
    }
    return forms;
}

inline size_t TransformCameraForms(std::span<std::uint8_t> bytes,
                                   std::span<const CameraReference> references,
                                   const CameraOffset& offset, const EyeFrustum* frustum) {
    if (bytes.size() < 48) {
        return 0;
    }
    struct Cache {
        std::vector<CameraReference> references;
        CameraOffset offset;
        EyeFrustum frustum;
        std::vector<CameraForm> forms;
        /// The values a block's first float can have for any form to match it, as sorted
        /// disjoint ranges (each a little wider than the comparison's tolerance).
        std::vector<float> first_low, first_high;
        /// The eye's view of a point of the game's view space: the inverse of the eye's local
        /// transform (see the placements below).
        Matrix placement = Identity();
        bool valid{};
    };
    // Draws alternate left/right, while the frame camera/eye poses stay fixed. Cache only the
    // derived forms (never guest bank bytes), invalidating on any camera, pose or lens change.
    static thread_local std::array<Cache, 2> caches;
    static thread_local size_t next{};
    const EyeFrustum lens = frustum ? *frustum : EyeFrustum{};
    auto found = std::ranges::find_if(caches, [&](const Cache& c) {
        return c.valid && c.offset == offset && c.frustum == lens &&
               std::ranges::equal(c.references, references);
    });
    if (found == caches.end()) {
        found = caches.begin() + next;
        next = (next + 1) % caches.size();
        found->references.assign(references.begin(), references.end());
        found->offset = offset;
        found->frustum = lens;
        found->forms = BuildCameraForms(references, offset, frustum);
        found->placement = RigidInverse(LocalTransform(offset));
        std::vector<std::pair<float, float>> ranges;
        ranges.reserve(found->forms.size());
        for (const CameraForm& form : found->forms) {
            const float expected = form.from[0];
            if (!std::isfinite(expected)) {
                continue; // no finite value is close to it
            }
            const float slack = 1.01e-4f * (1.0f + std::abs(expected)) + 1e-30f;
            ranges.emplace_back(expected - slack, expected + slack);
        }
        std::ranges::sort(ranges);
        found->first_low.clear();
        found->first_high.clear();
        for (const auto& [low, high] : ranges) {
            if (!found->first_high.empty() && low <= found->first_high.back()) {
                found->first_high.back() = (std::max)(found->first_high.back(), high);
            } else {
                found->first_low.push_back(low);
                found->first_high.push_back(high);
            }
        }
        found->valid = true;
    }
    const auto& forms = found->forms;
    if (forms.empty()) {
        return 0;
    }
    const auto close = [](float value, float expected) {
        return std::isfinite(value) &&
               std::abs(value - expected) <= 1e-4f * (1.0f + std::abs(expected));
    };
    const std::vector<float>& first_low = found->first_low;
    const std::vector<float>& first_high = found->first_high;
    size_t count = 0;
    for (size_t at = 0; at + 48 <= bytes.size();) {
        size_t matched_rows = 0;
        // Almost no aligned block matches. Rejecting on the first float, which the full
        // comparison checks first anyway, avoids copying every block once per form; one search
        // of the ranges that float can lie in rejects it for all the forms at once (a draw's own
        // uniforms are scanned for every eye of every frame).
        float first;
        std::memcpy(&first, bytes.data() + at, sizeof(first));
        const auto range = std::upper_bound(first_low.begin(), first_low.end(), first);
        if (range == first_low.begin() ||
            !(first <= first_high[static_cast<size_t>(range - first_low.begin()) - 1])) {
            at += 16; // (a NaN compares false with every bound and ends here too)
            continue;
        }
        for (const CameraForm& form : forms) {
            const size_t length = form.rows * 16;
            if (at + length > bytes.size() || !close(first, form.from[0])) {
                continue;
            }
            std::array<float, 16> block{};
            std::memcpy(block.data(), bytes.data() + at, length);
            bool equal = true;
            for (size_t i = 1; equal && i < form.rows * 4; ++i) {
                equal = close(block[i], form.from[i]);
            }
            if (equal) {
                std::memcpy(bytes.data() + at, form.to.data(), length);
                matched_rows = form.rows;
                break;
            }
        }
        if (matched_rows == 0) {
            // A placement: three rows with a reference view's rotation and another translation,
            // the game's view of something it has placed itself (view x model, the model a
            // translation). MKW gives its light volumes to their pass like this (bank 4, 0x60
            // bytes a volume; see TransformLightVolumeCamera), and the pass compares the depths
            // it gets through them with the eye's own depth: left as they are, a volume is cut
            // off by the scene where it would be for the game's camera. In the eye's view the
            // same thing is at (eye view x camera) x block.
            std::array<float, 12> block;
            std::memcpy(block.data(), bytes.data() + at, sizeof(block));
            for (const CameraReference& reference : found->references) {
                if (!reference.valid) {
                    continue;
                }
                bool rotation = true;
                for (const size_t i : {0u, 1u, 2u, 4u, 5u, 6u, 8u, 9u, 10u}) {
                    rotation = rotation && close(block[i], reference.view[i]);
                }
                // (A block with no translation turns directions; one with the view's own is the
                // view, a form above when the whole of it matches.)
                if (!rotation || !std::isfinite(block[3]) || !std::isfinite(block[7]) ||
                    !std::isfinite(block[11]) ||
                    (block[3] == 0 && block[7] == 0 && block[11] == 0)) {
                    continue;
                }
                Matrix placed = Identity();
                std::memcpy(placed.data(), block.data(), sizeof(block));
                const Matrix eye_placed = Multiply(found->placement, placed);
                std::memcpy(bytes.data() + at, eye_placed.data(), sizeof(block));
                matched_rows = 3;
                break;
            }
        }
        if (matched_rows != 0) {
            ++count;
            at += matched_rows * 16;
        } else {
            at += 16;
        }
    }
    return count;
}

// MKW's shadow-mask draw (bank 3, 0x280) rebuilds view positions from its own copy of the lens:
// a 16-byte block {centre x, centre y, 1/fx, 1/fy}, centre zero for the symmetric game lens.
// Vertex shader c0cebee7ecc43358 computes ray.x = -NDC.x * block.z - block.x (and y
// likewise); its centre is in tangent units, not NDC or UV. Require the matching camera too.
inline std::atomic<bool> shadow_mask_lens{true};

inline bool TransformShadowMaskLens(std::span<std::uint8_t> bytes,
                                    std::span<const CameraReference> references,
                                    const EyeFrustum& frustum) {
    if (bytes.size() < 0x290 || !frustum.valid) {
        return false;
    }
    std::array<float, 4> block;
    Matrix original_camera = Identity();
    std::memcpy(block.data(), bytes.data() + 0x280, sizeof(block));
    std::memcpy(original_camera.data(), bytes.data() + 0x1e0, 48);
    for (float v : block) {
        if (!std::isfinite(v)) {
            return false;
        }
    }
    for (const CameraReference& reference : references) {
        Matrix eye;
        if (!reference.valid || !IsMainCameraProjection(reference.projection) ||
            std::abs(block[0] - reference.projection[2] / reference.projection[0]) > 2e-5f ||
            std::abs(block[1] - reference.projection[6] / reference.projection[5]) > 2e-5f ||
            std::abs(block[2] * reference.projection[0] - 1.0f) > 2e-5f ||
            std::abs(block[3] * reference.projection[5] - 1.0f) > 2e-5f ||
            !ComposeEyeProjection(reference.projection, frustum, eye)) {
            continue;
        }
        const Matrix expected_camera = RigidInverse(reference.view);
        bool matches = true;
        for (size_t i = 0; i < 12; ++i) {
            matches = matches && std::isfinite(original_camera[i]) &&
                std::abs(original_camera[i] - expected_camera[i]) <=
                    1e-4f * (1 + std::abs(expected_camera[i]));
        }
        if (!matches) {
            continue;
        }
        const std::array replacement{eye[2] / eye[0], eye[6] / eye[5],
                                     1.0f / eye[0], 1.0f / eye[5]};
        std::memcpy(bytes.data() + 0x280, replacement.data(), sizeof(replacement));
        return true;
    }
    return false;
}

inline std::atomic<bool> shadow_cascades{true};
inline std::atomic<std::uint64_t> shadow_cascade_matches{};

// MKW's lighting pass (fragment shader 1814fe19f38c228c, the same bank 3 as the shadow mask's)
// looks the sun's shadow up with the view-space position it rebuilt from depth: the head of
// the bank holds one matrix a cascade (0x40 bytes each, the last cascade's number at 0x21c)
// that takes the game's view space to the shadow map, and 0x230 the light's direction in view
// space, which the lookup is biased along. An eye's view space is another: left as they are,
// every shadow lies where it would for the game's camera, as far from its caster as the eye is
// from that camera. For a point p of the eye's view space the game's is local x p, so the
// matrices are multiplied by the eye's local transform and the direction turned back by it.
// The camera at 0x1e0 must be a reference's (compare it before the forms replace it).
inline bool TransformShadowCascades(std::span<std::uint8_t> bytes,
                                    std::span<const CameraReference> references,
                                    const CameraOffset& offset) {
    if (bytes.size() < 0x240) {
        return false;
    }
    Matrix camera = Identity();
    std::array<float, 4> light;
    float last;
    std::memcpy(camera.data(), bytes.data() + 0x1e0, 48);
    std::memcpy(light.data(), bytes.data() + 0x230, sizeof(light));
    std::memcpy(&last, bytes.data() + 0x21c, sizeof(last));
    if (!(last >= 0 && last <= 2) || last != std::floor(last)) {
        return false;
    }
    const auto unit = [](float x, float y, float z) {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) &&
               std::abs(x * x + y * y + z * z - 1.0f) <= 1e-3f;
    };
    if (!unit(light[0], light[1], light[2])) {
        return false;
    }
    bool known = false;
    for (const CameraReference& reference : references) {
        if (!reference.valid) {
            continue;
        }
        const Matrix expected = RigidInverse(reference.view);
        bool matches = true;
        for (size_t i = 0; i < 12; ++i) {
            matches = matches && std::isfinite(camera[i]) &&
                std::abs(camera[i] - expected[i]) <= 1e-4f * (1 + std::abs(expected[i]));
        }
        known = known || matches;
    }
    if (!known) {
        return false;
    }
    // Every cascade's matrix ends in the same row, a unit direction: the shadow map's own depth
    // axis as the view sees it.
    const size_t count = static_cast<size_t>(last) + 1;
    std::array<Matrix, 3> cascades;
    for (size_t i = 0; i < count; ++i) {
        std::memcpy(cascades[i].data(), bytes.data() + i * 0x40, 64);
        for (const float v : cascades[i]) {
            if (!std::isfinite(v)) {
                return false;
            }
        }
        if (!unit(cascades[i][12], cascades[i][13], cascades[i][14])) {
            return false;
        }
        for (size_t k = 12; k < 15; ++k) {
            if (std::abs(cascades[i][k] - cascades[0][k]) > 1e-4f) {
                return false;
            }
        }
    }
    const Matrix local = LocalTransform(offset);
    for (size_t i = 0; i < count; ++i) {
        const Matrix eye = Multiply(cascades[i], local);
        std::memcpy(bytes.data() + i * 0x40, eye.data(), 64);
    }
    const std::array eye_light{
        local[0] * light[0] + local[4] * light[1] + local[8] * light[2],
        local[1] * light[0] + local[5] * light[1] + local[9] * light[2],
        local[2] * light[0] + local[6] * light[1] + local[10] * light[2],
    };
    std::memcpy(bytes.data() + 0x230, eye_light.data(), sizeof(eye_light));
    return true;
}

// MKW's light volumes (the coloured glow of item boxes and the like; vertex shader
// 58792ff71efc595c, fragment 0ea55c2ccf26d1ca) are spheres met by the ray from the camera
// through each pixel: their bank 3 (0x100 bytes) holds the view-projection matrix and the
// inverse projection, which are forms, and at 0x80 the camera's position, at 0xa0 its forward
// direction, which are told apart from any other three numbers only by where they are. With
// the game's position the rays start at another place than the eye, and the glow is seen
// beside its object.
inline bool TransformLightVolumeCamera(std::span<std::uint8_t> bytes,
                                       std::span<const CameraReference> references,
                                       const CameraOffset& offset) {
    if (bytes.size() < 0xb0) {
        return false;
    }
    std::array<float, 3> position, forward;
    std::memcpy(position.data(), bytes.data() + 0x80, sizeof(position));
    std::memcpy(forward.data(), bytes.data() + 0xa0, sizeof(forward));
    const auto close = [](float value, float expected) {
        return std::isfinite(value) &&
               std::abs(value - expected) <= 1e-4f * (1 + std::abs(expected));
    };
    for (const CameraReference& reference : references) {
        if (!reference.valid) {
            continue;
        }
        const Matrix camera = RigidInverse(reference.view);
        bool matches = true;
        for (size_t i = 0; i < 3; ++i) {
            matches = matches && close(position[i], camera[i * 4 + 3]) &&
                      close(forward[i], -camera[i * 4 + 2]);
        }
        if (!matches) {
            continue;
        }
        const Matrix eye = Multiply(camera, LocalTransform(offset));
        const std::array eye_position{eye[3], eye[7], eye[11]};
        const std::array eye_forward{-eye[2], -eye[6], -eye[10]};
        std::memcpy(bytes.data() + 0x80, eye_position.data(), sizeof(eye_position));
        std::memcpy(bytes.data() + 0xa0, eye_forward.data(), sizeof(eye_forward));
        return true;
    }
    return false;
}

inline std::atomic<bool> instance_tables{true};
inline std::atomic<std::uint64_t> instance_table_matches{};
/// What Apply is asked with for a storage buffer that may be such a table (no uniform bank).
inline constexpr unsigned InstanceTableBank = 0x40;

// MKW draws its blob shadows (the soft ones under karts, item boxes and the like; vertex shader
// 3f95967a4b2f56b1, fragment 1c4ead4430da6d5d) as boxes, an instance each, from a table of
// 0xa0 bytes an instance that the game fills for its own camera: the box's
// model-view-projection matrix, then that matrix's inverse, which takes a pixel's screen
// position and depth into the box. Drawn as they are in an eye's view, every such shadow lies
// where it would for the game's camera, as far from its object as the eye is from that camera.
// With A = P x V x M: an eye's is (P' x local^-1 x P^-1) x A, and its inverse the game's
// inverse x (P x local x P'^-1), P' the eye's lens with the same depth rows. A record is known
// by its two matrices being each other's inverse and by its depth row being a projection's
// (row 2 = p10 x view row 2 + p11, the view's row 2 being minus row 3); the depth terms are
// read from the record, since the game draws with several near planes. Returns the records
// replaced; the others are left as they are.
inline size_t TransformInstanceTable(std::span<std::uint8_t> bytes,
                                     std::span<const CameraReference> references,
                                     const CameraOffset& offset, const EyeFrustum& frustum) {
    constexpr size_t Stride = 0xa0;
    const CameraReference* lens = nullptr;
    for (const CameraReference& reference : references) {
        if (reference.valid && IsMainCameraProjection(reference.projection)) {
            lens = &reference;
            break;
        }
    }
    if (lens == nullptr) {
        return 0;
    }
    const Matrix local = LocalTransform(offset);
    const Matrix local_inverse = RigidInverse(local);
    float cached_p10 = 0, cached_p11 = 0;
    Matrix to_eye{}, from_eye{};
    bool have = false;
    size_t count = 0;
    for (size_t at = 0; at + Stride <= bytes.size(); at += Stride) {
        Matrix a, b;
        std::memcpy(a.data(), bytes.data() + at, 64);
        std::memcpy(b.data(), bytes.data() + at + 64, 64);
        bool finite = true;
        for (size_t i = 0; i < 16; ++i) {
            finite = finite && std::isfinite(a[i]) && std::isfinite(b[i]);
        }
        if (!finite) {
            continue;
        }
        // The view's row 2 is minus the w row; the depth row is p10 times it, plus p11.
        size_t major = 12;
        for (size_t i = 13; i < 15; ++i) {
            major = std::abs(a[i]) > std::abs(a[major]) ? i : major;
        }
        if (std::abs(a[major]) < 1e-6f) {
            continue;
        }
        const float p10 = a[major - 4] / -a[major];
        const float p11 = a[11] - p10 * -a[15];
        if (!(p10 >= -1.1f && p10 <= -0.9f) || !(p11 < 0 && p11 >= -5.0f)) {
            continue;
        }
        bool depth_row = true;
        for (size_t i = 12; i < 15; ++i) {
            depth_row = depth_row &&
                std::abs(a[i - 4] - p10 * -a[i]) <= 1e-3f * (1.0f + std::abs(a[i - 4]));
        }
        if (!depth_row) {
            continue;
        }
        bool inverse = true;
        for (size_t row = 0; inverse && row < 4; ++row) {
            for (size_t column = 0; column < 4; ++column) {
                double sum = 0;
                for (size_t k = 0; k < 4; ++k) {
                    sum += static_cast<double>(a[row * 4 + k]) * b[k * 4 + column];
                }
                inverse = inverse && std::abs(sum - (row == column ? 1.0 : 0.0)) <= 2e-2;
            }
        }
        if (!inverse) {
            continue;
        }
        if (!have || p10 != cached_p10 || p11 != cached_p11) {
            Matrix projection = lens->projection;
            projection[10] = p10;
            projection[11] = p11;
            Matrix eye_projection = projection;
            Matrix projection_inverse, eye_projection_inverse;
            if ((frustum.valid && !ComposeEyeProjection(projection, frustum, eye_projection)) ||
                !InvertMatrix4(projection, projection_inverse) ||
                !InvertMatrix4(eye_projection, eye_projection_inverse)) {
                continue;
            }
            to_eye = Multiply(eye_projection, Multiply(local_inverse, projection_inverse));
            from_eye = Multiply(projection, Multiply(local, eye_projection_inverse));
            cached_p10 = p10;
            cached_p11 = p11;
            have = true;
        }
        const Matrix eye_a = Multiply(to_eye, a);
        const Matrix eye_b = Multiply(b, from_eye);
        std::memcpy(bytes.data() + at, eye_a.data(), 64);
        std::memcpy(bytes.data() + at + 64, eye_b.data(), 64);
        ++count;
    }
    return count;
}

inline std::atomic<bool> compact_depth_camera{true};
inline std::atomic<std::uint64_t> compact_depth_camera_matches{};

// d50866f882ea78b5 reconstructs world positions from depth using this compact compute bank.
// Its lens centre is added to UV before 2*UV-1, unlike the shadow mask's tangent-space centre.
inline bool TransformCompactDepthCamera(std::span<std::uint8_t> bytes,
                                        std::span<const CameraReference> references,
                                        const CameraOffset& offset, const EyeFrustum& frustum) {
    if (bytes.size() != 0x90 || !frustum.valid) {
        return false;
    }
    Matrix camera = Identity();
    std::array<float, 4> lens;
    std::array<float, 3> position;
    std::memcpy(camera.data(), bytes.data(), 48);
    std::memcpy(lens.data(), bytes.data() + 0x30, sizeof(lens));
    std::memcpy(position.data(), bytes.data() + 0x40, sizeof(position));
    if (!IsRigidView(camera)) {
        return false;
    }
    const auto close = [](float value, float expected) {
        return std::isfinite(value) &&
               std::abs(value - expected) <= 1e-4f * (1 + std::abs(expected));
    };
    for (size_t i = 0; i < 3; ++i) {
        if (!close(position[i], camera[i * 4 + 3])) {
            return false;
        }
    }
    for (const auto& reference : references) {
        const auto& p = reference.projection;
        Matrix eye_projection;
        if (!reference.valid || !IsMainCameraProjection(p) ||
            !close(lens[0], 1 / p[0]) || !close(lens[1], 1 / p[5]) ||
            !close(lens[2], p[2] * .5f) || !close(lens[3], p[6] * .5f) ||
            !ComposeEyeProjection(p, frustum, eye_projection)) {
            continue;
        }
        const Matrix expected = RigidInverse(reference.view);
        bool matches = true;
        for (size_t i = 0; i < 12; ++i) {
            matches = matches && close(camera[i], expected[i]);
        }
        if (!matches) {
            continue;
        }
        const Matrix eye_camera = Multiply(camera, LocalTransform(offset));
        const std::array eye_lens{1 / eye_projection[0], 1 / eye_projection[5],
                                  eye_projection[2] * .5f, eye_projection[6] * .5f};
        const std::array eye_position{eye_camera[3], eye_camera[7], eye_camera[11]};
        std::memcpy(bytes.data(), eye_camera.data(), 48);
        std::memcpy(bytes.data() + 0x30, eye_lens.data(), sizeof(eye_lens));
        std::memcpy(bytes.data() + 0x40, eye_position.data(), sizeof(eye_position));
        return true;
    }
    return false;
}

inline std::atomic<bool> volume_camera{true};
inline std::atomic<std::uint64_t> volume_camera_matches{};

// MKW's fog volume (compute b5ced5bfc9196e6b, 88x48x256 cells along the view frustum: the
// light the air scatters towards the camera, shadowed, and what it lets through; read by the
// half-size fog pass and the effects with a pixel's own screen position and depth) is built
// from the head of a bank 3 of 0x2800 bytes: the camera-to-world matrix, the camera's
// position, and the lens as {2/fx, 2/fy, centre x, centre y}, the centre in tangent units (the
// game's is {0, p6/p5}). Built for the game's camera, every eye reads the haze of another
// place: it lies as far from where it belongs as the eye is from that camera.
inline bool TransformVolumeCamera(std::span<std::uint8_t> bytes,
                                  std::span<const CameraReference> references,
                                  const CameraOffset& offset, const EyeFrustum& frustum) {
    if (bytes.size() < 0x50 || !frustum.valid) {
        return false;
    }
    Matrix camera = Identity();
    std::array<float, 3> position;
    std::array<float, 4> lens;
    std::memcpy(camera.data(), bytes.data(), 48);
    std::memcpy(position.data(), bytes.data() + 0x30, sizeof(position));
    std::memcpy(lens.data(), bytes.data() + 0x40, sizeof(lens));
    const auto close = [](float value, float expected) {
        return std::isfinite(value) &&
               std::abs(value - expected) <= 1e-4f * (1 + std::abs(expected));
    };
    for (size_t i = 0; i < 3; ++i) {
        if (!close(position[i], camera[i * 4 + 3])) {
            return false;
        }
    }
    for (const auto& reference : references) {
        const auto& p = reference.projection;
        Matrix eye_projection;
        if (!reference.valid || !IsMainCameraProjection(p) ||
            !close(lens[0], 2 / p[0]) || !close(lens[1], 2 / p[5]) ||
            !close(lens[2], p[2] / p[0]) || !close(lens[3], p[6] / p[5]) ||
            !ComposeEyeProjection(p, frustum, eye_projection)) {
            continue;
        }
        const Matrix expected = RigidInverse(reference.view);
        bool matches = true;
        for (size_t i = 0; i < 12; ++i) {
            matches = matches && close(camera[i], expected[i]);
        }
        if (!matches) {
            continue;
        }
        const Matrix eye_camera = Multiply(camera, LocalTransform(offset));
        const std::array eye_position{eye_camera[3], eye_camera[7], eye_camera[11]};
        const std::array eye_lens{2 / eye_projection[0], 2 / eye_projection[5],
                                  eye_projection[2] / eye_projection[0],
                                  eye_projection[6] / eye_projection[5]};
        std::memcpy(bytes.data(), eye_camera.data(), 48);
        std::memcpy(bytes.data() + 0x30, eye_position.data(), sizeof(eye_position));
        std::memcpy(bytes.data() + 0x40, eye_lens.data(), sizeof(eye_lens));
        return true;
    }
    return false;
}

// Validated pixel-space UI camera used by the explicitly gated MKW UI vertex shaders.
inline bool TransformUiCamera(std::span<std::uint8_t> bytes, const EyeFrustum& frustum,
                               float eye_x, bool combined = false) {
    if (bytes.size() < 64 || !frustum.valid || !std::isfinite(eye_x)) {
        return false;
    }
    Matrix original;
    std::memcpy(original.data(), bytes.data(), 64);
    for (float v : original) {
        if (!std::isfinite(v)) {
            return false;
        }
    }
    // The observed MKW UI shaders use a pixel-space perspective camera 1303 units behind
    // the canvas. This is not a world camera and must never take the driver/head offset.
    if (std::abs(original[10] + 1.0002f) > 1e-4f ||
        std::abs(original[11] - 1301.9358f) > .02f ||
        std::abs(original[14] + 1) > 1e-5f ||
        std::abs(original[15] - 1303.6753f) > .02f) {
        return false;
    }
    for (size_t i : {2u, 6u, 8u, 9u, 12u, 13u}) {
        if (std::abs(original[i]) > 1e-5f) {
            return false;
        }
    }
    if (combined) {
        // The separately gated glyph shader folds a reflected/scaled 2D model into this VP.
        const float a = original[0] / 1.3579952f, b = original[1] / 1.3579952f;
        const float c = original[4] / 2.4142134f, d = original[5] / 2.4142134f;
        const float sx = a * a + b * b, sy = c * c + d * d;
        if (sx < .01f || sx > 16 || sy < .01f || sy > 16 ||
            std::abs(sx - sy) > 1e-3f * sx || std::abs(a * c + b * d) > 1e-3f * sx) {
            return false;
        }
    } else if (std::abs(original[0] - 1.3579952f) > 1e-4f ||
               std::abs(original[5] - 2.4142134f) > 1e-4f ||
               std::abs(original[1]) > 1e-5f || std::abs(original[3]) > 1e-5f ||
               std::abs(original[4]) > 1e-5f || std::abs(original[7]) > 1e-5f) {
        return false;
    }
    std::array<float, 4> p;
    if (!ProjectionTerms(frustum, p)) {
        return false;
    }
    // Head-locked 16:9 panel with horizontal half-tangent 0.8 and 2m binocular depth.
    // Preserve clip Z/W while mapping the UI's NDC to each lens, including lens asymmetry.
    Matrix remap = Identity();
    remap[0] = p[0] * UiPanelHalfWidth / UiPanelDistance;
    remap[5] = p[2] * UiPanelHalfHeight / UiPanelDistance;
    remap[3] = -p[1] - p[0] * eye_x / UiPanelDistance;
    remap[7] = -p[3];
    const Matrix eye = Multiply(remap, original);
    std::memcpy(bytes.data(), eye.data(), 64);
    return true;
}

// Deferred lighting's bank 3 includes current/previous views and a reprojection transform.
inline bool TransformScreenCamera(std::span<std::uint8_t> bytes, const CameraOffset& offset,
                                  const CameraOffset& previous_offset) {
    if (bytes.size() < 0x260) {
        return false;
    }
    Matrix view = Identity(), projection{}, previous = Identity();
    std::memcpy(view.data(), bytes.data() + 0x40, 48);
    std::memcpy(projection.data(), bytes.data() + 0xa0, 64);
    std::memcpy(previous.data(), bytes.data() + 0x1c0, 48);
    if (!IsRigidView(previous)) {
        return false;
    }
    std::array<std::uint8_t, 512> bank{};
    const Matrix vp = Multiply(projection, view);
    std::memcpy(bank.data(), view.data(), 64);
    std::memcpy(bank.data() + 0x40, projection.data(), 64);
    std::memcpy(bank.data() + 0x80, vp.data(), 64);
    if (!TransformCameraBank(bank, 8, offset)) {
        return false;
    }
    Matrix camera{};
    std::memcpy(camera.data(), bank.data() + 0xc0, 64);
    const Matrix previous_view =
        RigidInverse(Multiply(RigidInverse(previous), LocalTransform(previous_offset)));
    const Matrix reprojection = Multiply(previous_view, camera);
    std::memcpy(bytes.data() + 0x40, bank.data(), 48);
    std::memcpy(bytes.data() + 0x70, camera.data(), 48);
    std::memcpy(bytes.data() + 0x1c0, previous_view.data(), 48);
    std::memcpy(bytes.data() + 0x230, reprojection.data(), 48);
    return true;
}

// GPU owner thread only, for private eye descriptor uploads, never the canonical render.
struct ProbeEyeContext {
    CameraOffset offset;
    EyeFrustum frustum;
    bool retarget_lens{true};
    bool retarget_sky{true};
    Matrix reference_projection{};
    bool have_reference_projection{};
    std::uint64_t screen_lens_matches{};
    std::uint64_t inverse_camera_matches{};
    std::uint64_t camera_form_matches{};
    bool trace_banks{}; // diagnostic: log the eye's bank 3/4 uploads
    bool ui_camera{};
    bool ui_combined{};
    bool panel_camera{};
    float ui_eye_x{};
    std::uint64_t ui_camera_matches{};
    std::uint64_t matches{};
    std::uint64_t geometry_matches{};
    std::array<std::uint64_t, 9> bank_matches{};
    // Camera that rendered the history images this draw samples; an invalid frustum means the
    // game's own lens. Without it the history is assumed to come from this eye's own camera.
    bool history_valid{};
    CameraOffset history{};
    EyeFrustum history_frustum{};
    // The guest's own render, drawn as one eye: also keeps canonical detection and references.
    bool canonical{};
};
inline thread_local ProbeEyeContext* probe_eye{};

class ProbeEyeScope {
public:
    explicit ProbeEyeScope(const CameraOffset& offset, const EyeFrustum& frustum = {},
                           bool retarget_lens = true, bool retarget_sky = true)
        : context{offset, frustum, retarget_lens, retarget_sky}, previous{probe_eye} {
        probe_eye = &context;
    }
    ~ProbeEyeScope() { probe_eye = previous; }
    ProbeEyeScope(const ProbeEyeScope&) = delete;
    ProbeEyeScope& operator=(const ProbeEyeScope&) = delete;
    std::uint64_t Matches() const { return context.matches; }
    std::uint64_t GeometryMatches() const { return context.geometry_matches; }
    std::uint64_t ScreenLensMatches() const { return context.screen_lens_matches; }
    std::uint64_t InverseCameraMatches() const { return context.inverse_camera_matches; }
    std::uint64_t CameraFormMatches() const { return context.camera_form_matches; }
    void TraceBanks(bool enabled) { context.trace_banks = enabled; }
    void UiCamera(bool enabled, float eye_x, bool combined = false) {
        context.ui_camera = enabled;
        context.ui_eye_x = eye_x;
        context.ui_combined = combined;
    }
    void PanelCamera(bool enabled, float eye_x) {
        context.panel_camera = enabled;
        context.ui_eye_x = eye_x;
    }
    void History(const CameraOffset& offset, const EyeFrustum& frustum) {
        context.history_valid = true;
        context.history = offset;
        context.history_frustum = frustum;
    }
    void Canonical() { context.canonical = true; }
    std::uint64_t UiCameraMatches() const { return context.ui_camera_matches; }
    std::uint64_t Matches(unsigned bank) const { return context.bank_matches.at(bank); }

private:
    ProbeEyeContext context;
    ProbeEyeContext* previous;
};

struct CompletedCameraFrame {
    std::uint64_t serial{};
    Matrix projection{};
    bool has_projection{};
};

/// One eye of a stereo pair around `base`: half the separation along the viewer's own right axis
/// (the head's, when the base carries one), so the baseline follows a turned or tilted head.
inline CameraOffset OffsetEye(CameraOffset base, float half_separation) {
    if (base.has_head) {
        Matrix shift = Identity();
        shift[3] = half_separation;
        base.head = Multiply(base.head, shift);
    } else {
        base.right += half_separation;
    }
    return base;
}

class CameraOverride {
public:
    /// The camera the canonical frame is being drawn with, when the override drives it.
    bool ActiveOffset(CameraOffset& out) {
        std::scoped_lock lock{mutex};
        if (!enabled.load(std::memory_order_relaxed)) {
            return false;
        }
        out = offset;
        return true;
    }
    /// `serial` tags the offset so a presenter can tell which setting a frame was rendered with.
    void Set(bool enable, const CameraOffset& value = {}, std::uint64_t serial = 0) {
        std::scoped_lock lock{mutex};
        // Tagged settings come only from the presenter on the GPU owner thread between
        // composites. Compute lighting uploads are not frame boundaries.
        if (!enable || !enabled.load(std::memory_order_relaxed)) {
            have_screen_offset = false;
            frame_lit = false;
            frame_touched = false;
            frame_has_projection = false;
            lit_head = lit_count = 0;
        }
        offset = value;
        offset_serial = serial;
        enabled.store(enable, std::memory_order_release);
    }

    /// Called by Composite on the GPU owner thread before the next eye is latched.
    void FinishFrame() {
        std::scoped_lock lock{mutex};
        if (!enabled.load(std::memory_order_relaxed) || !frame_touched) {
            return;
        }
        boundaries.fetch_add(1, std::memory_order_relaxed);
        if (have_last_vp) {
            frame_vp = last_vp;
            have_frame_vp = true;
        }
        screen_offset = offset;
        have_screen_offset = true;
        if (offset_serial != 0) {
            if (lit_count == lit_queue.size()) {
                lit_head = (lit_head + 1) % lit_queue.size();
                --lit_count;
            }
            lit_queue[(lit_head + lit_count) % lit_queue.size()] =
                {offset_serial, frame_projection, frame_has_projection};
            ++lit_count;
        }
        frame_touched = false;
        frame_has_projection = false;
        frame_lit = false;
        const float alt = alt_right.load(std::memory_order_relaxed);
        if (alt != 0.0f) {
            alt_sign = -alt_sign;
            offset.right = alt_sign * alt;
        }
    }

    /// Oldest rendered (lit) frame not yet presented, by serial; 0 when none is queued.
    /// Frames are presented in the order they are rendered, so this is the frame a composite
    /// shows even when the game has already started drawing the next one.
    CompletedCameraFrame PopFrame() {
        std::scoped_lock lock{mutex};
        if (lit_count == 0) {
            return {};
        }
        const CompletedCameraFrame frame = lit_queue[lit_head];
        lit_head = (lit_head + 1) % lit_queue.size();
        --lit_count;
        return frame;
    }

    std::uint64_t PopLitFrame() { return PopFrame().serial; }

    /// Serial of the offset the GPU stream is drawing with now.
    std::uint64_t ActiveSerial() {
        std::scoped_lock lock{mutex};
        return offset_serial;
    }

    bool Enabled() const {
        return probe_eye != nullptr || detect.load(std::memory_order_relaxed) ||
               enabled.load(std::memory_order_acquire);
    }

    /// Counts camera layouts without changing anything; used to find probe candidates on the
    /// binding path that is actually used.
    void SetDetect(bool on) {
        detect.store(on, std::memory_order_relaxed);
    }

    bool Apply(std::span<std::uint8_t> bytes, unsigned bank, bool compute = false,
               bool geometry_stage = false) {
        apply_calls.fetch_add(1, std::memory_order_relaxed);
        if (probe_eye != nullptr) {
            if (bank == InstanceTableBank) {
                const size_t records = instance_tables.load(std::memory_order_relaxed)
                    ? TransformInstanceTable(bytes, references, probe_eye->offset,
                                             probe_eye->frustum)
                    : 0;
                probe_eye->camera_form_matches += records;
                instance_table_matches.fetch_add(records, std::memory_order_relaxed);
                return records != 0;
            }
            if (compute && bank == 3 && bytes.size() == 0x90) {
                const bool matched = probe_eye->retarget_lens && probe_eye->retarget_sky &&
                    compact_depth_camera.load(std::memory_order_relaxed) &&
                    TransformCompactDepthCamera(bytes, references, probe_eye->offset,
                                                probe_eye->frustum);
                probe_eye->screen_lens_matches += matched ? 1 : 0;
                probe_eye->camera_form_matches += matched ? 1 : 0;
                compact_depth_camera_matches.fetch_add(matched ? 1 : 0, std::memory_order_relaxed);
                return matched;
            }
            CameraReference original_camera;
            Matrix original_projection{};
            if (bank == 4 && bytes.size() >= 0xb0) {
                std::memcpy(original_camera.view.data(), bytes.data(), 48);
                std::memcpy(original_camera.projection.data(), bytes.data() + 0x70, 64);
                std::memcpy(original_projection.data(), bytes.data() + 0x70, 64);
                original_camera.valid = true;
            }
            if (compute && bank == 3 && bytes.size() > 4096) {
                const bool matched = probe_eye->retarget_lens && probe_eye->retarget_sky &&
                    volume_camera.load(std::memory_order_relaxed) &&
                    TransformVolumeCamera(bytes, references, probe_eye->offset,
                                          probe_eye->frustum);
                probe_eye->camera_form_matches += matched ? 1 : 0;
                volume_camera_matches.fetch_add(matched ? 1 : 0, std::memory_order_relaxed);
                return matched;
            }
            if (bank == 3 && geometry_stage && probe_eye->ui_camera &&
                TransformUiCamera(bytes, probe_eye->frustum, probe_eye->ui_eye_x,
                                  probe_eye->ui_combined)) {
                ++probe_eye->ui_camera_matches;
                return true;
            }
            if (geometry_stage && probe_eye->panel_camera && (bank == 4 || bank == 8) &&
                TransformCameraBank(bytes, bank, probe_eye->offset, nullptr,
                                    probe_eye->frustum.valid ? &probe_eye->frustum : nullptr,
                                    probe_eye->retarget_lens, &probe_eye->ui_eye_x)) {
                ++probe_eye->ui_camera_matches;
                ++probe_eye->matches;
                ++probe_eye->geometry_matches;
                ++probe_eye->bank_matches[bank];
                if (probe_eye->canonical && original_camera.valid) {
                    NoteReference(original_camera);
                }
                detected.fetch_add(1, std::memory_order_relaxed);
                return true;
            }
            if (bank == 9) {
                const bool matched = probe_eye->retarget_lens &&
                    probe_eye->have_reference_projection &&
                    TransformScreenLensBank(bytes, probe_eye->reference_projection,
                                            probe_eye->frustum);
                probe_eye->screen_lens_matches += matched ? 1 : 0;
                return matched;
            }
            const bool history = probe_eye->history_valid;
            const bool matched = bank == 3
                ? TransformScreenCamera(bytes, probe_eye->offset,
                                        history ? probe_eye->history : probe_eye->offset)
                : TransformCameraBank(bytes, bank, probe_eye->offset,
                                      history ? &probe_eye->history : nullptr,
                                      probe_eye->frustum.valid ? &probe_eye->frustum : nullptr,
                                      probe_eye->retarget_lens, nullptr,
                                      history ? &probe_eye->history_frustum : nullptr);
            if (matched && bank == 4) {
                probe_eye->reference_projection = original_projection;
                probe_eye->have_reference_projection = true;
            }
            if (!matched && probe_eye->retarget_sky && (bank == 3 || bank == 4)) {
                const size_t blocks = TransformInverseCameraBlocks(
                    bytes, probe_eye->offset,
                    probe_eye->frustum.valid ? &probe_eye->frustum : nullptr);
                probe_eye->inverse_camera_matches += blocks;
                if (blocks != 0) {
                    return true;
                }
            }
            if (!matched && probe_eye->retarget_sky && (bank == 3 || bank == 4 || bank == 8)) {
                const bool lens = bank == 3 && probe_eye->retarget_lens &&
                    shadow_mask_lens.load(std::memory_order_relaxed) &&
                    TransformShadowMaskLens(bytes, references, probe_eye->frustum);
                const bool cascades = bank == 3 && !compute &&
                    shadow_cascades.load(std::memory_order_relaxed) &&
                    TransformShadowCascades(bytes, references, probe_eye->offset);
                shadow_cascade_matches.fetch_add(cascades ? 1 : 0, std::memory_order_relaxed);
                const bool volumes = bank == 3 && !compute &&
                    TransformLightVolumeCamera(bytes, references, probe_eye->offset);
                const size_t forms = TransformCameraForms(
                    bytes, references, probe_eye->offset,
                    probe_eye->frustum.valid ? &probe_eye->frustum : nullptr);
                probe_eye->camera_form_matches +=
                    forms + (lens ? 1 : 0) + (cascades ? 1 : 0) + (volumes ? 1 : 0);
                if (forms != 0 || lens || cascades || volumes) {
                    return true;
                }
            }
            probe_eye->matches += matched ? 1 : 0;
            probe_eye->geometry_matches += matched && geometry_stage ? 1 : 0;
            if (matched && bank < probe_eye->bank_matches.size()) {
                ++probe_eye->bank_matches[bank];
            }
            if (matched) {
                detected.fetch_add(1, std::memory_order_relaxed);
                if (probe_eye->canonical) {
                    if (geometry_stage) {
                        detected_geometry.fetch_add(1, std::memory_order_relaxed);
                    }
                    if (original_camera.valid) {
                        NoteReference(original_camera);
                    }
                }
            }
            return matched;
        }
        std::scoped_lock lock{mutex};
        if (!enabled.load(std::memory_order_relaxed)) {
            if (detect.load(std::memory_order_relaxed)) {
                Detect(bytes, bank, geometry_stage);
            }
            return false;
        }
        // Diagnostic: keep the original bytes of the next matching upload of `peek_bank`.
        if (static_cast<unsigned>(peek_bank.load(std::memory_order_relaxed)) == bank) {
            std::array<std::uint8_t, 4096> copy;
            const std::size_t size = std::min(bytes.size(), copy.size());
            std::memcpy(copy.data(), bytes.data(), size);
            const std::span<std::uint8_t> view{copy.data(), size};
            const bool matches = bank == 3 ? TransformScreenCamera(view, {}, {})
                                           : TransformCameraBank(view, bank, {});
            if (matches) {
                peek.assign(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size));
                peek_bank.store(0, std::memory_order_relaxed);
            }
        }
        // Diagnostic bank mask: bit0 graphics c3, bit1 compute c3, bit2 c4, bit3 c8. A masked
        // bank is matched on a scratch copy, so frame bookkeeping still happens.
        const unsigned bit = bank == 3 ? (compute ? 2u : 1u) : bank == 4 ? 4u : 8u;
        const bool masked = (bank_mask.load(std::memory_order_relaxed) & bit) == 0;
        std::array<std::uint8_t, 4096> scratch; // only written when masked
        if (masked) {
            const std::size_t size = std::min(bytes.size(), scratch.size());
            std::memcpy(scratch.data(), bytes.data(), size);
            bytes = std::span<std::uint8_t>{scratch.data(), size};
        }
        if (bank == 3) {
            const bool reproject_from_last = taa_from_last_frame.load(std::memory_order_relaxed);
            const CameraOffset& previous =
                reproject_from_last && have_screen_offset ? screen_offset : offset;
            if (!TransformScreenCamera(bytes, offset, previous)) {
                return false;
            }
            std::memcpy(frame_projection.data(), bytes.data() + 0xa0, 64);
            frame_has_projection = true;
            (compute ? compute_screen_hits : graphics_screen_hits)
                .fetch_add(1, std::memory_order_relaxed);
            if (!frame_lit) {
                lits.fetch_add(1, std::memory_order_relaxed);
                frame_lit = true;
            }
        } else {
            const bool reproject_from_last = taa_from_last_frame.load(std::memory_order_relaxed);
            const CameraOffset& previous =
                reproject_from_last && have_screen_offset ? screen_offset : offset;
            CameraReference original;
            if (bank == 4 && bytes.size() >= 0xb0) {
                std::memcpy(original.view.data(), bytes.data(), 48);
                std::memcpy(original.projection.data(), bytes.data() + 0x70, 64);
            }
            const EyeFrustum* lens = offset.frustum.valid ? &offset.frustum : nullptr;
            if (!TransformCameraBank(bytes, bank, offset, &previous, lens, true, nullptr, lens)) {
                return false;
            }
            if (bank == 4 && bytes.size() >= 0xb0) {
                original.valid = true;
                NoteReference(original);
            }
            std::memcpy(frame_projection.data(), bytes.data() + (bank == 4 ? 0x70 : 0x40), 64);
            frame_has_projection = true;
            if (bank == 4) {
                Matrix view = Identity(), projection{};
                std::memcpy(view.data(), bytes.data(), 48);
                std::memcpy(projection.data(), bytes.data() + 0x70, 64);
                // Undo only our view offset to obtain the original reference for the scanner.
                last_vp = Multiply(projection, Multiply(LocalTransform(offset), view));
                have_last_vp = true;
            }
        }
        if (frame_has_projection) {
            const float fx = frame_projection[0];
            last_fx.store(fx, std::memory_order_relaxed);
            min_fx.store(std::min(min_fx.load(std::memory_order_relaxed), fx),
                         std::memory_order_relaxed);
            max_fx.store(std::max(max_fx.load(std::memory_order_relaxed), fx),
                         std::memory_order_relaxed);
        }
        if (geometry_stage && bank != 3) {
            // Also count matches while the camera override drives the canonical render, so the
            // stereo probe can still tell which draws carry a geometry camera.
            detected_geometry.fetch_add(1, std::memory_order_relaxed);
        }
        frame_touched = true;
        (bank == 3 ? screen_hits : bank == 4 ? compact_hits : full_hits).fetch_add(1, std::memory_order_relaxed);
        detected.fetch_add(1, std::memory_order_relaxed);
        return !masked;
    }

    /// Distinct original main cameras of recent canonical bank-4 uploads, newest first (GPU
    /// owner thread only). MKW draws a frame with cameras that differ only in depth range.
    std::array<CameraReference, 4> references{};
    void NoteReference(const CameraReference& camera) {
        size_t slot = references.size() - 1;
        for (size_t i = 0; i < references.size(); ++i) {
            if (references[i].valid && references[i].view == camera.view &&
                references[i].projection == camera.projection) {
                slot = i;
                break;
            }
        }
        for (size_t i = slot; i > 0; --i) {
            references[i] = references[i - 1];
        }
        references[0] = camera;
    }
    void NoteReference(std::span<const std::uint8_t> bytes, unsigned bank) {
        if (bank != 4 || bytes.size() < 0xb0) {
            return;
        }
        CameraReference camera;
        std::memcpy(camera.view.data(), bytes.data(), 48);
        std::memcpy(camera.projection.data(), bytes.data() + 0x70, 64);
        camera.valid = true;
        NoteReference(camera);
    }

    /// Counts private copies that matched the camera layout, on the path that is actually bound.
    std::atomic<std::uint64_t> compact_hits{}, full_hits{}, screen_hits{}, detected{};
    std::atomic<std::uint64_t> apply_calls{}, detect_calls{};
    std::atomic<std::uint64_t> detected_geometry{};
    std::atomic<float> last_fx{}, min_fx{3.0f}, max_fx{};

    // Diagnostics for frame-sequential stereo.
    std::atomic<bool> taa_from_last_frame{true};
    std::atomic<bool> boundary_switch{true};
    std::atomic<float> alt_right{};
    std::atomic<unsigned> bank_mask{15};
    std::atomic<int> peek_bank{};

    // Diagnostic scan of every uniform bank: which slots carry a camera layout or a matrix close
    // to the current view-projection (a previous-frame matrix looks like that when still).
    bool Scanning() const {
        return scanning.load(std::memory_order_relaxed);
    }
    void StartScan() {
        std::scoped_lock lock{mutex};
        scan_hits.clear();
        scan_samples.clear();
        scanning.store(true, std::memory_order_relaxed);
    }
    void StopScan() {
        scanning.store(false, std::memory_order_relaxed);
    }
    void Scan(std::span<const std::uint8_t> bytes, unsigned index) {
        std::array<std::uint8_t, 4096> copy;
        const std::size_t size = std::min(bytes.size(), copy.size());
        const auto try_layout = [&](unsigned layout) {
            std::memcpy(copy.data(), bytes.data(), size);
            return TransformCameraBank(std::span<std::uint8_t>{copy.data(), size}, layout, {});
        };
        std::scoped_lock lock{mutex};
        if (size >= 0xb0 && try_layout(4)) {
            ++scan_hits[{index, 0x10000 | 4}];
        }
        if (size >= 0xc0 && try_layout(8)) {
            ++scan_hits[{index, 0x10000 | 8}];
        }
        if (!have_last_vp) {
            return;
        }
        const auto close_to = [](const Matrix& a, const Matrix& b, float tolerance) {
            for (std::size_t i = 0; i < 16; ++i) {
                if (!std::isfinite(a[i]) ||
                    std::abs(a[i] - b[i]) > tolerance * (1.0f + std::abs(b[i]))) {
                    return false;
                }
            }
            return true;
        };
        for (std::size_t at = 0; at + 64 <= size; at += 16) {
            Matrix m;
            std::memcpy(m.data(), bytes.data() + at, 64);
            if (!close_to(m, last_vp, 0.02f)) {
                continue;
            }
            // While the camera moves, tell this frame's matrix from the previous frame's.
            const bool current = close_to(m, last_vp, 1.0e-4f);
            const bool previous = have_frame_vp && close_to(m, frame_vp, 1.0e-4f);
            const unsigned kind = current ? 0x100000u : previous ? 0x200000u : 0x300000u;
            ++scan_hits[{index, kind | static_cast<unsigned>(at)}];
            // Keep one sample per near-miss slot/offset with the reference matrices.
            if (kind == 0x300000u && scan_samples.size() < 8 &&
                !scan_samples.contains({index, static_cast<unsigned>(at)})) {
                std::vector<std::uint8_t> sample(bytes.begin(), bytes.begin() + size);
                const auto* cur = reinterpret_cast<const std::uint8_t*>(last_vp.data());
                const auto* prev = reinterpret_cast<const std::uint8_t*>(frame_vp.data());
                sample.insert(sample.end(), cur, cur + 64);
                sample.insert(sample.end(), prev, prev + 64);
                scan_samples[{index, static_cast<unsigned>(at)}] = std::move(sample);
            }
            scan_size[index] = std::max<std::size_t>(scan_size[index], size);
        }
    }
    /// "slot:offset=count" lines; offsets 0x10004/0x10008 are whole compact/full camera banks.
    std::string ScanReport() {
        std::scoped_lock lock{mutex};
        std::string out;
        for (const auto& [index, size] : scan_size) {
            out += "size_c" + std::to_string(index) + "=" + std::to_string(size) + " ";
        }
        for (const auto& [key, count] : scan_hits) {
            char line[64];
            std::snprintf(line, sizeof(line), "c%u:0x%x=%llu ", key.first, key.second,
                          static_cast<unsigned long long>(count));
            out += line;
        }
        return out.empty() ? "none" : out;
    }
    std::vector<std::uint8_t> peek; // guarded by mutex
    std::atomic<bool> scanning{};
    std::map<std::pair<unsigned, unsigned>, std::uint64_t> scan_hits; // guarded by mutex
    Matrix last_vp{};
    bool have_last_vp{};
    Matrix frame_vp{}; // last bank-4 view-projection of the previous frame
    bool have_frame_vp{};
    std::map<unsigned, std::size_t> scan_size;
    std::map<std::pair<unsigned, unsigned>, std::vector<std::uint8_t>> scan_samples;

public:
    /// Writes near-miss samples: bank bytes, then current and previous-frame VP (64 B each).
    std::string SaveScanSamples(const std::string& stem) {
        std::scoped_lock lock{mutex};
        std::string out;
        for (const auto& [key, bytes] : scan_samples) {
            char name[256];
            std::snprintf(name, sizeof(name), "%s_c%u_0x%x.bin", stem.c_str(), key.first,
                          key.second);
            if (std::FILE* file = std::fopen(name, "wb")) {
                std::fwrite(bytes.data(), 1, bytes.size(), file);
                std::fclose(file);
                out += std::string(name) + " ";
            }
        }
        return out.empty() ? "none" : out;
    }

    std::vector<std::uint8_t> TakePeek() {
        std::scoped_lock lock{mutex};
        return std::move(peek);
    }
    std::atomic<std::uint64_t> boundaries{}, lits{}, graphics_screen_hits{}, compute_screen_hits{};

    bool DetectMode() const {
        return detect.load(std::memory_order_relaxed);
    }

private:
    // Caller holds `mutex`. Counts and records the original camera without changing `bytes`.
    void Detect(std::span<const std::uint8_t> bytes, unsigned bank, bool geometry_stage) {
        detect_calls.fetch_add(1, std::memory_order_relaxed);
        if (!((bank == 3 && bytes.size() >= 0x260) ||
              (bank == 4 && bytes.size() >= 0xb0) || (bank == 8 && bytes.size() >= 0xc0))) {
            return;
        }
        std::array<std::uint8_t, 4096> copy;
        const std::size_t size = std::min(bytes.size(), copy.size());
        std::memcpy(copy.data(), bytes.data(), size);
        const bool matched = bank == 3 ?
            TransformScreenCamera(std::span{ copy.data(), size }, {}, {}) :
            TransformCameraBank(std::span{ copy.data(), size }, bank, {});
        if (matched) {
            NoteReference(bytes, bank);
            detected.fetch_add(1, std::memory_order_relaxed);
            if (geometry_stage) {
                detected_geometry.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }

    std::atomic<bool> enabled{};
    std::atomic<bool> detect{};
    std::mutex mutex;
    CameraOffset offset{};
    std::uint64_t offset_serial{};
    bool frame_lit{};
    bool frame_touched{};
    std::array<CompletedCameraFrame, 8> lit_queue{};
    std::size_t lit_head{};
    std::size_t lit_count{};
    CameraOffset screen_offset{};
    bool have_screen_offset{};
    Matrix frame_projection{};
    bool frame_has_projection{};
    float alt_sign{1.0f};
};

inline CameraOverride camera_override;

/// Live VR presenter tuning, adjustable from the control server while the headset is worn.
struct VrTuning {
    std::mutex mutex;
    // The driver's eyes in MKW: at the front of the helmet (whose middle is 4.4 to 5.0 ahead of
    // the chase camera), over the kart's hood; 8 degrees up levels the chase camera's tilt.
    CameraOffset mount{0.0f, 0.13962634f, 0.0f, 0.0f, 0.0f, 5.1f};
    float units_per_meter{1.0f};
    float ipd_scale{1.0f};
    bool rotation{true};
    bool position{true};
    bool swap_eyes{};
    bool game_fov{true};
    std::atomic<bool> mirror{true}; // session-only desktop mirror; guest rendering is unaffected
    // How far ahead of the head the flat picture of the menus and scenes hangs, in metres
    // (vr_panel). It keeps its size, 3.2 m by 1.8 m: at 2 m it filled 77 degrees of the view and
    // was felt to be too close.
    std::atomic<float> panel_distance{2.6f};
    // Game projection: tangent-derived half angles in degrees (left, right, up, down).
    std::array<float, 4> fov{-48.56f, 48.56f, 27.58f, -36.93f};
    std::atomic<std::uint32_t> recenter{};
    std::atomic<std::uint32_t> dump_frames{}; // eye images left to write to DumpDir()
    std::atomic<std::uint64_t> pairs{}, mono{}, panels{}, duplicates{}, stale{};
    std::atomic<std::uint64_t> mirror_frames{}, offscreen_frames{}, direct_frames{};

    struct Snapshot {
        CameraOffset mount;
        float units_per_meter, ipd_scale;
        bool rotation, position, swap_eyes, game_fov;
        std::array<float, 4> fov;
    };
    Snapshot Get() {
        std::scoped_lock lock{mutex};
        return {mount, units_per_meter, ipd_scale, rotation, position, swap_eyes, game_fov, fov};
    }
};

inline VrTuning vr_tuning;

} // namespace VideoCommon::VR
