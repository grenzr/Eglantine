// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <optional>

#include "video_core/vr_camera_override.h"

namespace VideoCommon::VR {

struct LookAroundControl {
    std::atomic<bool> enabled{true};
    std::atomic<bool> hold{};
    std::atomic<float> on_degrees{97.0f};
    std::atomic<float> off_degrees{83.0f};
    std::atomic<float> right{0.0f};
    std::atomic<float> up{0.192f};
    std::atomic<float> forward{4.49f};
    std::atomic<float> pitch_degrees{3.53f};
    std::atomic<unsigned> switches{};
};

inline LookAroundControl look_around;

inline CameraOffset BehindOffset(const CameraOffset& ahead, bool keep_world) {
    constexpr float radians = 0.01745329252f;
    CameraOffset offset{0.0f,
                        look_around.pitch_degrees.load(std::memory_order_relaxed) * radians,
                        0.0f,
                        look_around.right.load(std::memory_order_relaxed),
                        look_around.up.load(std::memory_order_relaxed),
                        look_around.forward.load(std::memory_order_relaxed)};
    offset.has_head = ahead.has_head || keep_world;
    offset.head = ahead.has_head ? ahead.head : Identity();
    offset.frustum = ahead.frustum;
    if (keep_world) {
        const Matrix half_turn{-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1};
        offset.head = Multiply(half_turn, offset.head);
    }
    return offset;
}

class SteadyHeading {
public:
    static constexpr float KeptPerFrame = 0.96f;
    static constexpr float MostRadians = 1.2f;

    void Reset() {
        turn = {};
    }

    void Step() {
        for (float& axis : turn) {
            axis = std::abs(axis) < 1.0e-4f ? 0.0f : axis * KeptPerFrame;
        }
    }

    void Carry(const Matrix& before, const Matrix& after) {
        const Matrix r = Multiply(RigidInverse(after), before);
        const float angle =
            std::acos(std::clamp((r[0] + r[5] + r[10] - 1.0f) / 2.0f, -1.0f, 1.0f));
        if (!(angle > 1.0e-4f && angle < MostRadians)) {
            turn = {};
            return;
        }
        const float scale = angle / (2.0f * std::sin(angle));
        turn = {(r[9] - r[6]) * scale, (r[2] - r[8]) * scale, (r[4] - r[1]) * scale};
    }

    Matrix Rotation() const {
        const float angle = std::hypot(turn[0], turn[1], turn[2]);
        if (angle < 1.0e-5f) {
            return Identity();
        }
        const float x = turn[0] / angle, y = turn[1] / angle, z = turn[2] / angle;
        const float c = std::cos(angle), s = std::sin(angle), t = 1.0f - c;
        return {t * x * x + c,     t * x * y - s * z, t * x * z + s * y, 0,
                t * x * y + s * z, t * y * y + c,     t * y * z - s * x, 0,
                t * x * z - s * y, t * y * z + s * x, t * z * z + c,     0,
                0,                 0,                 0,                 1};
    }

    CameraOffset Apply(CameraOffset base) const {
        base.head = base.has_head ? Multiply(Rotation(), base.head) : Rotation();
        base.has_head = true;
        return base;
    }

private:
    std::array<float, 3> turn{};
};

class LookAround {
public:
    enum class Camera { None, Ahead, Behind, Other };

    static constexpr unsigned SettleFrames = 20;

    bool BeginFrame(bool active, bool enabled, const CameraOffset& base, float on_degrees,
                    float off_degrees) {
        if (!active) {
            *this = {};
            return false;
        }
        if (seen == Camera::Ahead) {
            using_behind = false;
        }
        seen = Camera::None;
        const std::optional<float> yaw = HeadYawDegrees(base);
        if (!enabled) {
            turned = false;
        } else if (yaw) {
            turned = std::abs(*yaw) > (turned ? off_degrees : on_degrees);
        }
        const bool players_own = using_behind && !keep_world;
        const bool hold = turned && !players_own;
        since_hold = hold ? 0 : since_hold + (since_hold < 1000 ? 1 : 0);
        if (using_behind && keep_world && since_hold > SettleFrames) {
            keep_world = false;
        }
        return hold;
    }

    bool Observe(const Matrix& view, const Matrix& projection) {
        if (seen == Camera::Ahead) {
            return false;
        }
        const bool was_behind = using_behind;
        if (IsChaseProjection(projection)) {
            seen = Camera::Ahead;
            ahead_view = view;
            have_ahead = true;
            using_behind = false;
            return was_behind;
        }
        if (seen == Camera::Behind || !IsMainCameraProjection(projection, true) ||
            IsMenuPreviewProjection(projection)) {
            return false;
        }
        const bool behind = was_behind ? Facing(behind_view, view) > 0.5f
                                       : have_ahead && Facing(ahead_view, view) < -0.5f;
        if (!behind) {
            seen = Camera::Other;
            return false;
        }
        seen = Camera::Behind;
        behind_view = view;
        using_behind = true;
        if (!was_behind) {
            keep_world = since_hold <= SettleFrames;
        }
        return !was_behind;
    }

    Camera Seen() const {
        return seen;
    }
    bool Behind() const {
        return using_behind;
    }
    bool KeepWorld() const {
        return keep_world;
    }

    CameraOffset Offset(const CameraOffset& base) const {
        return using_behind ? BehindOffset(base, keep_world) : base;
    }

    static std::optional<float> HeadYawDegrees(const CameraOffset& base) {
        if (!base.has_head) {
            return 0.0f;
        }
        const float x = -base.head[2], z = base.head[10];
        if (std::hypot(x, z) < 0.2f) {
            return std::nullopt;
        }
        return std::atan2(x, z) * 57.295779513f;
    }

private:
    static float Facing(const Matrix& a, const Matrix& b) {
        return a[8] * b[8] + a[9] * b[9] + a[10] * b[10];
    }

    Matrix ahead_view = Identity();
    Matrix behind_view = Identity();
    Camera seen{Camera::None};
    unsigned since_hold{1000};
    bool have_ahead{};
    bool using_behind{};
    bool keep_world{};
    bool turned{};
};

}
