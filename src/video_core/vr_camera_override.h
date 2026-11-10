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

inline bool IsMainCameraProjection(const Matrix& projection) {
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
    const float near_plane = projection[11] / (projection[10] - 1.0f);
    return std::abs(near_plane - .1f) < .002f || std::abs(near_plane - 1.0f) < .01f;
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

// Only the two MKW 1.0 camera-bank layouts established by frame captures are accepted.
// This changes a private uniform-stream copy, never guest or cached GPU memory.
// Large compact banks also carry the previous frame's camera block (view 0x150, VP 0x180,
// projection 0x1c0, camera 0x200) for motion vectors. It gets `previous_offset`, the offset the
// previous frame was rendered with: in frame-sequential stereo that is the other eye.
inline bool TransformCameraBank(std::span<std::uint8_t> bytes, unsigned bank,
                                const CameraOffset& offset,
                                const CameraOffset* previous_offset = nullptr,
                                const EyeFrustum* frustum = nullptr) {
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
    if (!IsMainCameraProjection(projection)) {
        return false;
    }
    const Matrix calculated_vp = Multiply(projection, view);
    for (size_t i = 0; i < 16; ++i) {
        if (!std::isfinite(old_vp[i]) ||
            std::abs(old_vp[i] - calculated_vp[i]) > 0.01f + std::abs(old_vp[i]) * 0.003f) {
            return false;
        }
    }
    const Matrix camera = Multiply(RigidInverse(view), LocalTransform(offset));
    const Matrix new_view = RigidInverse(camera);
    Matrix eye_projection = projection;
    Matrix inverse_eye_projection;
    const bool use_frustum = frustum != nullptr && frustum->valid;
    if (use_frustum && (!ComposeEyeProjection(projection, *frustum, eye_projection) ||
                        !InvertMatrix4(eye_projection, inverse_eye_projection))) {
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
        if (bytes.size() >= 0x230) {
            Matrix previous_view = Identity(), previous_projection{}, old_previous_vp{};
            std::memcpy(previous_view.data(), bytes.data() + 0x150, 48);
            std::memcpy(previous_projection.data(), bytes.data() + 0x1c0, 64);
            std::memcpy(old_previous_vp.data(), bytes.data() + 0x180, 64);
            Matrix new_previous_vp = old_previous_vp;
            const bool have_previous = IsRigidView(previous_view);
            if (have_previous) {
                const Matrix previous_camera = Multiply(
                    RigidInverse(previous_view),
                    LocalTransform(previous_offset != nullptr ? *previous_offset : offset));
                const Matrix new_previous_view = RigidInverse(previous_camera);
                Matrix previous_eye_projection = previous_projection;
                if (use_frustum) {
                    Matrix inverse_previous_projection;
                    if (!ComposeEyeProjection(previous_projection, *frustum,
                                              previous_eye_projection) ||
                        !InvertMatrix4(previous_eye_projection, inverse_previous_projection)) {
                        return false;
                    }
                }
                new_previous_vp = Multiply(previous_eye_projection, new_previous_view);
                std::memcpy(bytes.data() + 0x150, new_previous_view.data(), 48);
                std::memcpy(bytes.data() + 0x180, new_previous_vp.data(), 64);
                if (use_frustum) {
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

// Deferred lighting's bank 3 includes current/previous views and a reprojection transform.
// `previous_offset` is the offset the previous rendered frame used: with frame-sequential stereo
// that is the other eye, and temporal AA must reproject from it rather than from this eye.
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
    std::uint64_t matches{};
    std::uint64_t geometry_matches{};
    std::array<std::uint64_t, 9> bank_matches{};
};
inline thread_local ProbeEyeContext* probe_eye{};

class ProbeEyeScope {
public:
    explicit ProbeEyeScope(const CameraOffset& offset, const EyeFrustum& frustum = {})
        : context{offset, frustum}, previous{probe_eye} {
        probe_eye = &context;
    }
    ~ProbeEyeScope() { probe_eye = previous; }
    ProbeEyeScope(const ProbeEyeScope&) = delete;
    ProbeEyeScope& operator=(const ProbeEyeScope&) = delete;
    std::uint64_t Matches() const { return context.matches; }
    std::uint64_t GeometryMatches() const { return context.geometry_matches; }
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
            const bool matched = bank == 3
                ? TransformScreenCamera(bytes, probe_eye->offset, probe_eye->offset)
                : TransformCameraBank(bytes, bank, probe_eye->offset, nullptr,
                                      probe_eye->frustum.valid ? &probe_eye->frustum : nullptr);
            probe_eye->matches += matched ? 1 : 0;
            probe_eye->geometry_matches += matched && geometry_stage ? 1 : 0;
            if (matched && bank < probe_eye->bank_matches.size()) {
                ++probe_eye->bank_matches[bank];
            }
            if (matched) {
                detected.fetch_add(1, std::memory_order_relaxed);
            }
            return matched;
        }
        std::scoped_lock lock{mutex};
        if (!enabled.load(std::memory_order_relaxed)) {
            if (detect.load(std::memory_order_relaxed)) {
                detect_calls.fetch_add(1, std::memory_order_relaxed);
                std::array<std::uint8_t, 4096> copy{};
                const std::size_t size = std::min(bytes.size(), copy.size());
                std::memcpy(copy.data(), bytes.data(), size);
                const bool matched = bank == 3 ?
                    TransformScreenCamera(std::span{ copy.data(), size }, {}, {}) :
                    TransformCameraBank(std::span{ copy.data(), size }, bank, {});
                if (matched) {
                    detected.fetch_add(1, std::memory_order_relaxed);
                    if (geometry_stage) {
                        detected_geometry.fetch_add(1, std::memory_order_relaxed);
                    }
                }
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
            if (!TransformCameraBank(bytes, bank, offset, &previous,
                                     offset.frustum.valid ? &offset.frustum : nullptr)) {
                return false;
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
    CameraOffset mount{0.0f, 0.17453293f, 0.0f, 0.0f, -0.5f, 5.5f}; // driver eye
    float units_per_meter{1.0f};
    float ipd_scale{1.0f};
    bool rotation{true};
    bool position{true};
    bool swap_eyes{};
    bool game_fov{true};
    // Game projection: tangent-derived half angles in degrees (left, right, up, down).
    std::array<float, 4> fov{-48.56f, 48.56f, 27.58f, -36.93f};
    std::atomic<std::uint32_t> recenter{};
    std::atomic<std::uint32_t> dump_frames{}; // eye images left to write to C:/Work/vr-dump
    std::atomic<std::uint64_t> pairs{}, mono{}, duplicates{}, stale{};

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
