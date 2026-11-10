// SPDX-License-Identifier: GPL-3.0-or-later

#include <iostream>
#include <stdexcept>
#include "video_core/vr_stereo.h"
#include "video_core/vr_geometry_probe.h"
#include "video_core/vr_replay_plan.h"

using namespace VideoCommon::VR;

void Check(bool success, const char* message) {
    if (!success) {
        throw std::runtime_error(message);
    }
}

void CheckIdentity(const Matrix& matrix) {
    const auto identity = Identity();
    for (size_t i = 0; i < 16; ++i) {
        Check(std::abs(matrix[i] - identity[i]) < 0.002f, "inverse does not match");
    }
}

void CheckPresentationBoundary(const Matrix& projection) {
    const auto compact = [&] {
        std::array<std::uint8_t, 864> bytes{};
        const Matrix view = Identity();
        std::memcpy(bytes.data(), view.data(), 48);
        std::memcpy(bytes.data() + 0x30, projection.data(), 64);
        std::memcpy(bytes.data() + 0x70, projection.data(), 64);
        std::memcpy(bytes.data() + 0x150, view.data(), 48);
        std::memcpy(bytes.data() + 0x180, projection.data(), 64);
        std::memcpy(bytes.data() + 0x1c0, projection.data(), 64);
        std::fill(bytes.begin() + 0x230, bytes.end(), 0x5a);
        // This is a valid projected affine matrix too, but belongs to a different camera.
        const Matrix other = Multiply(projection, LocalTransform({.yaw = .2f, .right = 20}));
        std::memcpy(bytes.data() + 0x2a0, other.data(), 64);
        return bytes;
    };
    const auto screen = [&] {
        std::array<std::uint8_t, 688> bytes{};
        const Matrix view = Identity();
        std::memcpy(bytes.data() + 0x40, view.data(), 48);
        std::memcpy(bytes.data() + 0xa0, projection.data(), 64);
        std::memcpy(bytes.data() + 0x1c0, view.data(), 48);
        return bytes;
    };
    const auto translation = [](const auto& bytes, size_t at) {
        float value{};
        std::memcpy(&value, bytes.data() + at, sizeof(value));
        return value;
    };
    CameraOverride control;
    control.Set(true, {.right = -.032f}, 11);
    auto first = compact();
    Check(control.Apply(first, 4), "first eye rejected");
    auto lighting = screen();
    Check(control.Apply(lighting, 3, true), "lighting rejected");
    // Transparent geometry and fog still belong to this eye after the lighting pass.
    auto late = compact();
    Check(control.Apply(late, 4), "late geometry rejected");
    Check(control.boundaries.load() == 0 && control.PopLitFrame() == 0,
          "lighting incorrectly split the game frame");
    Check(std::abs(translation(first, 12) - translation(late, 12)) < 1e-6f,
          "one image contains two eyes");
    control.FinishFrame();
    Check(control.boundaries.load() == 1 && control.PopLitFrame() == 11,
          "present did not finish exactly one eye");
    control.Set(true, {.right = .032f}, 12);
    auto second = compact();
    const auto original_second = second;
    Check(control.Apply(second, 4), "second eye rejected");
    Check(std::abs(translation(second, 12) + .032f) < 1e-6f,
          "current geometry uses wrong eye");
    Check(std::abs(translation(second, 0x150 + 12) - .032f) < 1e-6f,
          "geometry history does not use previous eye");
    Check(std::equal(second.begin() + 0x230, second.end(), original_second.begin() + 0x230),
          "unidentified matrix tail was rewritten");
    lighting = screen();
    Check(control.Apply(lighting, 3, true), "second lighting rejected");
    Check(std::abs(translation(lighting, 0x1c0 + 12) - .032f) < 1e-6f,
          "lighting history does not use previous eye");
    control.FinishFrame();
    Check(control.PopLitFrame() == 12, "wrong eye serial on present");
    control.FinishFrame();
    Check(control.PopLitFrame() == 0 && control.boundaries.load() == 2,
          "duplicate present invented a stereo frame");
    control.Set(false);
    control.Set(true, {.right = .1f}, 13);
    auto restarted = compact();
    Check(control.Apply(restarted, 4), "restarted camera rejected");
    Check(std::abs(translation(restarted, 0x150 + 12) + .1f) < 1e-6f,
          "camera restart retained stale history");
}

