// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Visual {

inline constexpr std::size_t FrameWidth = 640;
inline constexpr std::size_t FrameHeight = 360;

struct Region {
    float left = 0.0f;
    float top = 0.0f;
    float right = 1.0f;
    float bottom = 1.0f;
};

struct Frame {
    std::vector<float> luma = std::vector<float>(FrameWidth * FrameHeight);

    [[nodiscard]] float At(std::size_t x, std::size_t y) const {
        return luma[y * FrameWidth + x];
    }
    [[nodiscard]] float& At(std::size_t x, std::size_t y) {
        return luma[y * FrameWidth + x];
    }
};

[[nodiscard]] Frame Shrink(const unsigned char* rgb, std::size_t width, std::size_t height,
                           const Region& region = {});
[[nodiscard]] std::optional<Frame> Load(const std::string& path, const Region& region = {});

[[nodiscard]] float Dark(const Frame& frame);
[[nodiscard]] float Stripes(const Frame& frame);
[[nodiscard]] float Seam(const Frame& frame);
[[nodiscard]] float Difference(const Frame& frame, const Frame& reference);
[[nodiscard]] std::vector<float> Flicker(const std::vector<Frame>& frames);
[[nodiscard]] std::vector<float> Jump(const std::vector<Frame>& frames);

}
