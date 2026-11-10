// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>
#include "video_core/vr_camera_override.h"

namespace {
using namespace VideoCommon::VR;

std::array<std::uint8_t, 512> CameraBank(unsigned bank) {
    std::array<std::uint8_t, 512> bytes{};
    Matrix view = Identity();
    view[3] = -100;
    view[7] = -20;
    view[11] = -300;
    const Matrix projection{0.882948f, 0, 0, 0, 0, 1.569685f, -0.18f, 0,
                            0, 0, -1.00002f, -0.200002f, 0, 0, -1, 0};
    const Matrix vp = Multiply(projection, view);
    std::memcpy(bytes.data(), view.data(), bank == 4 ? 48 : 64);
    std::memcpy(bytes.data() + (bank == 4 ? 0x70 : 0x40), projection.data(), 64);
    std::memcpy(bytes.data() + (bank == 4 ? 0x30 : 0x80), vp.data(), 64);
    return bytes;
}
}

TEST_CASE("VR camera overrides are local, reversible private copies", "[vr]") {
    for (unsigned bank : {4U, 8U}) {
        auto bytes = CameraBank(bank);
        const auto original = bytes;
        REQUIRE(TransformCameraBank(bytes, bank, {.right = 5, .up = 2, .forward = 10}));
        Matrix result = Identity();
        std::memcpy(result.data(), bytes.data(), bank == 4 ? 48 : 64);
        REQUIRE(std::abs(result[3] + 105) < 0.001f);
        REQUIRE(std::abs(result[7] + 22) < 0.001f);
        REQUIRE(std::abs(result[11] + 290) < 0.001f);
        bytes = original;
        REQUIRE(TransformCameraBank(bytes, bank, {}));
        REQUIRE(std::memcmp(bytes.data(), original.data(), bank == 4 ? 0xb0 : 0xc0) == 0);
    }
}

TEST_CASE("VR yaw changes the view basis, not the anchor", "[vr]") {
    auto bytes = CameraBank(8);
    REQUIRE(TransformCameraBank(bytes, 8, {.yaw = 1.57079632679f}));
    Matrix camera{};
    std::memcpy(camera.data(), bytes.data() + 0xc0, 64);
    REQUIRE(std::abs(camera[3] - 100) < 0.001f);
    REQUIRE(std::abs(camera[7] - 20) < 0.001f);
    REQUIRE(std::abs(camera[11] - 300) < 0.001f);
    REQUIRE(std::abs(camera[2] + 1) < 0.001f);
    const Matrix product = Multiply(RigidInverse(camera), camera);
    const Matrix identity = Identity();
    for (size_t i = 0; i < 16; ++i) {
        REQUIRE(std::abs(product[i] - identity[i]) < 0.001f);
    }
}

TEST_CASE("VR camera layout checks reject unrelated and truncated banks unchanged", "[vr]") {
    auto bytes = CameraBank(8);
    const auto original = bytes;
    REQUIRE_FALSE(TransformCameraBank(std::span{bytes}.first(175), 8, {}));
    REQUIRE_FALSE(TransformCameraBank(bytes, 3, {}));
    REQUIRE(bytes == original);
    const float invalid_projection = 2;
    std::memcpy(bytes.data() + 0x40, &invalid_projection, 4);
    const auto wrong_projection = bytes;
    REQUIRE_FALSE(TransformCameraBank(bytes, 8, {}));
    REQUIRE(bytes == wrong_projection);
    CameraOverride control;
    bytes = original;
    REQUIRE_FALSE(control.Apply(bytes, 8));
    control.Set(true, {.up = 10});
    REQUIRE(control.Apply(bytes, 8));
    REQUIRE(control.full_hits == 1);
    control.Set(false);
    REQUIRE_FALSE(control.Apply(bytes, 8));
}

TEST_CASE("VR screen camera changes current and history views consistently", "[vr]") {
    const auto source = CameraBank(8);
    std::array<std::uint8_t, 672> bytes{};
    std::memcpy(bytes.data() + 0x40, source.data(), 48);
    std::memcpy(bytes.data() + 0x1c0, source.data(), 48);
    std::memcpy(bytes.data() + 0xa0, source.data() + 0x40, 64);
    REQUIRE(TransformScreenCamera(bytes, {.up = 5}, {.up = 5}));
    Matrix view = Identity(), camera = Identity(), history = Identity();
    std::memcpy(view.data(), bytes.data() + 0x40, 48);
    std::memcpy(camera.data(), bytes.data() + 0x70, 48);
    std::memcpy(history.data(), bytes.data() + 0x230, 48);
    REQUIRE(std::abs(view[7] + 25) < 0.001f);
    REQUIRE(std::abs(camera[7] - 25) < 0.001f);
    REQUIRE(history == Identity());
}
