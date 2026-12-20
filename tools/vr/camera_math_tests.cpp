// SPDX-License-Identifier: GPL-3.0-or-later

#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>
#include "video_core/vr_stereo.h"
#include "video_core/vr_geometry_probe.h"
#include "video_core/vr_race_camera.h"
#include "video_core/vr_replay_plan.h"
#include "video_core/vr_presentation.h"

using namespace VideoCommon::VR;

void Check(bool success, const char* message) {
    if (!success) {
        throw std::runtime_error(message);
    }
}

void CheckRaceCamera() {
    RaceCamera camera;
    const auto run = [&](unsigned count, bool chase, bool other, bool expected) {
        for (unsigned i = 0; i < count; ++i) {
            Check(camera.Update(true, chase, other) == expected, "unexpected camera transition");
        }
    };
    const auto enter = [&] {
        run(RaceCamera::EntryFrames - 1, true, false, false);
        run(1, true, true, true);
    };
    run(70, true, false, false);
    run(1, false, true, false);
    run(32, true, false, false);
    run(1, false, false, false);
    enter();
    run(29, false, false, true);
    run(1, true, false, true);
    run(29, false, false, true);
    run(1, false, false, false);
    run(300, false, false, false);
    enter();
    run(1, false, true, true);
    run(1, false, false, true);
    run(1, false, true, true);
    run(1, false, true, false);
    enter();
    Check(!camera.Update(false, true, false), "disabling stereo left the camera active");
    enter();
}

