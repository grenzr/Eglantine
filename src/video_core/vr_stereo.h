// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include "video_core/vr_camera_override.h"

namespace VideoCommon::VR {

struct TrackedEye {
    std::array<float, 4> orientation{0, 0, 0, 1}; // OpenXR quaternion xyzw
    std::array<float, 3> position{}; // OpenXR reference-space meters, +Z backwards
    float left{}, right{}, up{}, down{}; // OpenXR FOV angles, radians
};

struct StereoEye {
    Matrix view, inverse_view, projection, inverse_projection, view_projection, inverse_vp;
};

// Immutable preparation for one game frame and one xrLocateViews prediction. This is math only:
// callers must still render both eyes from that same frame into isolated resources.
struct StereoFrame {
    std::uint64_t guest_frame{};
    std::int64_t predicted_display_time{};
    std::array<StereoEye, 2> eyes;
};

inline std::optional<Matrix> EyeTransform(const TrackedEye& eye, float units_per_meter) {
    float length = 0;
    for (float component : eye.orientation) {
        if (!std::isfinite(component)) {
            return std::nullopt;
        }
        length += component * component;
    }
    if (length < 0.5f || length > 1.5f) {
        return std::nullopt;
    }
    const float inverse_length = 1 / std::sqrt(length);
    const float x = eye.orientation[0] * inverse_length;
    const float y = eye.orientation[1] * inverse_length;
    const float z = eye.orientation[2] * inverse_length;
    const float w = eye.orientation[3] * inverse_length;
    Matrix result{
        1 - 2 * (y*y + z*z), 2 * (x*y - z*w), 2 * (x*z + y*w), 0,
        2 * (x*y + z*w), 1 - 2 * (x*x + z*z), 2 * (y*z - x*w), 0,
        2 * (x*z - y*w), 2 * (y*z + x*w), 1 - 2 * (x*x + y*y), 0,
        0, 0, 0, 1};
    for (size_t axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(eye.position[axis]) || std::abs(eye.position[axis]) > 1000) {
            return std::nullopt;
        }
        result[axis * 4 + 3] = eye.position[axis] * units_per_meter;
    }
    return result;
}

inline std::optional<StereoFrame> PrepareStereoFrame(
    std::uint64_t guest_frame, std::int64_t display_time, const Matrix& reference_to_world,
    const std::array<TrackedEye, 2>& views, float units_per_meter, float near_z, float far_z) {
    if (!IsRigidView(reference_to_world) || !std::isfinite(units_per_meter) ||
        units_per_meter <= 0 || units_per_meter > 10000 || !std::isfinite(near_z) ||
        !std::isfinite(far_z) || near_z <= 0 || far_z <= near_z) {
        return std::nullopt;
    }
    StereoFrame frame{guest_frame, display_time, {}};
    for (size_t index = 0; index < 2; ++index) {
        const auto& input = views[index];
        for (float angle : {input.left, input.right, input.up, input.down}) {
            if (!std::isfinite(angle) || std::abs(angle) >= 1.56f) {
                return std::nullopt;
            }
        }
        const float left = std::tan(input.left), right = std::tan(input.right);
        const float up = std::tan(input.up), down = std::tan(input.down);
        if (right - left <= 0.001f || up - down <= 0.001f) {
            return std::nullopt;
        }
        const auto transform = EyeTransform(input, units_per_meter);
        if (!transform) {
            return std::nullopt;
        }
        auto& eye = frame.eyes[index];
        eye.inverse_view = Multiply(reference_to_world, *transform);
        eye.view = RigidInverse(eye.inverse_view);
        const float sx = 2 / (right - left), sy = 2 / (up - down);
        const float ox = (right + left) / (right - left);
        const float oy = (up + down) / (up - down);
        // MKW guest clip depth is [-1,1]; the shader backend converts it to Vulkan's [0,1].
        const float a = -(far_z + near_z) / (far_z - near_z);
        const float b = -2 * far_z * near_z / (far_z - near_z);
        eye.projection = {sx, 0, ox, 0, 0, sy, oy, 0, 0, 0, a, b, 0, 0, -1, 0};
        eye.inverse_projection = {1/sx, 0, 0, ox/sx, 0, 1/sy, 0, oy/sy,
                                  0, 0, 0, -1, 0, 0, 1/b, a/b};
        eye.view_projection = Multiply(eye.projection, eye.view);
        eye.inverse_vp = Multiply(eye.inverse_view, eye.inverse_projection);
    }
    return frame;
}

} // namespace VideoCommon::VR
