// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#version 460 core

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 1) flat in vec4 frag_crop;
layout(location = 0) out vec4 color;
layout(binding = 0) uniform sampler2D color_texture;

float CatmullRom(float x) {
    x = abs(x);
    if (x < 1.0) {
        return (1.5 * x - 2.5) * x * x + 1.0;
    }
    if (x < 2.0) {
        return ((-0.5 * x + 2.5) * x - 4.0) * x + 2.0;
    }
    return 0.0;
}

void main() {
    vec2 image_size = vec2(textureSize(color_texture, 0));
    vec2 centre = frag_tex_coord * image_size;
    vec2 scale = max(abs(dFdx(centre)) + abs(dFdy(centre)), vec2(1.0));
    ivec2 lower = ivec2(round(min(frag_crop.xy, frag_crop.zw) * image_size));
    ivec2 upper = ivec2(round(max(frag_crop.xy, frag_crop.zw) * image_size)) - 1;
    ivec2 first = ivec2(ceil(centre - 2.0 * scale - 0.5));
    ivec2 last = ivec2(floor(centre + 2.0 * scale - 0.5));
    vec4 sum = vec4(0.0);
    float total = 0.0;
    for (int y = first.y; y <= last.y; ++y) {
        float row = CatmullRom((float(y) + 0.5 - centre.y) / scale.y);
        for (int x = first.x; x <= last.x; ++x) {
            float weight = row * CatmullRom((float(x) + 0.5 - centre.x) / scale.x);
            sum += texelFetch(color_texture, clamp(ivec2(x, y), lower, upper), 0) * weight;
            total += weight;
        }
    }
    color = clamp(sum / total, 0.0, 1.0);
}
