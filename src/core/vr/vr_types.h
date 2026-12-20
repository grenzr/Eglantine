// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>

#include "common/common_types.h"

namespace Core::VR {

/// A tracker sample. Angles in degrees, translation in whatever unit the source emits
/// (OpenTrack emits centimetres); CameraBinding::pos_scale converts it to guest units.
struct Pose {
    f32 yaw{};
    f32 pitch{};
    f32 roll{};
    f32 x{};
    f32 y{};
    f32 z{};
    bool valid{};
    std::chrono::steady_clock::time_point stamp{};
};

/// How the guest stores its camera orientation, discovered per title.
enum class RotLayout : u32 {
    Disabled = 0,
    /// Single float, radians. Most common in NVN titles.
    YawRad,
    /// Single float, degrees.
    YawDeg,
    /// Two floats: yaw, pitch. Radians.
    YawPitchRad,
    /// Four floats: x, y, z, w.
    QuatXYZW,
    /// Three floats: yaw, pitch, roll. Radians.
    EulerXYZRad,
    /// Three floats: unit forward vector derived from yaw/pitch (Y-up, +Z forward).
    ForwardXYZ,
};

const char* RotLayoutName(RotLayout layout);
bool ParseRotLayout(const char* text, RotLayout* out);

/// Where to write the pose inside guest memory.
struct CameraBinding {
    bool enabled{};
    u64 address{};
    u32 pos_off{};
    u32 rot_off{};
    RotLayout rot_layout{};
    bool has_fov{};
    u32 fov_off{};
    f32 fov_value{};

    /// Source units to guest units. OpenTrack translation is centimetres; a guest using
    /// metres wants 0.01, one using millimetres wants 10.
    f32 pos_scale{1.0f};
    /// Per-axis sign/scale for orientation, for when the guest's convention is mirrored.
    f32 yaw_scale{1.0f};
    f32 pitch_scale{1.0f};
    f32 roll_scale{1.0f};

    bool apply_pos{true};
    bool apply_rot{true};

    /// Origin captured by the `origin` command. In relative mode, tracker translation is an
    /// offset from this position; in camera-space mode x/y/z mean right/up/forward.
    f32 pos_origin[3]{};
    bool pos_relative{};
    bool pos_camera_space{};
};

} // namespace Core::VR
