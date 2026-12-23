// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include <stb_image.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include "tests/visual/frame_check.h"

namespace Visual {
namespace {

constexpr float DarkLuma = 0.02f;
constexpr float EdgeStep = 0.04f;
constexpr float EdgeRowShare = 0.35f;
constexpr float FlickerStep = 0.12f;
constexpr std::size_t JumpReach = 8;
constexpr std::size_t Tile = 20;
constexpr int Shift = 6;
constexpr int ShiftStep = 2;
constexpr float TileTolerance = 0.08f;

float Share(std::size_t count, std::size_t total) {
    return static_cast<float>(count) / static_cast<float>(total);
}

template <typename Step>
std::vector<float> LineEdges(std::size_t lines, std::size_t length, Step&& step) {
    std::vector<float> edges(lines, 0.0f);
    for (std::size_t line = 1; line < lines; ++line) {
        std::size_t rising = 0;
        std::size_t falling = 0;
        for (std::size_t along = 0; along < length; ++along) {
            const float change = step(line, along);
            rising += change > EdgeStep;
            falling += change < -EdgeStep;
        }
        edges[line] = Share(std::max(rising, falling), length);
    }
    return edges;
}

std::vector<float> RowEdges(const Frame& frame) {
    return LineEdges(FrameHeight, FrameWidth, [&](std::size_t y, std::size_t x) {
        return frame.At(x, y) - frame.At(x, y - 1);
    });
}

std::vector<float> ColumnEdges(const Frame& frame) {
    return LineEdges(FrameWidth, FrameHeight, [&](std::size_t x, std::size_t y) {
        return frame.At(x, y) - frame.At(x - 1, y);
    });
}

float Sharpest(const std::vector<float>& edges) {
    constexpr std::size_t Reach = 4;
    float best = 0.0f;
    for (std::size_t line = Reach + 1; line + Reach < edges.size(); ++line) {
        float around = 0.0f;
        for (std::size_t away = 2; away <= Reach; ++away) {
            around = std::max({around, edges[line - away], edges[line + away]});
        }
        best = std::max(best, edges[line] - around);
    }
    return best;
}

float TileError(const Frame& frame, const Frame& reference, std::size_t left, std::size_t top,
                int dx, int dy) {
    float error = 0.0f;
    for (std::size_t y = top; y < top + Tile; ++y) {
        const int from_y = std::clamp(static_cast<int>(y) + dy, 0, static_cast<int>(FrameHeight) - 1);
        for (std::size_t x = left; x < left + Tile; ++x) {
            const int from_x =
                std::clamp(static_cast<int>(x) + dx, 0, static_cast<int>(FrameWidth) - 1);
            error += std::abs(frame.At(x, y) - reference.At(static_cast<std::size_t>(from_x),
                                                            static_cast<std::size_t>(from_y)));
        }
    }
    return error / static_cast<float>(Tile * Tile);
}

}

Frame Shrink(const unsigned char* rgb, std::size_t width, std::size_t height,
             const Region& region) {
    Frame frame;
    const auto edge = [](float from, float to, std::size_t size, std::size_t index,
                         std::size_t count) {
        const float at = from + (to - from) * static_cast<float>(index) / static_cast<float>(count);
        return std::min(static_cast<std::size_t>(at * static_cast<float>(size)), size - 1);
    };
    for (std::size_t y = 0; y < FrameHeight; ++y) {
        const std::size_t top = edge(region.top, region.bottom, height, y, FrameHeight);
        const std::size_t bottom =
            std::max(top + 1, edge(region.top, region.bottom, height, y + 1, FrameHeight));
        for (std::size_t x = 0; x < FrameWidth; ++x) {
            const std::size_t left = edge(region.left, region.right, width, x, FrameWidth);
            const std::size_t right =
                std::max(left + 1, edge(region.left, region.right, width, x + 1, FrameWidth));
            float sum = 0.0f;
            for (std::size_t row = top; row < bottom; ++row) {
                for (std::size_t column = left; column < right; ++column) {
                    const unsigned char* const pixel = rgb + (row * width + column) * 3;
                    sum += 0.2126f * pixel[0] + 0.7152f * pixel[1] + 0.0722f * pixel[2];
                }
            }
            frame.At(x, y) = sum / (255.0f * static_cast<float>((bottom - top) * (right - left)));
        }
    }
    return frame;
}

std::optional<Frame> Load(const std::string& path, const Region& region) {
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* const rgb = stbi_load(path.c_str(), &width, &height, &channels, 3);
    if (rgb == nullptr) {
        return std::nullopt;
    }
    Frame frame = Shrink(rgb, static_cast<std::size_t>(width), static_cast<std::size_t>(height),
                         region);
    stbi_image_free(rgb);
    return frame;
}

float Dark(const Frame& frame) {
    return Share(static_cast<std::size_t>(std::ranges::count_if(
                     frame.luma, [](float luma) { return luma < DarkLuma; })),
                 frame.luma.size());
}

float Stripes(const Frame& frame) {
    const auto count = [](const std::vector<float>& edges) {
        return Share(static_cast<std::size_t>(std::ranges::count_if(
                         edges, [](float share) { return share > EdgeRowShare; })),
                     edges.size());
    };
    return std::max(count(RowEdges(frame)), count(ColumnEdges(frame)));
}

float Seam(const Frame& frame) {
    return std::max(Sharpest(RowEdges(frame)), Sharpest(ColumnEdges(frame)));
}

float Difference(const Frame& frame, const Frame& reference) {
    std::size_t changed = 0;
    for (std::size_t top = 0; top < FrameHeight; top += Tile) {
        for (std::size_t left = 0; left < FrameWidth; left += Tile) {
            float best = std::numeric_limits<float>::max();
            for (int dy = -Shift; dy <= Shift && best > TileTolerance; dy += ShiftStep) {
                for (int dx = -Shift; dx <= Shift && best > TileTolerance; dx += ShiftStep) {
                    best = std::min(best, TileError(frame, reference, left, top, dx, dy));
                }
            }
            changed += best > TileTolerance;
        }
    }
    return Share(changed, (FrameWidth / Tile) * (FrameHeight / Tile));
}

std::vector<float> Flicker(const std::vector<Frame>& frames) {
    std::vector<float> result(frames.size(), 0.0f);
    for (std::size_t index = 1; index + 1 < frames.size(); ++index) {
        std::size_t changed = 0;
        for (std::size_t pixel = 0; pixel < frames[index].luma.size(); ++pixel) {
            const float before = frames[index - 1].luma[pixel];
            const float now = frames[index].luma[pixel];
            const float after = frames[index + 1].luma[pixel];
            const float away = std::min(std::abs(now - before), std::abs(now - after));
            changed += (now - before) * (now - after) > 0.0f && away > FlickerStep &&
                       std::abs(before - after) < away / 3.0f;
        }
        result[index] = Share(changed, frames[index].luma.size());
    }
    return result;
}

std::vector<float> Jump(const std::vector<Frame>& frames) {
    std::vector<float> steps;
    for (std::size_t index = 1; index < frames.size(); ++index) {
        float total = 0.0f;
        for (std::size_t pixel = 0; pixel < frames[index].luma.size(); ++pixel) {
            total += std::abs(frames[index].luma[pixel] - frames[index - 1].luma[pixel]);
        }
        steps.push_back(total / static_cast<float>(frames[index].luma.size()));
    }
    std::vector<float> result(frames.size(), 0.0f);
    for (std::size_t index = 0; index < steps.size(); ++index) {
        const std::size_t first = index - std::min(index, JumpReach);
        const std::size_t last = std::min(index + JumpReach + 1, steps.size());
        std::vector<float> around(steps.begin() + static_cast<std::ptrdiff_t>(first),
                                  steps.begin() + static_cast<std::ptrdiff_t>(last));
        const auto middle = around.begin() + static_cast<std::ptrdiff_t>(around.size() / 2);
        std::ranges::nth_element(around, middle);
        result[index + 1] = std::max(0.0f, steps[index] - *middle);
    }
    return result;
}

}
