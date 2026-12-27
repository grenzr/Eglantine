// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#version 450
#extension GL_EXT_samplerless_texture_functions : require

layout(binding = 0) uniform texture2D source_depth;

layout(push_constant) uniform Resample {
    layout(offset = 16) vec2 scale;
};

float LimitedSlope(float before, float after) {
    if (before * after <= 0.0) {
        return 0.0;
    }
    return abs(before) < abs(after) ? before : after;
}

void main() {
    const ivec2 last = textureSize(source_depth, 0) - ivec2(1);
    const vec2 position = gl_FragCoord.xy * scale - vec2(0.5);
    const ivec2 nearest = clamp(ivec2(floor(position + vec2(0.5))), ivec2(0), last);
    const vec2 offset = clamp(position - vec2(nearest), vec2(-0.5), vec2(0.5));
    const float center = texelFetch(source_depth, nearest, 0).r;
    const float left = texelFetch(source_depth, ivec2(max(nearest.x - 1, 0), nearest.y), 0).r;
    const float right = texelFetch(source_depth, ivec2(min(nearest.x + 1, last.x), nearest.y), 0).r;
    const float up = texelFetch(source_depth, ivec2(nearest.x, max(nearest.y - 1, 0)), 0).r;
    const float down = texelFetch(source_depth, ivec2(nearest.x, min(nearest.y + 1, last.y)), 0).r;
    gl_FragDepth = center + offset.x * LimitedSlope(center - left, right - center) +
                   offset.y * LimitedSlope(center - up, down - center);
}
