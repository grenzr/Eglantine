// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "tests/visual/frame_check.h"

namespace {

int Usage() {
    std::fputs("usage: frame-check [--region left,top,right,bottom] [--reference image] image...\n"
               "Prints one tab-separated row per image, in the order given:\n"
               "dark stripes seam flicker jump difference path\n",
               stderr);
    return 2;
}

}

int main(int argc, char** argv) {
    Visual::Region region;
    std::string reference_path;
    std::vector<std::string> paths;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument = argv[index];
        if (argument == "--region" && index + 1 < argc) {
            if (std::sscanf(argv[++index], "%f,%f,%f,%f", &region.left, &region.top, &region.right,
                            &region.bottom) != 4 ||
                region.left < 0.0f || region.top < 0.0f || region.right > 1.0f ||
                region.bottom > 1.0f || region.left >= region.right ||
                region.top >= region.bottom) {
                return Usage();
            }
        } else if (argument == "--reference" && index + 1 < argc) {
            reference_path = argv[++index];
        } else if (argument.starts_with("--")) {
            return Usage();
        } else {
            paths.emplace_back(argument);
        }
    }
    if (paths.empty()) {
        return Usage();
    }

    std::optional<Visual::Frame> reference;
    if (!reference_path.empty()) {
        reference = Visual::Load(reference_path, region);
        if (!reference) {
            std::fprintf(stderr, "cannot read %s\n", reference_path.c_str());
            return 1;
        }
    }

    std::vector<Visual::Frame> frames;
    for (const std::string& path : paths) {
        auto frame = Visual::Load(path, region);
        if (!frame) {
            std::fprintf(stderr, "cannot read %s\n", path.c_str());
            return 1;
        }
        frames.push_back(std::move(*frame));
    }

    const std::vector<float> flicker = Visual::Flicker(frames);
    const std::vector<float> jump = Visual::Jump(frames);
    std::puts("dark\tstripes\tseam\tflicker\tjump\tdifference\tpath");
    for (std::size_t index = 0; index < frames.size(); ++index) {
        std::printf("%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t", Visual::Dark(frames[index]),
                    Visual::Stripes(frames[index]), Visual::Seam(frames[index]), flicker[index],
                    jump[index]);
        if (reference) {
            std::printf("%.4f", Visual::Difference(frames[index], *reference));
        } else {
            std::printf("-");
        }
        std::printf("\t%s\n", paths[index].c_str());
    }
    return 0;
}
