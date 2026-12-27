// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <memory>
#include <unordered_map>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/renderer_vulkan/nvn/nvn_image_set_memo.h"
#include "video_core/renderer_vulkan/nvn/nvn_vertex_stage.h"

namespace {

using Vulkan::Nvn::DrawPlan;
using Vulkan::Nvn::ImageSetMemo;
using Vulkan::Nvn::ImageSetStamp;
using Vulkan::Nvn::ImageSetWord;
using Vulkan::Nvn::InFlight;
using Vulkan::Nvn::ServedVertexRanges;
using Vulkan::Nvn::Storage;
using Vulkan::Nvn::Texture;

struct Fixture {
    std::unordered_map<u32, std::shared_ptr<Texture>> textures;
    std::unordered_map<u32, u64> samplers{{1, 0x51}, {2, 0x52}};
    std::array<ImageSetWord, 2> words{{{5 | 1u << 20, 0, 1}, {6 | 2u << 20, 0, 1}}};
    ImageSetStamp stamp{10, 20, 30};
    const Storage* target{};
    InFlight flight;
    ImageSetMemo memo;

    Fixture() {
        flight.seq = 10;
        textures[5] = Make(0x105);
        textures[6] = Make(0x106);
    }

    static std::shared_ptr<Texture> Make(u64 serial) {
        auto texture = std::make_shared<Texture>();
        texture->serial = serial;
        texture->storage = std::make_shared<Storage>();
        texture->storage->current_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        return texture;
    }

    auto TextureAt() {
        return [this](u32 id) -> const std::shared_ptr<Texture>& { return textures[id]; };
    }

    auto SamplerAt() {
        return [this](u32 id) { return samplers[id]; };
    }

    auto IsTarget() {
        return [this](const Storage* storage) { return storage == target; };
    }

    void Keep() {
        DrawPlan plan;
        plan.flight = &flight;
        std::vector<VkDescriptorImageInfo> infos;
        for (const ImageSetWord& word : words) {
            Texture& texture = *textures[word.TextureId()];
            const u32 use =
                plan.UseImage(texture.storage, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, true);
            plan.BindImage(static_cast<u32>(infos.size()), use, &texture, {},
                           VK_IMAGE_VIEW_TYPE_2D, false, false);
            infos.push_back({VK_NULL_HANDLE, VK_NULL_HANDLE,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
        }
        memo.Keep(words, ImageSetMemo::HashOf(words), stamp, plan, infos, TextureAt(), SamplerAt(),
                  IsTarget());
    }

    const ImageSetMemo::Set* Find() {
        return memo.Find(words, ImageSetMemo::HashOf(words), stamp, TextureAt(), SamplerAt(),
                         IsTarget());
    }
};

}

TEST_CASE("NVN image set memo: a remembered set gives the same plan", "[nvn]") {
    Fixture f;
    CHECK(f.Find() == nullptr);
    f.Keep();
    const ImageSetMemo::Set* const set = f.Find();
    REQUIRE(set != nullptr);

    InFlight next;
    next.seq = 11;
    DrawPlan plan;
    plan.flight = &next;
    std::vector<VkDescriptorImageInfo> infos;
    ImageSetMemo::Serve(*set, plan, infos);
    REQUIRE(plan.images.size() == 2);
    REQUIRE(plan.bindings.size() == 2);
    CHECK(infos.size() == 2);
    CHECK(plan.images[0].storage == f.textures[5]->storage.get());
    CHECK(plan.bindings[1].texture == f.textures[6].get());
    CHECK(next.touched.size() == 2);
    CHECK(plan.UseImage(f.textures[6]->storage, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, true) ==
          1);
    CHECK(plan.images.size() == 2);
}

TEST_CASE("NVN image set memo: a changed texture table entry is noticed", "[nvn]") {
    Fixture f;
    f.Keep();
    f.stamp.submission = 11;
    CHECK(f.Find() != nullptr);
    f.textures[6] = Fixture::Make(0x206);
    f.stamp.submission = 12;
    CHECK(f.Find() == nullptr);
    f.textures[6].reset();
    f.stamp.textures = 21;
    CHECK(f.Find() == nullptr);
}

TEST_CASE("NVN image set memo: a changed sampler table entry is noticed", "[nvn]") {
    Fixture f;
    f.Keep();
    f.samplers[2] = 0x62;
    f.stamp.submission = 11;
    CHECK(f.Find() == nullptr);
    f.samplers[2] = 0x52;
    CHECK(f.Find() != nullptr);
    f.stamp.samplers = 31;
    CHECK(f.Find() == nullptr);
}

TEST_CASE("NVN image set memo: a changed image layout is noticed", "[nvn]") {
    Fixture f;
    f.Keep();
    REQUIRE(f.Find() != nullptr);
    f.textures[5]->storage->current_layout = VK_IMAGE_LAYOUT_GENERAL;
    CHECK(f.Find() == nullptr);
}

TEST_CASE("NVN image set memo: a recreated image is noticed", "[nvn]") {
    Fixture f;
    f.Keep();
    REQUIRE(f.Find() != nullptr);
    ++f.textures[5]->storage->view_epoch;
    CHECK(f.Find() == nullptr);
    f.Keep();
    REQUIRE(f.Find() != nullptr);
    f.textures[5]->storage->image_failed = true;
    CHECK(f.Find() == nullptr);
}

TEST_CASE("NVN image set memo: a render target is never served or kept", "[nvn]") {
    Fixture f;
    f.Keep();
    REQUIRE(f.Find() != nullptr);
    f.target = f.textures[6]->storage.get();
    CHECK(f.Find() == nullptr);
    Fixture g;
    g.target = g.textures[6]->storage.get();
    g.Keep();
    g.target = nullptr;
    CHECK(g.Find() == nullptr);
}

TEST_CASE("NVN image set memo: another shader shape is another set", "[nvn]") {
    Fixture f;
    f.Keep();
    f.words[0].shape = 2;
    CHECK(f.Find() == nullptr);
}

TEST_CASE("NVN vertex staging: a served range counts for its own scan only", "[nvn]") {
    ServedVertexRanges served;
    CHECK_FALSE(served.Contains({0x1000, 64}));
    served.Note({0x1000, 64});
    CHECK(served.Contains({0x1000, 64}));
    CHECK(served.Contains({0x1000, 32}));
    CHECK_FALSE(served.Contains({0x1000, 65}));
    CHECK_FALSE(served.Contains({0x1010, 16}));
    served.NextScan();
    CHECK_FALSE(served.Contains({0x1000, 64}));
}