void CheckChangingFieldOfView(const Matrix& normal) {
    const auto make_bank = [](const Matrix& p, unsigned bank) {
        std::array<std::uint8_t, 512> bytes{};
        const Matrix view = Identity();
        std::memcpy(bytes.data(), view.data(), bank == 4 ? 48 : 64);
        std::memcpy(bytes.data() + (bank == 4 ? 0x70 : 0x40), p.data(), 64);
        std::memcpy(bytes.data() + (bank == 4 ? 0x30 : 0x80), p.data(), 64);
        return bytes;
    };
    CameraOverride control;
    std::uint64_t serial = 100;
    const auto normal_angles = CameraFieldOfView(normal);
    for (float focal_scale : {1.0f, .8f, .55f, .8f, 1.0f}) {
        Matrix boost = normal;
        boost[0] *= focal_scale;
        boost[5] *= focal_scale;
        for (unsigned bank : {4U, 8U}) {
            auto bytes = make_bank(boost, bank);
            Check(TransformCameraBank(bytes, bank, {.right = .032f}),
                  "changing FOV dropped the camera override");
        }
        control.Set(true, {.forward = 5.5f}, ++serial);
        auto bytes = make_bank(boost, 4);
        Check(control.Apply(bytes, 4), "boost camera not matched by control");
        control.FinishFrame();
        const auto packet = control.PopFrame();
        Check(packet.serial == serial && packet.has_projection && packet.projection == boost,
              "rendered eye lost its actual projection");
        const auto angles = CameraFieldOfView(packet.projection);
        if (focal_scale < 1.0f) {
            Check(angles[0] < normal_angles[0] && angles[1] > normal_angles[1] &&
                      angles[2] > normal_angles[2] && angles[3] < normal_angles[3],
                  "boost projection does not widen the submitted FOV");
        }
    }
    for (Matrix unrelated : {Identity(), Matrix{}}) {
        auto bytes = make_bank(unrelated, 4);
        const auto before = bytes;
        Check(!TransformCameraBank(bytes, 4, {.forward = 5.5f}) && bytes == before,
              "unrelated camera accepted or modified");
    }
    Matrix square = normal;
    square[0] = square[5];
    Check(!IsMainCameraProjection(square), "square minimap camera accepted");
    Matrix shear = normal;
    shear[1] = .5f;
    Check(!IsMainCameraProjection(shear), "non-perspective layout accepted");
    Check(std::abs(normal_angles[0] + .8474f) < .002f &&
              std::abs(normal_angles[2] - .4814f) < .002f &&
              std::abs(normal_angles[3] + .6446f) < .002f,
          "game FOV has the wrong axes or asymmetry");
}

