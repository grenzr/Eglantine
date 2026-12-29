// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "video_core/renderer_vulkan/nvn/nvn_impl.h"
#include "video_core/renderer_vulkan/nvn/nvn_image_check_repeats.h"

using Vulkan::Nvn::DrawPlan;
using Vulkan::Nvn::ImageCheckRepeats;
using Vulkan::Nvn::Storage;
using CheckResult = ImageCheckRepeats::Result;

TEST_CASE("NVN image check repeats tell why a texture set must be checked again",
          "[nvn][image-check-repeats]") {
    const auto image = std::make_shared<Storage>();
    const auto other = std::make_shared<Storage>();
    DrawPlan plan;
    plan.UseImage(image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, true);
    plan.UseImage(other, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, true);
    std::array<u64, 2> submissions{};
    size_t found = 0;
    for (u64 submission = 1; found < submissions.size(); ++submission) {
        if (ImageCheckRepeats::HashOf(plan, submission) % ImageCheckRepeats::SAMPLE_EVERY == 0) {
            submissions[found++] = submission;
        }
    }
    ImageCheckRepeats repeats;
    const auto state_of = [](const Storage& s) { return s.view_epoch; };
    const auto draw = [&](u64 submission) {
        const CheckResult result = repeats.Compare(plan, submission, state_of);
        repeats.Keep(plan, state_of);
        return result;
    };
    CHECK(draw(submissions[0]) == CheckResult::NewSet);
    CHECK(draw(submissions[0]) == CheckResult::SamePass);
    ++other->view_epoch;
    CHECK(draw(submissions[0]) == CheckResult::Changed);
    CHECK(draw(submissions[0]) == CheckResult::SamePass);
    repeats.EndPass();
    CHECK(draw(submissions[0]) == CheckResult::OtherPass);
    CHECK(draw(submissions[0]) == CheckResult::SamePass);
    repeats.EndPass();
    ++image->view_epoch;
    CHECK(draw(submissions[0]) == CheckResult::Changed);
    CHECK(draw(submissions[1]) == CheckResult::NewSet);

    CHECK(repeats.Compare(plan, submissions[1], state_of) == CheckResult::SamePass);
    ++image->view_epoch;
    repeats.Keep(plan, state_of);
    CHECK(draw(submissions[1]) == CheckResult::SamePass);

    plan.images[0].write = true;
    CHECK(draw(submissions[1]) == CheckResult::Written);
}