void CheckPictureSizes() {
    NvnStereoControl::PictureSize size;
    size.Observe(2560, 1440);
    size.Observe(0, 0);
    size.Observe(2560, 1440);
    Check(size.changes == 0 && size.missing == 1, "missing viewport changed the size");
    size.Observe(1920, 1080);
    size.Observe(1918, 1080);
    Check(size.samples == 4 && size.low == 1080 && size.high == 1440 &&
              size.height_sum == 5040 && size.changes == 2,
          "viewport statistics lost a change");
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
    Check(IsStereoDependencyTarget(960, 540, 0, 1, true),
          "depth-only screen dependency rejected");
    Check(IsStereoDependencyTarget(1920, 1080, 1, 1, false),
          "color-only screen dependency rejected");
    Check(IsStereoDependencyTarget(960, 540, 1, 2, true),
          "color/depth screen dependency rejected");
    Check(!IsStereoDependencyTarget(1920, 1080, 2, 2, false),
          "unsupported MRT dependency accepted");
    Check(IsStereoDependencyTarget(1920, 1080, 2, 2, false, true),
          "validated two-colour mask dependency rejected");
    Check(!IsStereoDependencyTarget(1920, 1080, 3, 3, false, true),
          "two-colour exception accepted unbounded MRT count");
    Check(IsPrivateImageLayerRange(0, 1, 1) && IsPrivateImageLayerRange(0, 1, 2) &&
              IsPrivateImageLayerRange(1, 1, 2) && IsPrivateImageLayerRange(0, 2, 2),
          "valid private layer range rejected");
    Check(!IsPrivateImageLayerRange(1, 1, 1) && !IsPrivateImageLayerRange(1, 2, 2) &&
              !IsPrivateImageLayerRange(2, 1, 2) && !IsPrivateImageLayerRange(0, 0, 2) &&
              !IsPrivateImageLayerRange(0, 1, 0) && !IsPrivateImageLayerRange(0, 1, 3) &&
              !IsPrivateImageLayerRange(~0u, 2, 2) && !IsPrivateImageLayerRange(1, ~0u, 2),
          "out-of-allocation or overflowing private layer range accepted");
    Check(!IsStereoDependencyTarget(960, 540, 0, 0, false),
          "empty dependency accepted");
    Check(!IsStereoDependencyTarget(960, 540, 0, 2, true),
          "inconsistent depth attachment count accepted");
    Check(!IsStereoDependencyTarget(960, 540, 1, 1, true),
          "missing dependency depth attachment accepted");
    Check(IsStereoDependencyTarget(480, 270, 1, 2, true) &&
              IsStereoDependencyTarget(480, 270, 1, 1, false),
          "quarter-depth/occlusion dependent targets rejected");
    Check(!IsStereoDependencyTarget(480, 272, 1, 1, false) &&
              !IsStereoDependencyTarget(240, 136, 1, 1, false) &&
              !IsStereoDependencyTarget(639, 360, 0, 1, true) &&
              !IsStereoDependencyTarget(640, 359, 0, 1, true) &&
              !IsStereoDependencyTarget(4097, 1080, 0, 1, true) &&
              !IsStereoDependencyTarget(1920, 2401, 0, 1, true) &&
              !IsStereoDependencyTarget(1920, 0, 0, 1, true),
          "unbounded or zero-size dependency accepted");
    Check(IsStereoDependencyTarget(480, 272, 1, 1, false, false, true) &&
              IsStereoDependencyTarget(240, 136, 1, 1, false, false, true) &&
              IsStereoDependencyTarget(32, 17, 1, 1, false, false, true) &&
              IsStereoDependencyTarget(64, 34, 1, 1, false, false, true),
          "screen-proportional bloom level rejected");
    Check(!IsStereoDependencyTarget(16, 8, 1, 1, false, false, true) &&
              !IsStereoDependencyTarget(64, 64, 1, 1, false, false, true) &&
              !IsStereoDependencyTarget(512, 512, 1, 1, false, false, true) &&
              !IsStereoDependencyTarget(128, 128, 1, 1, false, false, true) &&
              !IsStereoDependencyTarget(240, 136, 2, 2, false, false, true) &&
              !IsStereoDependencyTarget(4097, 2304, 1, 1, false, false, true),
          "non-screen or tiny target accepted as a screen chain");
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

void CheckScalarLensReconstruction(const Matrix& projection) {
    std::array<std::uint8_t, 0x230> camera{};
    const auto view = Identity();
    std::memcpy(camera.data(), view.data(), 48);
    std::memcpy(camera.data() + 0x30, projection.data(), 64);
    std::memcpy(camera.data() + 0x70, projection.data(), 64);
    const std::array original_lens{projection[0], 1.0f / projection[0],
        1.0f / projection[5], 2.0f * std::atan(1.0f / projection[5]), projection[5]};
    std::memcpy(camera.data() + 0x10c, original_lens.data(), sizeof(original_lens));
    const auto original_camera = camera;
    std::vector<std::uint8_t> screen(0x3e10, 0x5a);
    const std::array inverse_extent{1.0f / 1920, 1.0f / 1080};
    const std::array centre{projection[2] * .5f, projection[6] * .5f, .5f, 0.0f};
    std::memcpy(screen.data() + 0x3dd0, inverse_extent.data(), sizeof(inverse_extent));
    std::memcpy(screen.data() + 0x3e00, centre.data(), sizeof(centre));
    const auto original_screen = screen;
    const auto value = [](const auto& bytes, size_t at) {
        float result{};
        std::memcpy(&result, bytes.data() + at, sizeof(result));
        return result;
    };
    const EyeFrustum frustum{{-1.28f, 1.0f, 1.11f, -1.19f}, true};
    Matrix projected{};
    Check(ComposeEyeProjection(projection, frustum, projected), "test lens rejected");
    CameraOverride control;
    {
        ProbeEyeScope eye{{.right = .032f}, frustum};
        Check(!control.Apply(screen, 9) && screen == original_screen,
              "screen lens changed without a validated camera in this eye draw");
        Check(control.Apply(camera, 4, false, true), "scalar lens camera rejected");
        Check(control.Apply(screen, 9), "validated screen lens rejected");
        Check(eye.ScreenLensMatches() == 1 && eye.GeometryMatches() == 1,
              "screen lens miscounted as a geometry camera");
    }
    Check(std::abs(value(camera, 0x110) - 1.0f / projected[0]) < 1e-6f &&
              std::abs(value(camera, 0x114) - 1.0f / projected[5]) < 1e-6f &&
              std::abs(value(camera, 0x10c) - projected[0]) < 1e-6f &&
              std::abs(value(camera, 0x118) - 2.0f * std::atan(1.0f / projected[5])) < 1e-6f &&
              std::abs(value(camera, 0x11c) - projected[5]) < 1e-6f,
          "scalar focal lengths do not match the eye projection");
    for (float u : {.1f, .5f, .9f}) {
        for (unsigned axis = 0; axis < 2; ++axis) {
            const float reconstructed = (2 * (u + value(screen, 0x3e00 + axis * 4)) - 1) *
                                        value(camera, 0x110 + axis * 4) * 13;
            const float expected = ((2 * u - 1) + projected[axis == 0 ? 2 : 6]) /
                                   projected[axis == 0 ? 0 : 5] * 13;
            Check(std::abs(reconstructed - expected) < 1e-5f,
                  "shader scalar reconstruction differs from inverse eye projection");
        }
    }
    for (size_t i = 0; i < screen.size(); ++i) {
        if (i < 0x3e00 || i >= 0x3e08) {
            Check(screen[i] == original_screen[i], "unrelated screen-bank bytes changed");
        }
    }
    camera = original_camera;
    screen = original_screen;
    {
        ProbeEyeScope legacy{{}, frustum, false};
        Check(control.Apply(camera, 4), "legacy A/B camera rejected");
        Check(!control.Apply(screen, 9) && screen == original_screen,
              "legacy A/B changed the screen lens");
        Check(std::equal(camera.begin() + 0x10c, camera.begin() + 0x120,
                         original_camera.begin() + 0x10c), "legacy A/B changed scalar lens");
    }
    screen = original_screen;
    screen[0x3e0b] ^= 0x40;
    const auto wrong_screen = screen;
    Check(!TransformScreenLensBank(screen, projection, frustum) && screen == wrong_screen,
          "unrecognised screen lens block changed");
    screen = original_screen;
    Check(!TransformScreenLensBank(std::span{screen.data(), size_t{0x3e07}}, projection, frustum) &&
              screen == original_screen, "truncated screen bank changed");
    Check(!TransformScreenLensBank(screen, projection, {}) && screen == original_screen,
          "screen bank changed without an eye lens");
    camera = original_camera;
    camera[0x113] ^= 0x40;
    const auto wrong_camera = camera;
    Check(TransformCameraBank(camera, 4, {}, nullptr, &frustum), "matrix lens rejected");
    Check(std::equal(camera.begin() + 0x10c, camera.begin() + 0x120,
                     wrong_camera.begin() + 0x10c), "unrecognised scalar block changed");
}

void CheckInverseSkyCamera() {
    // Captured MKW menu camera: 16:9, near 0.1, plus its camera-to-world matrix.
    const Matrix projection{1.2063f, 0, 0, 0, 0, 2.1445f, 0, 0,
                            0, 0, -1.00002f, -.200002f, 0, 0, -1, 0};
    Matrix camera = LocalTransform({.yaw = 2.72f, .pitch = -.024f});
    camera[3] = -5354.69f;
    camera[7] = 274.30f;
    camera[11] = -1697.19f;
    Check(IsRigidView(camera), "test camera is not rigid");
    Matrix inverse_projection;
    Check(InvertMatrix4(projection, inverse_projection), "test projection singular");
    const EyeFrustum frustum{{-1.28f, 1.0f, 1.11f, -1.19f}, true};
    const CameraOffset offset{.right = -.032f, .up = .01f};
    std::vector<std::uint8_t> sky(0x150, 0x3c);
    std::memcpy(sky.data() + 0xe0, inverse_projection.data(), 64);
    std::memcpy(sky.data() + 0x120, camera.data(), 48);
    const auto original = sky;
    Check(TransformInverseCameraBlocks(sky, offset, &frustum) == 1, "sky inverse camera rejected");
    for (size_t i = 0; i < sky.size(); ++i) {
        if (i < 0xe0 || i >= 0x150) {
            Check(sky[i] == original[i], "sky bank bytes outside the camera block changed");
        }
    }
    // The same camera through the established bank-4 path gives the eye's view-projection.
    std::array<std::uint8_t, 0xb0> bank{};
    const Matrix view = RigidInverse(camera);
    const Matrix vp = Multiply(projection, view);
    std::memcpy(bank.data(), view.data(), 48);
    std::memcpy(bank.data() + 0x30, vp.data(), 64);
    std::memcpy(bank.data() + 0x70, projection.data(), 64);
    Check(TransformCameraBank(bank, 4, offset, nullptr, &frustum), "reference camera rejected");
    Matrix eye_vp, eye_inverse_projection, eye_camera = Identity();
    std::memcpy(eye_vp.data(), bank.data() + 0x30, 64);
    std::memcpy(eye_inverse_projection.data(), sky.data() + 0xe0, 64);
    std::memcpy(eye_camera.data(), sky.data() + 0x120, 48);
    const auto apply = [](const Matrix& m, std::array<double, 4> v) {
        std::array<double, 4> out{};
        for (size_t row = 0; row < 4; ++row) {
            for (size_t col = 0; col < 4; ++col) {
                out[row] += m[row * 4 + col] * v[col];
            }
        }
        return out;
    };
    for (double x : {-.9, 0.0, .7}) {
        for (double y : {-.8, .3}) {
            for (double z : {.2, .999}) {
                auto point = apply(eye_inverse_projection, {x, y, z, 1});
                for (auto& value : point) {
                    value /= point[3];
                }
                const auto world = apply(eye_camera, point);
                const auto clip = apply(eye_vp, world);
                Check(std::abs(clip[0] / clip[3] - x) < 2e-3 &&
                          std::abs(clip[1] / clip[3] - y) < 2e-3,
                      "sky ray does not reproject to its eye pixel");
            }
        }
    }
    auto compact = original;
    compact.resize(0x70);
    std::memcpy(compact.data(), inverse_projection.data(), 64);
    std::memcpy(compact.data() + 0x40, camera.data(), 48);
    Check(TransformInverseCameraBlocks(compact, offset, &frustum) == 1, "bank-4 sky layout rejected");
    auto skewed = original;
    std::memcpy(skewed.data() + 0xe0, inverse_projection.data(), 64);
    Matrix scaled = camera;
    scaled[0] *= 1.2f;
    std::memcpy(skewed.data() + 0x120, scaled.data(), 48);
    const auto skewed_original = skewed;
    Check(TransformInverseCameraBlocks(skewed, offset, &frustum) == 0 && skewed == skewed_original,
          "non-rigid camera after an inverse projection changed");
    auto square = original;
    Matrix square_projection = projection;
    square_projection[5] = projection[0];
    Matrix inverse_square;
    Check(InvertMatrix4(square_projection, inverse_square), "square projection singular");
    std::memcpy(square.data() + 0xe0, inverse_square.data(), 64);
    std::memcpy(square.data() + 0x120, camera.data(), 48);
    const auto square_original = square;
    Check(TransformInverseCameraBlocks(square, offset, &frustum) == 0 && square == square_original,
          "non-main (square) inverse camera changed");
    Check(TransformInverseCameraBlocks(std::span{sky.data(), size_t{0x14f}}, offset, &frustum) == 0,
          "truncated sky block accepted");
}

void CheckCameraForms() {
    const Matrix projection{1.2063f, 0, 0, 0, 0, 2.1445f, 0, 0,
                            0, 0, -1.00002f, -.200002f, 0, 0, -1, 0};
    Matrix camera = LocalTransform({.yaw = .7f, .pitch = .1f});
    camera[3] = -553.78f;
    camera[7] = 329.18f;
    camera[11] = 298.53f;
    const Matrix view = RigidInverse(camera);
    const Matrix vp = Multiply(projection, view);
    const EyeFrustum frustum{{-1.28f, 1.0f, 1.11f, -1.19f}, true};
    const CameraOffset offset{.right = .032f};
    std::array<std::uint8_t, 0xb0> bank{};
    std::memcpy(bank.data(), view.data(), 48);
    std::memcpy(bank.data() + 0x30, vp.data(), 64);
    std::memcpy(bank.data() + 0x70, projection.data(), 64);
    Matrix near_projection = projection; // same view, shorter depth range
    near_projection[10] = -1.000667f;
    near_projection[11] = -.200067f;
    const std::array<CameraReference, 2> reference{CameraReference{view, near_projection, true},
                                                   CameraReference{view, projection, true}};
    Check(TransformCameraBank(bank, 4, offset, nullptr, &frustum), "reference bank rejected");
    Matrix eye_view = Identity(), eye_vp, eye_projection, eye_inverse_projection;
    std::memcpy(eye_view.data(), bank.data(), 48);
    std::memcpy(eye_vp.data(), bank.data() + 0x30, 64);
    std::memcpy(eye_projection.data(), bank.data() + 0x70, 64);
    Check(InvertMatrix4(eye_projection, eye_inverse_projection), "eye projection singular");
    Matrix inverse_projection;
    Check(InvertMatrix4(projection, inverse_projection), "projection singular");
    const auto transpose = [](const Matrix& m) {
        Matrix t;
        for (size_t row = 0; row < 4; ++row) {
            for (size_t col = 0; col < 4; ++col) {
                t[col * 4 + row] = m[row * 4 + col];
            }
        }
        return t;
    };
    // Layouts seen in captures: VP at 0x10 (effects), inverse projection transposed (sun),
    // camera-to-world rows at 0x1e0 (shadow mask); filler bytes elsewhere.
    std::vector<std::uint8_t> bytes(0x300, 0x41);
    std::memcpy(bytes.data() + 0x10, vp.data(), 64);
    const Matrix inverse_transposed = transpose(inverse_projection);
    std::memcpy(bytes.data() + 0x80, inverse_transposed.data(), 64);
    std::memcpy(bytes.data() + 0x1e0, camera.data(), 48);
    const auto original = bytes;
    Check(TransformCameraForms(bytes, reference, offset, &frustum) == 3, "camera forms missed");
    const auto block = [&](size_t at, size_t rows) {
        Matrix m = Identity();
        std::memcpy(m.data(), bytes.data() + at, rows * 16);
        return m;
    };
    const auto near = [](const Matrix& a, const Matrix& b, size_t rows) {
        for (size_t i = 0; i < rows * 4; ++i) {
            if (std::abs(a[i] - b[i]) > 1e-3f * (1 + std::abs(b[i]))) {
                return false;
            }
        }
        return true;
    };
    Check(near(block(0x10, 4), eye_vp, 4), "VP block is not the eye VP");
    Check(near(block(0x80, 4), transpose(eye_inverse_projection), 4),
          "transposed inverse projection is not the eye's");
    Check(near(block(0x1e0, 3), RigidInverse(eye_view), 3), "camera rows are not the eye camera");
    for (size_t i = 0; i < bytes.size(); ++i) {
        const bool inside = (i >= 0x10 && i < 0x50) || (i >= 0x80 && i < 0xc0) ||
                            (i >= 0x1e0 && i < 0x210);
        if (!inside) {
            Check(bytes[i] == original[i], "camera forms changed unrelated bytes");
        }
    }
    auto other = original;
    Matrix moved = camera;
    moved[3] += 5;
    std::memcpy(other.data() + 0x1e0, moved.data(), 48);
    std::memcpy(other.data() + 0x10, Multiply(projection, RigidInverse(moved)).data(), 64);
    std::memset(other.data() + 0x80, 0x41, 64);
    const auto other_original = other;
    Check(TransformCameraForms(other, reference, offset, &frustum) == 0 && other == other_original,
          "another camera's matrices were replaced");
    // Shadow receivers: UV + view depth -> world. Captured MKW block for this layout, then the
    // eye block must send every eye pixel/depth to the world point the eye VP projects there.
    {
        const auto uv_block = [](const Matrix& c, const Matrix& p) {
            Matrix m = Identity();
            for (size_t row = 0; row < 3; ++row) {
                m[row * 4] = c[row * 4] * -2.0f / p[0];
                m[row * 4 + 1] = c[row * 4 + 1] * 2.0f / p[5];
                m[row * 4 + 2] = c[row * 4] * (1.0f - p[2]) / p[0] -
                                 c[row * 4 + 1] * (1.0f + p[6]) / p[5] + c[row * 4 + 2];
                m[row * 4 + 3] = c[row * 4 + 3];
            }
            return m;
        };
        std::vector<std::uint8_t> shadow(0x140, 0x41);
        const Matrix canonical_rays = uv_block(camera, projection);
        std::memcpy(shadow.data() + 0x10, vp.data(), 64);
        std::memcpy(shadow.data() + 0x50, canonical_rays.data(), 48);
        const auto shadow_original = shadow;
        Check(TransformCameraForms(shadow, reference, offset, &frustum) == 2,
              "shadow receiver camera blocks missed");
        Check(std::memcmp(shadow.data() + 0x80, shadow_original.data() + 0x80, 0xc0) == 0 &&
                  std::memcmp(shadow.data(), shadow_original.data(), 0x10) == 0,
              "shadow receiver bytes outside the camera blocks changed");
        Matrix rays = Identity();
        std::memcpy(rays.data(), shadow.data() + 0x50, 48);
        for (double u : {.1, .5, .93}) {
            for (double v : {.05, .6}) {
                for (double depth : {-.5, -40.0, -900.0}) {
                    // world = position + depth * (col0 * u + col1 * v + col2), depth = view z.
                    std::array<double, 4> world{0, 0, 0, 1};
                    for (size_t row = 0; row < 3; ++row) {
                        world[row] = rays[row * 4 + 3] +
                                     depth * (rays[row * 4] * u + rays[row * 4 + 1] * v +
                                              rays[row * 4 + 2]);
                    }
                    std::array<double, 4> clip{};
                    for (size_t row = 0; row < 4; ++row) {
                        for (size_t col = 0; col < 4; ++col) {
                            clip[row] += static_cast<double>(eye_vp[row * 4 + col]) * world[col];
                        }
                    }
                    Check(std::abs(clip[0] / clip[3] - (2 * u - 1)) < 3e-3 &&
                              std::abs(clip[1] / clip[3] - (1 - 2 * v)) < 3e-3 &&
                              std::abs(clip[3] + depth) < 2e-3 * (1 - depth),
                          "shadow receiver ray does not land on its eye pixel");
                }
            }
        }
    }
    // Two references sharing a view must not offset a block twice, and each view-projection
    // keeps its own depth rows.
    auto single = original, both = original;
    const Matrix near_vp = Multiply(near_projection, view);
    std::memcpy(single.data() + 0x100, near_vp.data(), 64);
    std::memcpy(both.data() + 0x100, near_vp.data(), 64);
    Check(TransformCameraForms(single, std::span{reference}.subspan(1), offset, &frustum) == 3,
          "single reference missed its forms");
    Check(TransformCameraForms(both, reference, offset, &frustum) == 4,
          "second camera's view-projection missed");
    Check(std::memcmp(single.data(), both.data(), 0x100) == 0 &&
              std::memcmp(single.data() + 0x140, both.data() + 0x140, 0x300 - 0x140) == 0,
          "shared-view blocks differ between one and two references");
    Matrix eye_near_projection, eye_near_vp;
    Check(ComposeEyeProjection(near_projection, frustum, eye_near_projection),
          "near eye projection rejected");
    std::memcpy(eye_near_vp.data(), both.data() + 0x100, 64);
    Check(near(eye_near_vp, Multiply(eye_near_projection, eye_view), 4) &&
              std::memcmp(single.data() + 0x100, near_vp.data(), 64) == 0,
          "near-range view-projection handled wrongly");
    Check(TransformCameraForms(bytes, std::array<CameraReference, 2>{}, offset, &frustum) == 0,
          "camera forms used an invalid reference");
}

void CheckCameraFormCache() {
    const Matrix projection{1.2063f, 0, 0, 0, 0, 2.1445f, 0, 0,
                            0, 0, -1.00002f, -.200002f, 0, 0, -1, 0};
    Matrix camera = LocalTransform({.yaw = .7f, .right = 80.0f, .up = 130.0f});
    std::array refs{CameraReference{RigidInverse(camera), projection, true}};
    EyeFrustum lens{{-1.28f, 1, 1.11f, -1.19f}, true};
    for (size_t trial = 0; trial < 12; ++trial) {
        if (trial == 4) {
            lens.tangent[2] += .1f;
        } else if (trial == 6) {
            camera[3] += 10;
            refs[0].view = RigidInverse(camera);
        } else if (trial == 8) {
            refs[0].projection[0] *= .9f;
            refs[0].projection[5] *= .9f;
        }
        const CameraOffset offset{.right = trial % 2 ? .032f : -.032f};
        const auto forms = BuildCameraForms(refs, offset, &lens);
        std::vector<std::uint8_t> bank(forms.size() * 80, 0x41), expected = bank;
        for (size_t i = 0; i < forms.size(); ++i) {
            std::memcpy(bank.data() + i * 80, forms[i].from.data(), forms[i].rows * 16);
            std::memcpy(expected.data() + i * 80, forms[i].to.data(), forms[i].rows * 16);
        }
        Check(TransformCameraForms(bank, refs, offset, &lens) == forms.size() && bank == expected,
              "camera form cache reused another camera/eye/frustum or changed bank padding");
    }
}

// The forms scan rejects on the first float before copying a block. It must remain byte-for-byte
// identical to the original full-copy comparison, including form order, overlaps and tolerance.
void CheckCameraFormScanEquivalence() {
    const Matrix projection{1.2063f, 0, 0, 0, 0, 2.1445f, 0, 0,
                            0, 0, -1.00002f, -.200002f, 0, 0, -1, 0};
    Matrix near_projection = projection;
    near_projection[10] = -1.000667f;
    near_projection[11] = -.200067f;
    const Matrix camera = LocalTransform({.yaw = .4f, .pitch = -.05f, .right = -310, .up = 42});
    const std::array refs{CameraReference{RigidInverse(camera), near_projection, true},
                          CameraReference{RigidInverse(camera), projection, true}};
    const EyeFrustum lens{{-1.28f, 1, 1.11f, -1.19f}, true};
    const CameraOffset offset{.right = .032f};
    const auto forms = BuildCameraForms(refs, offset, &lens);
    const auto reference_scan = [&](std::vector<std::uint8_t>& bytes) {
        size_t count = 0;
        for (size_t at = 0; at + 48 <= bytes.size();) {
            size_t matched_rows = 0;
            for (const CameraForm& form : forms) {
                const size_t length = form.rows * 16;
                if (at + length > bytes.size()) {
                    continue;
                }
                std::array<float, 16> block{};
                std::memcpy(block.data(), bytes.data() + at, length);
                bool equal = true;
                for (size_t i = 0; equal && i < form.rows * 4; ++i) {
                    const float expected = form.from[i];
                    equal = std::isfinite(block[i]) &&
                            std::abs(block[i] - expected) <= 1e-4f * (1.0f + std::abs(expected));
                }
                if (equal) {
                    std::memcpy(bytes.data() + at, form.to.data(), length);
                    matched_rows = form.rows;
                    break;
                }
            }
            if (matched_rows == 0) {
                // A placement: a reference view's rotation with another translation.
                std::array<float, 12> block;
                std::memcpy(block.data(), bytes.data() + at, sizeof(block));
                for (const CameraReference& reference : refs) {
                    bool rotation = true;
                    for (const size_t i : {0u, 1u, 2u, 4u, 5u, 6u, 8u, 9u, 10u}) {
                        rotation = rotation && std::isfinite(block[i]) &&
                                   std::abs(block[i] - reference.view[i]) <=
                                       1e-4f * (1.0f + std::abs(reference.view[i]));
                    }
                    if (!rotation || !std::isfinite(block[3]) || !std::isfinite(block[7]) ||
                        !std::isfinite(block[11]) ||
                        (block[3] == 0 && block[7] == 0 && block[11] == 0)) {
                        continue;
                    }
                    Matrix placed = Identity();
                    std::memcpy(placed.data(), block.data(), sizeof(block));
                    const Matrix eye_placed =
                        Multiply(RigidInverse(LocalTransform(offset)), placed);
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
    };
    std::uint32_t seed = 12345;
    const auto next = [&] {
        seed = seed * 1664525u + 1013904223u;
        return seed;
    };
    size_t total_matches = 0;
    for (size_t trial = 0; trial < 3000; ++trial) {
        const std::array<size_t, 6> sizes{0x30, 0x70, 0xb0, 0x140, 0x300, 0x360};
        std::vector<std::uint8_t> bytes(sizes[next() % sizes.size()]);
        for (size_t at = 0; at < bytes.size(); at += 4) {
            const float value = static_cast<float>(static_cast<int>(next() % 2001) - 1000) / 7.0f;
            std::memcpy(bytes.data() + at, &value, 4);
        }
        const size_t inserts = next() % 6;
        for (size_t n = 0; n < inserts; ++n) {
            const CameraForm& form = forms[next() % forms.size()];
            const size_t at = (next() % (bytes.size() / 16)) * 16;
            Matrix from = form.from;
            switch (next() % 5) {
            case 1: // just inside or outside the tolerance on element 0 or a later element
                from[(next() % 2) ? 0 : (next() % (form.rows * 4))] +=
                    ((next() % 2) ? .9e-4f : 1.1e-4f) * (1.0f + std::abs(from[0]));
                break;
            case 2:
                from[next() % (form.rows * 4)] = std::numeric_limits<float>::quiet_NaN();
                break;
            case 3:
                from[0] = std::numeric_limits<float>::infinity();
                break;
            default:
                break;
            }
            // Partial copies at the end of the bank test the length bound.
            const size_t length = std::min(form.rows * 16, bytes.size() - at);
            std::memcpy(bytes.data() + at, from.data(), length);
        }
        auto expected = bytes;
        const size_t expected_count = reference_scan(expected);
        const size_t actual_count = TransformCameraForms(bytes, refs, offset, &lens);
        total_matches += actual_count;
        Check(actual_count == expected_count && bytes == expected,
               "prefiltered camera-form scan differs from the full comparison");
    }
    Check(total_matches > 1000, "camera-form equivalence test exercised too few matches");
}

void CheckShadowMaskLens() {
    const Matrix projection{1.2063f, 0, 0, 0, 0, 2.1445f, 0, 0,
                            0, 0, -1.00002f, -.200002f, 0, 0, -1, 0};
    const Matrix camera = LocalTransform({.yaw = .6f, .up = 300.0f});
    const std::array references{CameraReference{RigidInverse(camera), projection, true}};
    std::vector<std::uint8_t> bank(0x300, 0x41);
    std::memcpy(bank.data() + 0x1e0, camera.data(), 48);
    const std::array canonical_lens{0.0f, 0.0f, 1 / projection[0], 1 / projection[5]};
    std::memcpy(bank.data() + 0x280, canonical_lens.data(), sizeof(canonical_lens));
    const auto original = bank;
    for (const EyeFrustum frustum : {EyeFrustum{{-1.28f, 1, 1.11f, -1.19f}, true},
                                     EyeFrustum{{-1, 1.28f, 1.11f, -1.19f}, true}}) {
        bank = original;
        Check(TransformShadowMaskLens(bank, references, frustum), "shadow-mask lens rejected");
        Matrix eye;
        Check(ComposeEyeProjection(projection, frustum, eye), "eye projection rejected");
        std::array<float, 4> lens;
        std::memcpy(lens.data(), bank.data() + 0x280, sizeof(lens));
        for (double x : {-.8, .0, .9}) {
            for (double y : {-.7, .2}) {
                const double ray_x = -x * lens[2] - lens[0];
                const double ray_y = -y * lens[3] - lens[1];
                // Native vertex shader's ray, at view z = -1, through the eye projection.
                Check(std::abs(-eye[0] * ray_x - eye[2] - x) < 1e-5 &&
                          std::abs(-eye[5] * ray_y - eye[6] - y) < 1e-5,
                      "shadow-mask ray centre is not in tangent units");
            }
        }
        Check(std::memcmp(bank.data(), original.data(), 0x280) == 0 &&
                  std::memcmp(bank.data() + 0x290, original.data() + 0x290, 0x70) == 0,
              "shadow-mask lens changed unrelated bytes");
    }
    const EyeFrustum frustum{{-1.28f, 1, 1.11f, -1.19f}, true};
    bank = original;
    Check(!TransformShadowMaskLens(std::span{bank}.first(0x28f), references, frustum) &&
              bank == original, "truncated shadow-mask bank changed");
    const float bad_centre = .5f;
    std::memcpy(bank.data() + 0x280, &bad_centre, sizeof(bad_centre));
    const auto unrelated = bank;
    Check(!TransformShadowMaskLens(bank, references, frustum) && bank == unrelated,
          "nonmatching shadow lens changed");
    bank = original;
    const float other_position = camera[3] + 100;
    std::memcpy(bank.data() + 0x1ec, &other_position, sizeof(other_position));
    const auto other = bank;
    Check(!TransformShadowMaskLens(bank, references, frustum) && bank == other,
          "another camera's shadow lens changed");
    Check(!TransformShadowMaskLens(bank, std::array<CameraReference, 1>{}, frustum),
          "shadow lens accepted invalid references");
}

void CheckUiCamera() {
    const Matrix original{1.3579952f, 0, 0, 0, 0, 2.4142134f, 0, 0,
                          0, 0, -1.0002f, 1301.9358f, 0, 0, -1, 1303.6753f};
    const auto apply = [](const Matrix& m, const std::array<double, 4>& v) {
        std::array<double, 4> c{};
        for (size_t row = 0; row < 4; ++row) {
            for (size_t col = 0; col < 4; ++col) {
                c[row] += m[row * 4 + col] * v[col];
            }
        }
        return c;
    };
    for (size_t eye = 0; eye < 2; ++eye) {
        const EyeFrustum lens = eye ? EyeFrustum{{-1, 1.28f, 1.11f, -1.19f}, true} :
                                      EyeFrustum{{-1.28f, 1, 1.11f, -1.19f}, true};
        const float eye_x = eye ? .032f : -.032f;
        std::vector<std::uint8_t> bank(0x300, 0x41);
        std::memcpy(bank.data(), original.data(), 64);
        const auto canonical = bank;
        Check(TransformUiCamera(bank, lens, eye_x), "validated UI camera rejected");
        Matrix transformed, projection;
        std::memcpy(transformed.data(), bank.data(), 64);
        const Matrix p{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1.0002f, -.20002f, 0, 0, -1, 0};
        Check(ComposeEyeProjection(p, lens, projection), "UI eye lens rejected");
        for (double x : {-900.0, 0.0, 900.0}) {
            for (double y : {-500.0, 0.0, 500.0}) {
                const auto source = apply(original, {x, y, 0, 1});
                const auto actual = apply(transformed, {x, y, 0, 1});
                const auto panel = apply(projection,
                    {2 * .8 * source[0] / source[3] - eye_x,
                     2 * .45 * source[1] / source[3], -2, 1});
                Check(std::abs(actual[0] / actual[3] - panel[0] / panel[3]) < 1e-5 &&
                          std::abs(actual[1] / actual[3] - panel[1] / panel[3]) < 1e-5,
                      "UI does not project as a 2m binocular panel");
                Check(actual[2] == source[2] && actual[3] == source[3],
                      "UI depth or clip W changed");
            }
        }
        Check(std::memcmp(bank.data() + 64, canonical.data() + 64, bank.size() - 64) == 0,
              "UI camera changed material bytes");
        Matrix model = Identity();
        model[0] = .7f * std::cos(.1f);
        model[1] = .7f * std::sin(.1f);
        model[4] = model[1];
        model[5] = -model[0];
        model[3] = -740;
        model[7] = 350;
        const Matrix glyph = Multiply(original, model);
        auto glyph_bank = canonical;
        std::memcpy(glyph_bank.data(), glyph.data(), 64);
        Check(TransformUiCamera(glyph_bank, lens, eye_x, true), "combined UI glyph VP rejected");
        Matrix glyph_eye;
        std::memcpy(glyph_eye.data(), glyph_bank.data(), 64);
        const Matrix expected_glyph = Multiply(transformed, model);
        for (size_t i = 0; i < 16; ++i) {
            Check(std::abs(glyph_eye[i] - expected_glyph[i]) < 1e-5f * (1 + std::abs(expected_glyph[i])),
                  "glyph and icon UI cameras are not on the same panel");
        }
        auto unrelated = canonical;
        const float other_distance = 50;
        std::memcpy(unrelated.data() + 60, &other_distance, 4);
        const auto saved = unrelated;
        Check(!TransformUiCamera(unrelated, lens, eye_x) && unrelated == saved,
              "unrecognized camera treated as UI");
        Check(!TransformUiCamera(std::span{bank}.first(63), lens, eye_x) &&
                  !TransformUiCamera(bank, EyeFrustum{}, eye_x),
              "invalid or truncated UI camera accepted");
    }
}

void CheckRaceNearPlane() {
    Matrix p{.88295f, 0, 0, 0, 0, 1.5696889f, -.18f, 0,
             0, 0, -1.00004f, -.400008f, 0, 0, -1, 0};
    const EyeFrustum lens{{-1.28f, 1, 1.11f, -1.19f}, true};
    const Matrix view = RigidInverse(LocalTransform({.yaw = .4f, .right = 100.0f, .up = 3.0f}));
    for (float far_plane : {10000.f, 300.f}) {
        for (int step = 1; step <= 10; ++step) {
            const float near_plane = step * .1f;
            p[10] = -(far_plane + near_plane) / (far_plane - near_plane);
            p[11] = -2.f * far_plane * near_plane / (far_plane - near_plane);
            Check(IsChaseProjection(p), "moving race projection rejected");
            for (unsigned bank : {4u, 8u}) {
                std::array<std::uint8_t, 0xc0> bytes{};
                const Matrix vp = Multiply(p, view);
                const size_t p_at = bank == 4 ? 0x70 : 0x40;
                std::memcpy(bytes.data(), view.data(), bank == 4 ? 48 : 64);
                std::memcpy(bytes.data() + (bank == 4 ? 0x30 : 0x80), vp.data(), 64);
                std::memcpy(bytes.data() + p_at, p.data(), 64);
                Check(TransformCameraBank(bytes, bank, {.right = .032f}, nullptr, &lens),
                      "race camera bank did not transform");
                Matrix eye;
                std::memcpy(eye.data(), bytes.data() + p_at, 64);
                Check(eye[10] == p[10] && eye[11] == p[11] && eye[14] == p[14] && eye[15] == p[15],
                      "race camera lost its depth range");
            }
            Matrix inverse;
            Check(InvertMatrix4(p, inverse), "race projection singular");
            const Matrix camera = RigidInverse(view);
            std::array<std::uint8_t, 0x70> sky;
            std::memcpy(sky.data(), inverse.data(), 64);
            std::memcpy(sky.data() + 0x40, camera.data(), 48);
            Check(TransformInverseCameraBlocks(sky, {.right = -.032f}, &lens) == 1,
                  "race inverse sky camera rejected");
        }
    }
    Matrix preview = p;
    preview[6] = 0;
    preview[11] *= .3f;
    Check(!IsMainCameraProjection(preview), "unrelated near-0.3 camera accepted");
    for (const float near_plane : {.05f, 1.5f, 10.0f}) {
        Matrix unrelated = p;
        unrelated[11] = p[11] * near_plane;
        Check(!IsMainCameraProjection(unrelated), "camera with a near plane out of range accepted");
    }
    Matrix square = p;
    square[5] = square[0];
    Check(!IsMainCameraProjection(square), "square camera accepted");
}

void CheckMenuPreviewPanel() {
    const Matrix projection{2.0992775f, 0, 0, 0, 0, 3.7320509f, 0, 0,
                            0, 0, -1.00002f, -.200002f, 0, 0, -1, 0};
    const Matrix view = RigidInverse(LocalTransform({.yaw = .3f, .right = 8, .up = 2}));
    const Matrix previous_view = RigidInverse(LocalTransform({.yaw = .25f, .right = 7, .up = 2}));
    const EyeFrustum lens{{-1.28f, 1, 1.11f, -1.19f}, true};
    for (float eye_x : {-.032f, .032f}) {
        std::array<std::uint8_t, 0x360> bytes{};
        std::memcpy(bytes.data(), view.data(), 48);
        const Matrix vp = Multiply(projection, view);
        std::memcpy(bytes.data() + 0x30, vp.data(), 64);
        std::memcpy(bytes.data() + 0x70, projection.data(), 64);
        std::memcpy(bytes.data() + 0x150, previous_view.data(), 48);
        const Matrix previous_vp = Multiply(projection, previous_view);
        std::memcpy(bytes.data() + 0x180, previous_vp.data(), 64);
        std::memcpy(bytes.data() + 0x1c0, projection.data(), 64);
        const auto canonical = bytes;
        Check(TransformCameraBank(bytes, 4, {.right = 1000, .up = -500}, nullptr, &lens, true,
                                  &eye_x),
              "menu preview camera rejected");
        Check(std::memcmp(bytes.data(), canonical.data(), 48) == 0 &&
                  std::memcmp(bytes.data() + 0x150, canonical.data() + 0x150, 48) == 0,
              "menu preview inherited driver-eye translation");
        Matrix panel, actual_projection, actual_vp;
        Check(ComposePanelProjection(projection, lens, eye_x, panel),
              "menu panel projection rejected");
        std::memcpy(actual_projection.data(), bytes.data() + 0x70, 64);
        std::memcpy(actual_vp.data(), bytes.data() + 0x30, 64);
        const Matrix expected_vp = Multiply(panel, view);
        for (size_t i = 0; i < 16; ++i) {
            Check(std::abs(actual_projection[i] - panel[i]) < 1e-5f &&
                      std::abs(actual_vp[i] - expected_vp[i]) < 1e-5f,
                  "menu preview does not use the binocular panel");
        }
        Check(actual_projection[10] == projection[10] &&
                  actual_projection[11] == projection[11] &&
                  actual_projection[14] == projection[14] && actual_projection[15] == 0,
              "menu preview changed its depth mapping");
        Matrix actual_previous;
        std::memcpy(actual_previous.data(), bytes.data() + 0x1c0, 64);
        Check(actual_previous == panel, "menu preview history uses a different panel");
    }
    std::array<std::uint8_t, 0xb0> race{};
    const Matrix race_projection{.88295f, 0, 0, 0, 0, 1.5696889f, -.18f, 0,
                                 0, 0, -1.00004f, -.400008f, 0, 0, -1, 0};
    std::memcpy(race.data(), view.data(), 48);
    const Matrix race_vp = Multiply(race_projection, view);
    std::memcpy(race.data() + 0x30, race_vp.data(), 64);
    std::memcpy(race.data() + 0x70, race_projection.data(), 64);
    const auto original = race;
    const float eye_x = .032f;
    Check(!TransformCameraBank(race, 4, {}, nullptr, &lens, true, &eye_x) && race == original,
          "race camera misclassified as a menu preview");
    Check(IsStereoUiBootstrapTarget(1920, 1080, 1, 1, false),
          "validated fullscreen UI bootstrap rejected");
    Check(!IsStereoUiBootstrapTarget(1920, 1080, 1, 2, true) &&
              !IsStereoUiBootstrapTarget(960, 540, 1, 1, false) &&
              !IsStereoUiBootstrapTarget(1920, 1080, 2, 2, false),
          "unsafe UI bootstrap target accepted");
}

void CheckCompactDepthCamera() {
    const Matrix projection{1.2063f, 0, 0, 0, 0, 2.1445f, -.18f, 0,
                            0, 0, -1.00002f, -.200002f, 0, 0, -1, 0};
    const Matrix camera = LocalTransform({.yaw = .6f, .right = -4409, .up = 356, .forward = 1583});
    const std::array references{CameraReference{RigidInverse(camera), projection, true}};
    std::array<std::uint8_t, 0x90> original{};
    std::fill(original.begin(), original.end(), 0x41);
    std::memcpy(original.data(), camera.data(), 48);
    const std::array lens{1 / projection[0], 1 / projection[5], projection[2] * .5f,
                          projection[6] * .5f};
    const std::array position{camera[3], camera[7], camera[11]};
    std::memcpy(original.data() + 0x30, lens.data(), sizeof(lens));
    std::memcpy(original.data() + 0x40, position.data(), sizeof(position));
    const EyeFrustum left{{-1.28f, 1, 1.11f, -1.19f}, true};
    for (const auto frustum : {left, MirrorFrustum(left)}) {
        for (float eye_x : {-.032f, .032f}) {
            const CameraOffset offset{.pitch = .1f, .right = eye_x, .forward = 5.5f};
            auto bytes = original;
            Check(TransformCompactDepthCamera(bytes, references, offset, frustum),
                  "compact compute camera rejected");
            const auto eye_camera = Multiply(camera, LocalTransform(offset));
            Check(std::memcmp(bytes.data(), eye_camera.data(), 48) == 0,
                  "compact depth rays use the wrong eye camera");
            Matrix eye_projection;
            Check(ComposeEyeProjection(projection, frustum, eye_projection), "compact eye lens failed");
            const std::array expected_lens{1 / eye_projection[0], 1 / eye_projection[5],
                                           eye_projection[2] * .5f, eye_projection[6] * .5f};
            const std::array expected_position{eye_camera[3], eye_camera[7], eye_camera[11]};
            Check(std::memcmp(bytes.data() + 0x30, expected_lens.data(), sizeof(expected_lens)) == 0 &&
                      std::memcmp(bytes.data() + 0x40, expected_position.data(), sizeof(expected_position)) == 0,
                  "compact lens/eye position stayed canonical");
            Check(std::equal(bytes.begin() + 0x4c, bytes.end(), original.begin() + 0x4c),
                  "compact camera changed depth/fog/material constants");
            CameraOverride control;
            control.NoteReference(references[0]);
            ProbeEyeScope scope{offset, frustum};
            auto uploaded = original;
            Check(control.Apply(uploaded, 3, true) && uploaded == bytes &&
                      scope.ScreenLensMatches() == 1,
                  "compute upload did not use the validated compact camera path");
            compact_depth_camera.store(false);
            uploaded = original;
            Check(!control.Apply(uploaded, 3, true) && uploaded == original,
                  "disabled compact camera still partially transforms the bank");
            compact_depth_camera.store(true);
        }
    }
    for (size_t at : {0u, 0x30u, 0x38u, 0x40u}) {
        auto invalid = original;
        const float bad = std::numeric_limits<float>::quiet_NaN();
        std::memcpy(invalid.data() + at, &bad, sizeof(bad));
        const auto before = invalid;
        Check(!TransformCompactDepthCamera(invalid, references, {}, left) && invalid == before,
              "compact camera accepted malformed camera/lens/position");
    }
    auto short_bank = original;
    Check(!TransformCompactDepthCamera(std::span{short_bank}.first(0x80), references, {}, left) &&
              short_bank == original,
          "compact camera accepted the wrong bank size");
    Check(!TransformCompactDepthCamera(short_bank, std::array<CameraReference, 1>{}, {}, left) &&
              short_bank == original,
          "compact camera changed an unrecognized camera");
}

void CheckFallbackPanel() {
    const EyeFrustum left{{-1.28f, 1.0f, 1.11f, -1.19f}, true};
    for (const auto lens : {left, MirrorFrustum(left)}) {
        std::array<float, 4> terms{};
        Check(ProjectionTerms(lens, terms), "panel lens rejected");
        for (float eye_x : {-.034f, .034f}) {
            Matrix mapped{};
            Check(ComposePanelProjection(Identity(), lens, eye_x, mapped), "panel remap failed");
            for (float x : {-1.0f, 0.0f, 1.0f}) {
                for (float y : {-1.0f, 0.0f, 1.0f}) {
                    const float quad_x = (terms[0] * (x * UiPanelHalfWidth - eye_x) -
                                          terms[1] * UiPanelDistance) / UiPanelDistance;
                    const float quad_y = (terms[2] * y * UiPanelHalfHeight -
                                          terms[3] * UiPanelDistance) / UiPanelDistance;
                    Check(std::abs(quad_x - (mapped[0] * x + mapped[3])) < 1e-6f &&
                              std::abs(quad_y - (mapped[5] * y + mapped[7])) < 1e-6f,
                          "fallback quad does not match the stereo UI panel");
                }
            }
        }
    }
    Check(std::abs(UiPanelHalfWidth / UiPanelHalfHeight - 16.0f / 9.0f) < 1e-6f,
          "fallback panel changed aspect ratio");
    unsigned bounded = 3600, session = 0;
    for (unsigned frame = 1; frame <= 10000; ++frame) {
        Check(!ConsumeLiveFrame(session) && session == 0, "session stereo expired or underflowed");
        if (frame <= 3600) {
            Check(ConsumeLiveFrame(bounded) == (frame == 3600), "bounded limit expired early/late");
        }
    }
}

void CheckHistoryCamera(const Matrix& projection) {
    Matrix view = LocalTransform({.yaw = .3f, .pitch = -.1f});
    view[3] = -100; view[7] = -20; view[11] = -300;
    Matrix previous = view;
    previous[3] -= 1.5f;
    std::array<std::uint8_t, 0x260> bank{};
    const Matrix vp = Multiply(projection, view), previous_vp = Multiply(projection, previous);
    std::memcpy(bank.data(), view.data(), 48);
    std::memcpy(bank.data() + 0x30, vp.data(), 64);
    std::memcpy(bank.data() + 0x70, projection.data(), 64);
    std::memcpy(bank.data() + 0x150, previous.data(), 48);
    std::memcpy(bank.data() + 0x180, previous_vp.data(), 64);
    std::memcpy(bank.data() + 0x1c0, projection.data(), 64);
    const auto matrix = [](const auto& bytes, size_t at, size_t size = 64) {
        Matrix m = Identity();
        std::memcpy(m.data(), bytes.data() + at, size);
        return m;
    };
    const auto close = [](const Matrix& a, const Matrix& b) {
        for (size_t i = 0; i < 16; ++i) {
            if (std::abs(a[i] - b[i]) > 1e-3f * (1 + std::abs(b[i]))) {
                return false;
            }
        }
        return true;
    };
    const auto moved = [](const Matrix& a, const Matrix& b) {
        for (size_t i = 0; i < 16; ++i) {
            if (std::abs(a[i] - b[i]) > 1e-3f) {
                return true;
            }
        }
        return false;
    };
    const EyeFrustum left{{-1.28f, 1.0f, 1.11f, -1.19f}, true};
    const EyeFrustum right = MirrorFrustum(left);
    const CameraOffset right_eye{.right = .032f}, left_eye{.right = -.032f};

    // The sampled history is the game's own render: its previous cameras stay the game's.
    auto game = bank;
    const CameraOffset none{};
    Check(TransformCameraBank(game, 4, right_eye, &none, &right, true, nullptr, nullptr),
          "game-history eye rejected");
    Check(moved(matrix(game, 0, 48), view), "current eye camera unchanged");
    Check(close(matrix(game, 0x150, 48), previous) && close(matrix(game, 0x180), previous_vp) &&
              std::equal(game.begin() + 0x1c0, game.begin() + 0x200, bank.begin() + 0x1c0),
          "game history was moved to the eye camera");

    // The history is the left eye's render: both eyes reproject against the left camera.
    Matrix left_projection;
    Check(ComposeEyeProjection(projection, left, left_projection), "left lens rejected");
    const Matrix left_previous =
        RigidInverse(Multiply(RigidInverse(previous), LocalTransform(left_eye)));
    auto eye = bank;
    Check(TransformCameraBank(eye, 4, right_eye, &left_eye, &right, true, nullptr, &left),
          "left-history eye rejected");
    Check(close(matrix(eye, 0x150, 48), left_previous) &&
              close(matrix(eye, 0x1c0), left_projection) &&
              close(matrix(eye, 0x180), Multiply(left_projection, left_previous)),
          "previous camera does not describe the left history");

    // Legacy: without a history camera, history follows this eye's own camera and lens.
    auto legacy = bank;
    Matrix right_projection;
    Check(ComposeEyeProjection(projection, right, right_projection), "right lens rejected");
    Check(TransformCameraBank(legacy, 4, right_eye, nullptr, &right), "legacy eye rejected");
    Check(close(matrix(legacy, 0x1c0), right_projection) &&
              close(matrix(legacy, 0x150, 48),
                    RigidInverse(Multiply(RigidInverse(previous), LocalTransform(right_eye)))),
          "legacy history changed");

    // Scopes carry the history into the uploaded private copy.
    CameraOverride control;
    auto scoped = bank;
    {
        ProbeEyeScope scope{right_eye, right};
        scope.History(left_eye, left);
        Check(control.Apply(scoped, 4, false, true), "history eye upload rejected");
    }
    Check(scoped == eye, "history scope differs from the direct transform");

    // A plain eye scope records nothing; the canonical one keeps detection and references.
    auto plain = bank;
    {
        ProbeEyeScope scope{right_eye, right};
        Check(control.Apply(plain, 4, false, true), "plain eye rejected");
    }
    Check(control.detected_geometry.load() == 0 && !control.references[0].valid,
          "a private eye upload was recorded as the canonical camera");
    auto canonical = bank;
    {
        ProbeEyeScope scope{left_eye, left};
        scope.Canonical();
        Check(control.Apply(canonical, 4, false, true), "canonical left upload rejected");
        Check(scope.GeometryMatches() == 1, "canonical left camera not counted");
    }
    Check(control.detected_geometry.load() == 1 && control.references[0].valid &&
              close(control.references[0].view, view) &&
              control.references[0].projection == projection,
          "canonical left lost the original camera reference");
    Check(moved(matrix(canonical, 0, 48), view), "canonical upload not drawn as the left eye");

    GeometryProbeSettings settings{};
    for (bool enabled : {false, true}) {
        for (bool rendering : {false, true}) {
            for (bool scene : {false, true}) {
                settings.canonical_left = enabled;
                Check(UseCanonicalLeft(settings, rendering, scene) == (enabled && rendering && scene),
                      "canonical-left frame policy is unsafe");
            }
        }
    }
    Check(!GeometryProbeSettings{}.canonical_left && !GeometryProbeSettings{}.history_camera &&
              !GeometryProbeSettings{}.camera_compute && !GeometryProbeSettings{}.screen_chain,
          "experimental stereo modes must default off");
}

// A point through a matrix, as the shaders do it: every row with the vector.
std::array<double, 4> Through(const Matrix& m, const std::array<double, 4>& v) {
    std::array<double, 4> out{};
    for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) {
            out[row] += static_cast<double>(m[row * 4 + column]) * v[column];
        }
    }
    return out;
}

bool Near(double value, double expected, double tolerance) {
    return std::abs(value - expected) <= tolerance * (1.0 + std::abs(expected));
}

const Matrix RaceProjection{.882948f, 0, 0, 0, 0, 1.569685f, -.18f, 0,
                            0, 0, -1.00002f, -.200002f, 0, 0, -1, 0};

void CheckShadowCascades() {
    const Matrix camera = LocalTransform({.yaw = .6f, .pitch = -.15f, .right = -440, .up = 35,
                                          .forward = 158});
    const std::array references{CameraReference{RigidInverse(camera), RaceProjection, true}};
    // World to shadow map, a cascade each; all end in the same unit row.
    std::array<Matrix, 3> shadow;
    for (size_t i = 0; i < 3; ++i) {
        const float scale = 1.0f / static_cast<float>(1 << i);
        shadow[i] = {.01f * scale, .002f * scale, -.003f * scale, 40,
                     .004f * scale, -.02f * scale, .001f * scale, 30,
                     .0005f * scale, .0007f * scale, -.001f * scale, 3,
                     .6f, -.8f, 0, 500};
    }
    const std::array<float, 3> sun{0, -.8164966f, -.5773503f};
    std::array<std::uint8_t, 0x300> original{};
    std::fill(original.begin(), original.end(), 0x41);
    for (size_t i = 0; i < 3; ++i) {
        const Matrix from_view = Multiply(shadow[i], camera);
        std::memcpy(original.data() + i * 0x40, from_view.data(), 64);
    }
    std::memcpy(original.data() + 0x1e0, camera.data(), 48);
    const float last = 2;
    std::memcpy(original.data() + 0x21c, &last, sizeof(last));
    const auto in_view = [&](const Matrix& camera_to_world) {
        std::array<float, 4> out{0, 0, 0, .005f};
        for (size_t i = 0; i < 3; ++i) {
            for (size_t j = 0; j < 3; ++j) {
                out[i] += camera_to_world[j * 4 + i] * sun[j];
            }
        }
        return out;
    };
    const auto light = in_view(camera);
    std::memcpy(original.data() + 0x230, light.data(), sizeof(light));
    const EyeFrustum frustum{{-1.28f, 1, 1.11f, -1.19f}, true};
    for (const CameraOffset offset : {CameraOffset{.pitch = .17f, .right = -.032f, .up = .3f,
                                                   .forward = 4.3f},
                                      CameraOffset{.yaw = .7f, .roll = .2f, .right = .032f,
                                                   .forward = 8}}) {
        auto bytes = original;
        Check(TransformShadowCascades(bytes, references, offset), "shadow cascades rejected");
        const Matrix eye_camera = Multiply(camera, LocalTransform(offset));
        const Matrix eye_view = RigidInverse(eye_camera);
        // A point of the world reaches the same place of the shadow map through the eye's view.
        for (const std::array<double, 4> local : {std::array<double, 4>{3, -2, -40, 1},
                                                  std::array<double, 4>{-25, 4, -300, 1}}) {
            const auto world = Through(camera, local);
            const auto eye = Through(eye_view, world);
            for (size_t i = 0; i < 3; ++i) {
                Matrix replaced;
                std::memcpy(replaced.data(), bytes.data() + i * 0x40, 64);
                const auto expected = Through(shadow[i], world);
                const auto got = Through(replaced, eye);
                for (size_t k = 0; k < 4; ++k) {
                    Check(Near(got[k], expected[k], 2e-3), "eye view misses the shadow map");
                }
            }
        }
        std::array<float, 4> eye_light;
        std::memcpy(eye_light.data(), bytes.data() + 0x230, sizeof(eye_light));
        const auto expected_light = in_view(eye_camera);
        for (size_t i = 0; i < 4; ++i) {
            Check(Near(eye_light[i], expected_light[i], 1e-5), "light is not in the eye's view");
        }
        Check(std::equal(bytes.begin() + 0xc0, bytes.begin() + 0x230, original.begin() + 0xc0) &&
                  std::equal(bytes.begin() + 0x23c, bytes.end(), original.begin() + 0x23c),
              "shadow cascades changed their surroundings");
        CameraOverride control;
        control.NoteReference(references[0]);
        ProbeEyeScope scope{offset, frustum};
        auto uploaded = original;
        Check(control.Apply(uploaded, 3), "graphics upload left the shadow bank alone");
        Check(std::equal(uploaded.begin(), uploaded.begin() + 0xc0, bytes.begin()) &&
                  std::equal(uploaded.begin() + 0x230, uploaded.begin() + 0x23c,
                             bytes.begin() + 0x230),
              "graphics upload did not retarget the shadow cascades");
        Matrix uploaded_camera = Identity();
        std::memcpy(uploaded_camera.data(), uploaded.data() + 0x1e0, 48);
        for (size_t k = 0; k < 12; ++k) {
            Check(Near(uploaded_camera[k], eye_camera[k], 1e-5),
                  "graphics upload left the shadow bank's camera at the game's");
        }
        shadow_cascades.store(false);
        uploaded = original;
        Check(control.Apply(uploaded, 3) &&
                  std::equal(uploaded.begin(), uploaded.begin() + 0xc0, original.begin()),
              "disabled shadow cascades still changed");
        shadow_cascades.store(true);
    }
    const auto rejected = [&](const char* message, auto&& change) {
        auto bytes = original;
        change(bytes);
        const auto before = bytes;
        Check(!TransformShadowCascades(bytes, references, {.forward = 5}) && bytes == before,
              message);
    };
    rejected("accepted four cascades", [](auto& bytes) {
        const float three = 3;
        std::memcpy(bytes.data() + 0x21c, &three, sizeof(three));
    });
    rejected("accepted another camera", [](auto& bytes) {
        const Matrix other = LocalTransform({.yaw = .61f, .right = -440, .up = 35, .forward = 158});
        std::memcpy(bytes.data() + 0x1e0, other.data(), 48);
    });
    rejected("accepted a light that is no direction", [](auto& bytes) {
        const std::array<float, 3> bad{.5f, .5f, .1f};
        std::memcpy(bytes.data() + 0x230, bad.data(), sizeof(bad));
    });
    rejected("accepted cascades of different depth axes", [](auto& bytes) {
        const std::array<float, 3> other{0, 0, 1};
        std::memcpy(bytes.data() + 0x40 + 0x30, other.data(), sizeof(other));
    });
    auto short_bank = original;
    Check(!TransformShadowCascades(std::span{short_bank}.first(0x23f), references, {.forward = 5}) &&
              short_bank == original,
          "shadow cascades accepted a short bank");
    Check(!TransformShadowCascades(short_bank, std::array<CameraReference, 1>{}, {.forward = 5}) &&
              short_bank == original,
          "shadow cascades changed without a reference");
}

void CheckVolumeCamera() {
    const Matrix& projection = RaceProjection;
    const Matrix camera = LocalTransform({.yaw = .6f, .pitch = -.15f, .right = -440, .up = 35,
                                          .forward = 158});
    const std::array references{CameraReference{RigidInverse(camera), projection, true}};
    std::vector<std::uint8_t> original(0x2800, 0x41);
    std::memcpy(original.data(), camera.data(), 48);
    const std::array position{camera[3], camera[7], camera[11]};
    const std::array lens{2 / projection[0], 2 / projection[5], projection[2] / projection[0],
                          projection[6] / projection[5]};
    std::memcpy(original.data() + 0x30, position.data(), sizeof(position));
    std::memcpy(original.data() + 0x40, lens.data(), sizeof(lens));
    const EyeFrustum left{{-1.28f, 1, 1.11f, -1.19f}, true};
    for (const auto frustum : {left, MirrorFrustum(left)}) {
        const CameraOffset offset{.pitch = .17f, .right = -.032f, .up = .3f, .forward = 4.3f};
        auto bytes = original;
        Check(TransformVolumeCamera(bytes, references, offset, frustum), "volume camera rejected");
        const Matrix eye_camera = Multiply(camera, LocalTransform(offset));
        Matrix eye_projection, replaced = Identity();
        Check(ComposeEyeProjection(projection, frustum, eye_projection), "volume eye lens failed");
        std::memcpy(replaced.data(), bytes.data(), 48);
        Check(std::memcmp(bytes.data(), eye_camera.data(), 48) == 0 &&
                  std::memcmp(bytes.data() + 0x30,
                              std::array{eye_camera[3], eye_camera[7], eye_camera[11]}.data(),
                              12) == 0,
              "volume is not built around the eye");
        std::array<float, 4> eye_lens;
        std::memcpy(eye_lens.data(), bytes.data() + 0x40, sizeof(eye_lens));
        // The cell a point of the world is drawn into by the eye's projection is the cell the
        // volume's own rays (compute b5ced5bfc9196e6b: (u - .5) * lens.x + lens.z,
        // (.5 - v) * lens.y + lens.w) reach it through.
        for (const std::array<double, 4> local : {std::array<double, 4>{3, -2, -40, 1},
                                                  std::array<double, 4>{-60, 30, -90, 1}}) {
            const auto world = Through(eye_camera, local);
            const auto clip = Through(eye_projection, local);
            const double u = clip[0] / clip[3] * .5 + .5, v = .5 - clip[1] / clip[3] * .5;
            const double depth = -local[2];
            const std::array<double, 4> ray{((u - .5) * eye_lens[0] + eye_lens[2]) * depth,
                                            ((.5 - v) * eye_lens[1] + eye_lens[3]) * depth,
                                            -depth, 1};
            const auto got = Through(replaced, ray);
            for (size_t k = 0; k < 3; ++k) {
                Check(Near(got[k], world[k], 1e-4), "volume rays miss the eye's pixels");
            }
        }
        Check(std::equal(bytes.begin() + 0x50, bytes.end(), original.begin() + 0x50) &&
                  bytes[0x3c] == 0x41,
              "volume camera changed its surroundings");
        CameraOverride control;
        control.NoteReference(references[0]);
        ProbeEyeScope scope{offset, frustum};
        auto uploaded = original;
        Check(control.Apply(uploaded, 3, true) && uploaded == bytes,
              "compute upload did not use the volume camera path");
        volume_camera.store(false);
        uploaded = original;
        Check(!control.Apply(uploaded, 3, true) && uploaded == original,
              "disabled volume camera still changed the bank");
        volume_camera.store(true);
    }
    for (size_t at : {0u, 0x30u, 0x40u, 0x4cu}) {
        auto invalid = original;
        const float bad = std::numeric_limits<float>::quiet_NaN();
        std::memcpy(invalid.data() + at, &bad, sizeof(bad));
        const auto before = invalid;
        Check(!TransformVolumeCamera(invalid, references, {}, left) && invalid == before,
              "volume camera accepted a malformed camera, position or lens");
    }
    auto other = original;
    Check(!TransformVolumeCamera(std::span{other}.first(0x4f), references, {}, left) &&
              !TransformVolumeCamera(other, std::array<CameraReference, 1>{}, {}, left) &&
              other == original,
          "volume camera changed a short or unrecognized bank");
}

void CheckInstanceTable() {
    const Matrix camera = LocalTransform({.yaw = .6f, .pitch = -.15f, .right = -440, .up = 35,
                                          .forward = 158});
    const Matrix view = RigidInverse(camera);
    const std::array references{CameraReference{view, RaceProjection, true}};
    const auto near_plane = [](float p10, float p11) {
        Matrix projection = RaceProjection;
        projection[10] = p10;
        projection[11] = p11;
        return projection;
    };
    // A box in front of the camera, scaled and sheared: world = camera x (placed model).
    const auto model = [&](float x, float z) {
        const Matrix placed{2.5f, .1f, 0, x, 0, 1.3f, .2f, -1.5f, .3f, 0, 2.5f, z, 0, 0, 0, 1};
        return Multiply(camera, placed);
    };
    struct Record {
        Matrix projection, model;
    };
    const std::array records{Record{near_plane(-1.00002f, -.200002f), model(1, -12)},
                             Record{near_plane(-1.0002f, -2.0002f), model(-30, -180)}};
    std::vector<std::uint8_t> original(5 * 0xa0, 0);
    const auto put = [&](size_t index, const Record& record, bool inverse) {
        const Matrix a = Multiply(record.projection, Multiply(view, record.model));
        Matrix b;
        Check(InvertMatrix4(a, b), "test record has no inverse");
        if (!inverse) {
            b[5] += .5f;
        }
        std::memcpy(original.data() + index * 0xa0, a.data(), 64);
        std::memcpy(original.data() + index * 0xa0 + 64, b.data(), 64);
        std::fill_n(original.begin() + index * 0xa0 + 128, 32, std::uint8_t{0x41});
    };
    put(0, records[0], true);
    // (Record 1 is empty.)
    put(2, records[1], true);
    put(3, records[0], false);
    std::fill_n(original.begin() + 4 * 0xa0, 0xa0, std::uint8_t{0x41});
    const EyeFrustum left{{-1.28f, 1, 1.11f, -1.19f}, true};
    for (const EyeFrustum frustum : {left, MirrorFrustum(left), EyeFrustum{}}) {
        const CameraOffset offset{.yaw = .3f, .pitch = .17f, .right = -.032f, .up = .3f,
                                  .forward = 4.3f};
        auto bytes = original;
        Check(TransformInstanceTable(bytes, references, offset, frustum) == 2,
              "instance table records not recognized");
        const Matrix eye_view = RigidInverse(Multiply(camera, LocalTransform(offset)));
        for (const size_t index : {0u, 2u}) {
            const Record& record = records[index / 2];
            Matrix eye_projection = record.projection, a, b;
            Check(!frustum.valid ||
                      ComposeEyeProjection(record.projection, frustum, eye_projection),
                  "instance eye lens failed");
            std::memcpy(a.data(), bytes.data() + index * 0xa0, 64);
            std::memcpy(b.data(), bytes.data() + index * 0xa0 + 64, 64);
            const Matrix expected = Multiply(eye_projection, Multiply(eye_view, record.model));
            for (const std::array<double, 4> corner : {std::array<double, 4>{.5, -.5, .5, 1},
                                                       std::array<double, 4>{-.5, .5, -.5, 1}}) {
                const auto got = Through(a, corner);
                const auto want = Through(expected, corner);
                for (size_t k = 0; k < 4; ++k) {
                    Check(Near(got[k], want[k], 2e-3), "box is not where the eye sees it");
                }
                // And back: a pixel of the eye, with its depth, into the box.
                const auto back = Through(b, got);
                for (size_t k = 0; k < 4; ++k) {
                    Check(Near(back[k] / back[3], corner[k], 5e-3),
                          "the eye's pixels do not reach into the box");
                }
            }
        }
        for (const size_t index : {1u, 3u, 4u}) {
            Check(std::equal(bytes.begin() + index * 0xa0, bytes.begin() + (index + 1) * 0xa0,
                             original.begin() + index * 0xa0),
                  "instance table changed an empty or unrecognized record");
        }
        Check(std::equal(bytes.begin() + 128, bytes.begin() + 0xa0, original.begin() + 128),
              "instance table changed a record's own values");
        CameraOverride control;
        control.NoteReference(references[0]);
        ProbeEyeScope scope{offset, frustum};
        auto uploaded = original;
        Check(control.Apply(uploaded, InstanceTableBank) && uploaded == bytes &&
                  scope.CameraFormMatches() == 2,
              "storage upload did not use the instance table path");
        instance_tables.store(false);
        uploaded = original;
        Check(!control.Apply(uploaded, InstanceTableBank) && uploaded == original,
              "disabled instance tables still changed");
        instance_tables.store(true);
    }
    auto untouched = original;
    Check(TransformInstanceTable(untouched, std::array<CameraReference, 1>{}, {.forward = 5},
                                 left) == 0 &&
              untouched == original,
          "instance table changed without a reference");
}

void CheckViewPlacements() {
    // The light volumes' bank 4: 0x60 bytes a volume, the last 0x30 its place in the game's view.
    const Matrix camera = LocalTransform({.yaw = .6f, .pitch = -.15f, .right = -440, .up = 35,
                                          .forward = 158});
    const Matrix view = RigidInverse(camera);
    const std::array references{CameraReference{view, RaceProjection, true}};
    const std::array<std::array<float, 3>, 2> centres{{{-452, 36, 170}, {-300, 20, 90}}};
    std::vector<std::uint8_t> original(0x4800, 0);
    for (size_t i = 0; i < centres.size(); ++i) {
        Matrix model = Identity();
        model[3] = centres[i][0];
        model[7] = centres[i][1];
        model[11] = centres[i][2];
        const Matrix placed = Multiply(view, model);
        const std::array head{centres[i][0], centres[i][1], centres[i][2], 5.0f,
                              15.584f, 5.973f, 14.752f, 1.5f, .2f, 0.0f, 0.0f, 0.0f};
        std::memcpy(original.data() + i * 0x60, head.data(), sizeof(head));
        std::memcpy(original.data() + i * 0x60 + 0x30, placed.data(), 48);
    }
    // The view's rotation alone turns directions, and another rotation is no placement.
    Matrix directions = view;
    directions[3] = directions[7] = directions[11] = 0;
    std::memcpy(original.data() + 0x120, directions.data(), 48);
    const Matrix other = RigidInverse(LocalTransform({.yaw = .61f, .right = 3}));
    std::memcpy(original.data() + 0x180, other.data(), 48);
    const CameraOffset offset{.yaw = .3f, .pitch = .17f, .right = -.032f, .up = .3f,
                              .forward = 4.3f};
    auto bytes = original;
    Check(TransformCameraForms(bytes, references, offset, nullptr) == 2,
          "view placements not recognized");
    const Matrix eye_view = RigidInverse(Multiply(camera, LocalTransform(offset)));
    for (size_t i = 0; i < centres.size(); ++i) {
        Matrix placed = Identity();
        std::memcpy(placed.data(), bytes.data() + i * 0x60 + 0x30, 48);
        // A point beside the volume's centre, given relative to it, lands in the eye's view.
        const std::array<double, 4> relative{2, -1, 3, 1};
        const auto got = Through(placed, relative);
        const auto want = Through(eye_view, {relative[0] + centres[i][0],
                                             relative[1] + centres[i][1],
                                             relative[2] + centres[i][2], 1});
        for (size_t k = 0; k < 3; ++k) {
            Check(Near(got[k], want[k], 2e-3), "placement is not in the eye's view");
        }
        Check(std::equal(bytes.begin() + i * 0x60, bytes.begin() + i * 0x60 + 0x30,
                         original.begin() + i * 0x60),
              "placement changed the volume's own values");
    }
    Check(std::equal(bytes.begin() + 0xc0, bytes.end(), original.begin() + 0xc0),
          "a direction matrix or another rotation was taken for a placement");
}

void CheckLightVolumeCamera() {
    const Matrix camera = LocalTransform({.yaw = .6f, .pitch = -.15f, .right = -440, .up = 35,
                                          .forward = 158});
    const Matrix view = RigidInverse(camera);
    const std::array references{CameraReference{view, RaceProjection, true}};
    std::array<std::uint8_t, 0x100> original{};
    std::fill(original.begin(), original.end(), 0x41);
    const Matrix view_projection = Multiply(RaceProjection, view);
    std::memcpy(original.data(), view_projection.data(), 64);
    const std::array position{camera[3], camera[7], camera[11], 1.0f};
    const std::array forward{-camera[2], -camera[6], -camera[10], 1.0f};
    std::memcpy(original.data() + 0x80, position.data(), sizeof(position));
    std::memcpy(original.data() + 0xa0, forward.data(), sizeof(forward));
    const CameraOffset offset{.yaw = .3f, .pitch = .17f, .right = -.032f, .up = .3f,
                              .forward = 4.3f};
    auto bytes = original;
    Check(TransformLightVolumeCamera(bytes, references, offset), "light volume camera rejected");
    const Matrix eye = Multiply(camera, LocalTransform(offset));
    const std::array eye_position{eye[3], eye[7], eye[11]};
    const std::array eye_forward{-eye[2], -eye[6], -eye[10]};
    // (The function has the camera as the inverse of the reference's view: equal to rounding.)
    std::array<float, 3> got_position, got_forward;
    std::memcpy(got_position.data(), bytes.data() + 0x80, sizeof(got_position));
    std::memcpy(got_forward.data(), bytes.data() + 0xa0, sizeof(got_forward));
    for (size_t k = 0; k < 3; ++k) {
        Check(Near(got_position[k], eye_position[k], 1e-5) &&
                  Near(got_forward[k], eye_forward[k], 1e-5),
              "light volumes are not seen from the eye");
    }
    auto expected = bytes;
    std::memcpy(expected.data() + 0x80, original.data() + 0x80, 12);
    std::memcpy(expected.data() + 0xa0, original.data() + 0xa0, 12);
    Check(expected == original, "light volume camera changed its surroundings");
    expected = bytes;
    CameraOverride control;
    control.NoteReference(references[0]);
    {
        ProbeEyeScope scope{offset, EyeFrustum{{-1.28f, 1, 1.11f, -1.19f}, true}};
        auto uploaded = original;
        Check(control.Apply(uploaded, 3) &&
                  std::equal(uploaded.begin() + 0x80, uploaded.begin() + 0xb0,
                             expected.begin() + 0x80),
              "graphics upload did not retarget the light volumes' camera");
    }
    auto other = original;
    const float turned = forward[0] + .01f;
    std::memcpy(other.data() + 0xa0, &turned, sizeof(turned));
    const auto before = other;
    Check(!TransformLightVolumeCamera(other, references, offset) && other == before,
          "light volume camera accepted another direction");
    other = original;
    Check(!TransformLightVolumeCamera(std::span{other}.first(0xaf), references, offset) &&
              !TransformLightVolumeCamera(other, std::array<CameraReference, 1>{}, offset) &&
              other == original,
          "light volume camera changed a short or unrecognized bank");
}

void CheckChaseProjection() {
    // What MKW draws with, read from the running game (stereo_refs): {p0, p5, p6, near, far}.
    const auto projection = [](float p0, float p5, float p6, float near_plane, float far_plane) {
        const float p10 = -(far_plane + near_plane) / (far_plane - near_plane);
        const float p11 = -2.0f * far_plane * near_plane / (far_plane - near_plane);
        return Matrix{p0, 0, 0, 0, 0, p5, p6, 0, 0, 0, p10, p11, 0, 0, -1, 0};
    };
    // Behind the kart: at rest, at speed (wider), and with each of its depth ranges.
    Check(IsChaseProjection(RaceProjection) &&
              IsChaseProjection(projection(.882948f, 1.56969f, -.18f, 1, 9999.34f)) &&
              IsChaseProjection(projection(.882948f, 1.56969f, -.18f, 1, 300)) &&
              IsChaseProjection(projection(.882948f, 1.56969f, -.18f, .1f, 10046.3f)) &&
              IsChaseProjection(projection(.821667f, 1.46074f, -.18f, 1, 9999.34f)),
          "the camera behind the kart was not recognized");
    // The title screen and the backdrop of the mode menu, the main menu, the previews of the
    // driver and kart menus, the fly-over before a race and its turn into the driving camera.
    Check(!IsChaseProjection(projection(.882948f, 1.56969f, 0, .2f, 9986.64f)) &&
              !IsChaseProjection(projection(.882948f, 1.56969f, 0, 1, 9999.34f)) &&
              !IsChaseProjection(projection(1.20629f, 2.14451f, 0, 1, 9999.34f)) &&
              !IsChaseProjection(projection(2.09928f, 3.73205f, 0, .1f, 10046.3f)) &&
              !IsChaseProjection(projection(2.09928f, 3.73205f, 0, .3f, 10000)) &&
              !IsChaseProjection(projection(.882948f, 1.56969f, -.0691187f, 1, 9999.34f)) &&
              !IsChaseProjection(projection(.882948f, 1.56969f, -.0938127f, 1, 9999.34f)),
          "a menu's, a preview's or a fly-over's camera was taken for the one behind the kart");
    Matrix square = RaceProjection;
    square[5] = square[0];
    Matrix shifted_up = RaceProjection;
    shifted_up[6] = .18f;
    Check(!IsChaseProjection(square) && !IsChaseProjection(shifted_up) &&
              !IsChaseProjection(Identity()) && !IsChaseProjection(Matrix{}),
          "a camera of another shape was taken for the one behind the kart");
}

int main() try {
    CheckHistoryCamera(Matrix{.882948f, 0, 0, 0, 0, 1.569685f, -.18f, 0,
                              0, 0, -1.00002f, -.200002f, 0, 0, -1, 0});
    for (bool requested : {false, true}) {
        for (bool active : {false, true}) {
            for (bool mirror : {false, true}) {
                for (bool pair : {false, true}) {
                    for (bool single : {false, true}) {
                        for (bool accelerated : {false, true}) {
                            const auto path = ChoosePresentationPath(
                                requested, active, mirror, pair, single, accelerated);
                            const auto expected = !requested || !active || mirror
                                ? PresentationPath::DesktopMirror
                                : pair && single && accelerated ? PresentationPath::DirectStereo
                                                                : PresentationPath::OffscreenComposite;
                            Check(path == expected, "VR-only presentation route is unsafe");
                        }
                    }
                }
            }
        }
    }
    CheckCompactDepthCamera();
    CheckShadowCascades();
    CheckVolumeCamera();
    CheckInstanceTable();
    CheckViewPlacements();
    CheckLightVolumeCamera();
    CheckChaseProjection();
    CheckFallbackPanel();
    const Matrix projection{.882948f,0,0,0,0,1.569685f,-.18f,0,
                             0,0,-1.00002f,-.200002f,0,0,-1,0};
    CheckPresentationBoundary(projection);
    CheckRaceCamera();
    CheckPictureSizes();
    CheckEyeFrustumComposition(projection);
    CheckChangingFieldOfView(projection);
    CheckScalarLensReconstruction(projection);
    CheckInverseSkyCamera();
    CheckCameraForms();
    CheckShadowMaskLens();
    CheckCameraFormCache();
    CheckCameraFormScanEquivalence();
    CheckUiCamera();
    CheckRaceNearPlane();
    CheckMenuPreviewPanel();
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
    const std::array<EyeFrustum, 2> no_headset{};
    const EyeFrustum lens{{-1.28f, 1.0f, 1.11f, -1.19f}, true};
    Check(!LiveFrustumsReady(live_settings, no_headset), "live ready without headset frustums");
    live_settings.fov = lens;
    Check(!LiveFrustumsReady(live_settings, no_headset), "fallback FOV enabled live without bench");
    live_settings.bench = true;
    Check(LiveFrustumsReady(live_settings, no_headset), "bench ignored the fallback FOV");
    const auto mirrored = MirrorFrustum(lens);
    Check(mirrored.valid && mirrored.tangent[0] == -1.0f && mirrored.tangent[1] == 1.28f &&
              mirrored.tangent[2] == lens.tangent[2] && mirrored.tangent[3] == lens.tangent[3],
          "mirrored right-eye frustum wrong");
    live_settings.fov = {};
    Check(!LiveFrustumsReady(live_settings, no_headset), "bench ran without any frustum");
    live_settings.bench = false;
    Check(LiveFrustumsReady(live_settings, {lens, lens}), "headset frustums not ready");
    Check(!LiveFrustumsReady(live_settings, {lens, EyeFrustum{}}), "one headset eye accepted");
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
                 "same-frame eye identity, scalar/sky/effect/shadow cameras, private layer bounds "
                 "and depth-dependent stereo disparity\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
}