void CheckEyeFrustumComposition(const Matrix& projection) {
    EyeFrustum frustum{};
    frustum.tangent = {-.95f, .85f, .9f, -.75f};
    frustum.valid = true;
    Matrix composed{};
    Check(ComposeEyeProjection(projection, frustum, composed), "eye frustum rejected");
    Check(std::abs(composed[10] - projection[10]) < 1e-6f &&
              std::abs(composed[11] - projection[11]) < 1e-6f,
          "eye frustum changed the game's depth mapping");
    for (size_t i : {1U, 3U, 4U, 7U, 8U, 9U, 12U, 13U, 14U, 15U}) {
        Check(std::abs(composed[i] - projection[i]) < 1e-6f,
              "eye frustum changed an off-axis term");
    }
    Check(composed[0] > 0 && composed[5] > 0 && composed[2] < 0 && composed[6] > 0,
          "asymmetric eye frustum terms are wrong");
    Matrix inverse{};
    Check(InvertMatrix4(composed, inverse), "eye projection is not invertible");
    CheckIdentity(Multiply(composed, inverse));
    EyeFrustum degenerate{};
    degenerate.valid = true;
    degenerate.tangent = {.5f, .4f, .5f, -.5f};
    Check(!ComposeEyeProjection(projection, degenerate, composed),
          "inverted eye frustum accepted");
    // A private eye upload composes the frustum into every accepted camera block.
    std::array<std::uint8_t, 0x200> bank{};
    const Matrix view = Identity();
    std::memcpy(bank.data(), view.data(), 64);
    std::memcpy(bank.data() + 0x40, projection.data(), 64);
    std::memcpy(bank.data() + 0x80, Multiply(projection, view).data(), 64);
    Matrix eye_inverse{};
    Check(InvertMatrix4(composed, eye_inverse), "eye inverse failed");
    std::memcpy(bank.data() + 0x100, eye_inverse.data(), 64);
    Check(TransformCameraBank(bank, 8, {}, nullptr, &frustum), "frustum upload rejected");
    Matrix stored_projection{}, stored_vp{};
    std::memcpy(stored_projection.data(), bank.data() + 0x40, 64);
    std::memcpy(stored_vp.data(), bank.data() + 0x80, 64);
    Check(std::abs(stored_projection[0] - composed[0]) < 1e-6f &&
              std::abs(stored_vp[2] - composed[2]) < 1e-6f,
          "eye frustum did not reach the projection and VP blocks");
    // Eye edits never leak: a fresh copy of the game's own bytes still uploads unmodified.
    std::array<std::uint8_t, 0x200> canonical{};
    std::memcpy(canonical.data(), view.data(), 64);
    std::memcpy(canonical.data() + 0x40, projection.data(), 64);
    std::memcpy(canonical.data() + 0x80, Multiply(projection, view).data(), 64);
    Matrix canonical_inverse{};
    Check(InvertMatrix4(projection, canonical_inverse), "canonical inverse failed");
    std::memcpy(canonical.data() + 0x100, canonical_inverse.data(), 64);
    Check(TransformCameraBank(canonical, 8, {}), "canonical upload rejected");
    Matrix canonical_projection{};
    std::memcpy(canonical_projection.data(), canonical.data() + 0x40, 64);
    Check(canonical_projection == projection, "canonical projection was rewritten");
}

void CheckReplayBufferPlan() {
    Check(IsGeometryProbeTarget(1920, 1080, 1, 2, true),
          "single-color main camera target rejected");
    Check(IsGeometryProbeTarget(1280, 720, 4, 5, true), "MRT camera target rejected");
    Check(!IsGeometryProbeTarget(1920, 1080, 1, 1, false),
          "color-only postprocess target accepted");
    Check(!IsGeometryProbeTarget(2048, 2048, 0, 1, true), "shadow atlas accepted");
    Check(!IsGeometryProbeTarget(1920, 1080, 1, 3, true),
          "unexpected attachment layout accepted");
    Check(!IsGeometryProbeTarget(320, 180, 1, 2, true), "small target accepted");
    Check(!IsGeometryProbeTarget(1920, 0, 1, 2, true), "zero-height target accepted");
    ReplayBufferPlan plan;
    plan.Add(1, 256, 64, true);
    plan.Add(1, 288, 64, false);
    plan.Add(1, 256, 64, true); // aliases and repeated bindings are one allocation
    plan.Add(2, 0, 1ULL << 32, false); // immutable inputs cost no scratch space
    Check(plan.Ranges().size() == 2 && plan.Ranges()[0].begin == 256 &&
              plan.Ranges()[0].end == 352 && plan.Ranges()[0].written,
          "storage aliases did not preserve their relative ranges");
    Check(plan.Fits(192) && !plan.Fits(191), "two-eye storage budget check is wrong");
    ReplayBufferPlan overflow;
    overflow.Add(1, ~std::uint64_t{0} - 3, 8, true);
    Check(!overflow.Fits(~std::uint64_t{0}), "overflowing storage range accepted");
    ReplayBufferPlan unaligned;
    unaligned.Add(1, 1, 16, true);
    Check(!unaligned.Fits(1024), "unaligned GPU copy accepted");
    plan.Reject();
    Check(!plan.Fits(1024), "unsupported storage alias did not fail closed");
}

