// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#version 450

layout(binding = 0) uniform sampler2D source_image;
layout(location = 0) out vec4 color;

layout(push_constant) uniform BlitRegion {
    layout(offset = 16) ivec2 destination_origin;
    ivec2 destination_size;
    ivec2 source_start;
    ivec2 source_end;
} region;

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy) - region.destination_origin;
    ivec2 denominator = region.destination_size * 2;
    ivec2 center = pixel * 2 + 1;
    ivec2 numerator = region.source_start * (denominator - center) + region.source_end * center;
    ivec2 texel = numerator / denominator;
    if (any(lessThan(numerator, ivec2(0))) ||
        any(greaterThanEqual(texel, textureSize(source_image, 0)))) {
        color = vec4(0.0);
        return;
    }
    color = texelFetch(source_image, texel, 0);
}