int main() try {
    const Matrix projection{.882948f,0,0,0,0,1.569685f,-.18f,0,
                             0,0,-1.00002f,-.200002f,0,0,-1,0};
    CheckPresentationBoundary(projection);
    CheckEyeFrustumComposition(projection);
    CheckChangingFieldOfView(projection);
    CheckReplayBufferPlan();
    for (unsigned index : {4U, 8U}) {
        std::array<std::uint8_t, 512> bank{};
        Matrix view = Identity();
        view[3] = -100; view[7] = -20; view[11] = -300;
        const auto vp = Multiply(projection, view);
        std::memcpy(bank.data(), view.data(), index == 4 ? 48 : 64);
        std::memcpy(bank.data() + (index == 4 ? 0x70 : 0x40), projection.data(), 64);
        std::memcpy(bank.data() + (index == 4 ? 0x30 : 0x80), vp.data(), 64);
        const auto original = bank;
        Check(TransformCameraBank(bank, index, {.right=5,.up=2,.forward=10}), "layout rejected");
        std::memcpy(view.data(), bank.data(), index == 4 ? 48 : 64);
        Check(std::abs(view[3] + 105) < .001f && std::abs(view[7] + 22) < .001f &&
              std::abs(view[11] + 290) < .001f, "wrong camera-local translation");
        bank = original;
        Check(TransformCameraBank(bank, index, {}), "zero offset rejected");
        Check(std::memcmp(bank.data(), original.data(), index == 4 ? 0xb0 : 0xc0) == 0,
              "zero offset changed original matrices");
        bank = original;
        Check(!TransformCameraBank(std::span{bank}.first(175), index, {}), "truncated bank accepted");
        Check(bank == original, "failed validation modified bytes");
        CameraOverride control;
        Check(!control.Apply(bank, index), "override was not off by default");
        control.Set(true, {.up=10}); Check(control.Apply(bank, index), "enable failed");
        control.Set(false); Check(!control.Apply(bank, index), "disable failed");
        {
            ProbeEyeScope left{{.right = -.032f}};
            bank = original;
            Check(control.Enabled() && control.Apply(bank, index), "private left eye not applied");
            std::memcpy(view.data(), bank.data(), index == 4 ? 48 : 64);
            Check(std::abs(view[3] + 99.968f) < .001f, "private left view wrong");
            {
                ProbeEyeScope right{{.right = .032f}};
                bank = original;
                Check(control.Apply(bank, index), "private right eye not applied");
                std::memcpy(view.data(), bank.data(), index == 4 ? 48 : 64);
                Check(std::abs(view[3] + 100.032f) < .001f, "private right view wrong");
                Check(right.Matches() == 1, "private eye match count wrong");
            }
            Check(left.Matches() == 1 && probe_eye != nullptr, "nested eye scope not restored");
        }
        Check(!control.Enabled() && probe_eye == nullptr, "private eye escaped into canonical render");
        {
            ProbeEyeScope fragment{{.right = .032f}};
            bank = original;
            Check(control.Apply(bank, index, false, false), "fragment camera not found");
            Check(fragment.Matches() == 1 && fragment.GeometryMatches() == 0,
                  "fragment-only camera was mistaken for geometric stereo");
        }
        {
            ProbeEyeScope geometry{{.right = .032f}};
            bank = original;
            Check(control.Apply(bank, index, false, true), "geometry camera not found");
            Check(geometry.GeometryMatches() == 1, "geometry camera not counted");
        }
        if (index == 8) {
            std::array<std::uint8_t, 672> screen{};
            std::memcpy(screen.data() + 0x40, original.data(), 48);
            std::memcpy(screen.data() + 0x1c0, original.data(), 48);
            std::memcpy(screen.data() + 0xa0, original.data() + 0x40, 64);
            Check(TransformScreenCamera(screen, {.up=5}, {.up=5}), "screen camera rejected");
            Matrix history = Identity();
            std::memcpy(history.data(), screen.data() + 0x230, 48);
            CheckIdentity(history);
        }
    }
    std::array<TrackedEye, 2> views{};
    for (auto& eye : views) {
        eye.left = -.8f; eye.right = .9f; eye.down = -.7f; eye.up = .75f;
    }
    views[0].position[0] = -.032f;
    views[1].position[0] = .032f;
    const auto frame = PrepareStereoFrame(123, 456, Identity(), views, 1, .1f, 1000);
    Check(frame.has_value(), "stereo frame rejected");
    Check(frame->guest_frame == 123 && frame->predicted_display_time == 456, "frame identity lost");
    for (const auto& eye : frame->eyes) {
        CheckIdentity(Multiply(eye.projection, eye.inverse_projection));
        CheckIdentity(Multiply(eye.view_projection, eye.inverse_vp));
        const auto depth = [&](float z) {
            return (eye.projection[10] * z + eye.projection[11]) / -z;
        };
        Check(std::abs(depth(-.1f) + 1) < .001f, "near depth wrong");
        Check(std::abs(depth(-1000) - 1) < .001f, "far depth wrong");
    }
    const auto disparity = [&](float z) {
        const auto& left = frame->eyes[0].view_projection;
        const auto& right = frame->eyes[1].view_projection;
        return ((left[2]*z + left[3]) - (right[2]*z + right[3])) / -z;
    };
    Check(disparity(-1) > disparity(-10) * 9.9f, "stereo disparity is not depth dependent");
    views[1] = views[0];
    const auto zero_ipd = PrepareStereoFrame(1, 2, Identity(), views, 1, .1f, 1000);
    Check(zero_ipd->eyes[0].view_projection == zero_ipd->eyes[1].view_projection,
          "identical eyes produce different matrices");
    Check(!PrepareStereoFrame(1,2,Identity(),views,0,.1f,1000), "invalid scale accepted");
    views[0].orientation = {0,0,0,0};
    Check(!PrepareStereoFrame(1,2,Identity(),views,1,.1f,1000), "invalid pose accepted");
    GeometryProbeControl probe;
    GeometryProbeSettings live_settings{};
    Check(!ShouldRenderGeometryEyes(live_settings, false, true),
          "live stereo must be off by default");
    live_settings.enabled = true;
    Check(!ShouldRenderGeometryEyes(live_settings, false, true),
          "capture-only probe rendered without a capture");
    Check(ShouldRenderGeometryEyes(live_settings, true, false),
          "capture-only diagnostics no longer work without a headset");
    live_settings.continuous = true;
    Check(!ShouldRenderGeometryEyes(live_settings, false, false),
          "live stereo rendered before runtime frustums were ready");
    Check(ShouldRenderGeometryEyes(live_settings, false, true),
          "live stereo still requires a frame dump");
    live_settings.enabled = false;
    Check(!ShouldRenderGeometryEyes(live_settings, true, true),
          "disabled stereo rendered a pair");
    Check(!probe.Snapshot().enabled, "geometry probe enabled by default");
    probe.Set({true, .1f, {.up=1}});
    const auto snapshot = probe.Snapshot();
    probe.Set({});
    Check(snapshot.enabled && snapshot.separation == .1f && snapshot.mount.up == 1,
          "frame settings are not an independent snapshot");
    // The eye baseline follows the head: with the head turned 90 degrees, half the separation
    // moves the eye along the head's right axis, not the mount's.
    CameraOffset turned{};
    turned.has_head = true;
    turned.head = {0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 0, 1};
    const Matrix left_eye = LocalTransform(OffsetEye(turned, -.032f));
    Check(std::abs(left_eye[3]) < 1e-6f && std::abs(left_eye[11] - .032f) < 1e-6f,
          "eye baseline is not along the head's right axis");
    const Matrix level = LocalTransform(OffsetEye({}, .032f));
    Check(std::abs(level[3] - .032f) < 1e-6f, "headless eye baseline is not along the camera");
    probe.SetHeadsetFrustums({EyeFrustum{{-1.28f, 1, 1.11f, -1.19f}, true},
                              EyeFrustum{{-1, 1.28f, 1.11f, -1.19f}, true}});
    const auto headset = probe.HeadsetFrustums();
    Check(headset[0].valid && headset[1].valid && headset[0].tangent[0] == -1.28f &&
              headset[1].tangent[1] == 1.28f,
          "per-eye headset frustums are not kept apart");
    std::cout << "PASS: camera banks, reset, deferred history, asymmetric projections, inverses, "
                 "same-frame eye identity and depth-dependent stereo disparity\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
}
