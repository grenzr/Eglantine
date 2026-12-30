// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <vector>

#include "common/common_types.h"
#include "video_core/nvn/shader/nvn_driver_layout.h"
#include "video_core/renderer_vulkan/nvn/nvn_draw_plan.h"
#include "video_core/renderer_vulkan/nvn/nvn_impl.h"

namespace Vulkan::Nvn {

struct ImageSetWord {
    u32 texture{};
    u32 sampler{};
    u32 shape{};

    [[nodiscard]] static constexpr u32 ShapeOf(u32 type, u32 count, bool is_integer,
                                               bool word_pair) {
        return type | u32{is_integer} << 8 | u32{word_pair} << 9 | (count > 1 ? 1u << 10 : 0u);
    }
    [[nodiscard]] constexpr u32 TextureId() const {
        return VideoCommon::Nvn::TextureIdOf(texture);
    }
    [[nodiscard]] constexpr u32 SamplerId() const {
        return (texture | sampler) >> 20;
    }

    bool operator==(const ImageSetWord&) const = default;
};

struct ImageSetStamp {
    u64 submission{};
    u64 textures{};
    u64 samplers{};

    bool operator==(const ImageSetStamp&) const = default;
};

class HandleTableMemo {
public:
    static constexpr size_t TABLES = 16;

    struct Key {
        u64 address{};
        u32 count{};
        u32 stride{};
        u32 texture_base{};

        bool operator==(const Key&) const = default;
    };

    template <typename IsEmpty>
    [[nodiscard]] std::span<const u32> Filled(const Key& key, const ImageSetStamp& stamp,
                                              std::span<const u8> bytes, IsEmpty&& is_empty) {
        Table* table = &tables.front();
        for (Table& candidate : tables) {
            if (candidate.key == key) {
                table = &candidate;
                break;
            }
            if (candidate.used < table->used) {
                table = &candidate;
            }
        }
        table->used = ++clock;
        if (table->key == key && table->stamp == stamp && std::ranges::equal(table->bytes, bytes)) {
            return table->filled;
        }
        table->key = key;
        table->stamp = stamp;
        table->bytes.assign(bytes.begin(), bytes.end());
        table->filled.clear();
        for (u32 i = 0; i < key.count; ++i) {
            u32 word;
            std::memcpy(&word, table->bytes.data() + size_t{i} * key.stride, sizeof(word));
            if (!is_empty(word)) {
                table->filled.push_back(i);
            }
        }
        return table->filled;
    }

private:
    struct Table {
        Key key;
        ImageSetStamp stamp;
        std::vector<u8> bytes;
        std::vector<u32> filled;
        u64 used{};
    };
    std::array<Table, TABLES> tables;
    u64 clock{};
};

class ImageSetMemo {
public:
    static constexpr size_t MAX_IMAGES = 16;
    static constexpr size_t SETS = 1024;

    struct Item {
        Texture* texture{};
        const Storage* storage{};
        u64 texture_serial{};
        u64 sampler_serial{};
        u64 view_epoch{};
        VkFormat storage_format{};
        VkImageLayout storage_layout{};
    };

    struct Set {
        u64 hash{};
        u32 count{};
        u32 uses{};
        ImageSetStamp stamp;
        std::array<ImageSetWord, MAX_IMAGES> words;
        std::array<Item, MAX_IMAGES> items;
        std::array<VkDescriptorImageInfo, MAX_IMAGES> infos;
        std::array<DrawPlan::ImageUse, MAX_IMAGES> images;
        std::array<DrawPlan::ImageBinding, MAX_IMAGES> bindings;
        std::array<u32, 64> heads;
        bool tracked_images{};
    };

    [[nodiscard]] static u64 HashOf(std::span<const ImageSetWord> words) {
        u64 hash = 0x9E3779B97F4A7C15ull ^ words.size();
        for (const ImageSetWord& word : words) {
            hash = (hash ^ (u64{word.sampler} << 32 | word.texture)) * 0xff51afd7ed558ccdull;
            hash = (hash ^ (hash >> 32) ^ word.shape) * 0xc4ceb9fe1a85ec53ull;
        }
        return hash ^ (hash >> 29);
    }

    template <typename TextureAt, typename SamplerAt, typename IsTarget>
    [[nodiscard]] const Set* Find(std::span<const ImageSetWord> words, u64 hash,
                                  const ImageSetStamp& stamp, TextureAt&& texture_at,
                                  SamplerAt&& sampler_at, IsTarget&& is_target) {
        if (sets.empty()) {
            return nullptr;
        }
        Set& set = sets[hash % SETS];
        if (set.hash != hash || set.count != words.size() ||
            !std::ranges::equal(words, std::span{set.words}.first(set.count))) {
            return nullptr;
        }
        if (set.stamp != stamp) {
            if (set.stamp.samplers != stamp.samplers) {
                return nullptr;
            }
            for (u32 i = 0; i < set.count; ++i) {
                const Item& item = set.items[i];
                const auto& texture = texture_at(words[i].TextureId());
                if (texture.get() != item.texture || texture->serial != item.texture_serial ||
                    sampler_at(words[i].SamplerId()) != item.sampler_serial) {
                    return nullptr;
                }
            }
            set.stamp = stamp;
        }
        for (u32 i = 0; i < set.count; ++i) {
            const Item& item = set.items[i];
            const Storage* const storage = item.texture->storage.get();
            if (storage != item.storage || storage->image_failed ||
                storage->view_epoch != item.view_epoch ||
                storage->current_layout != item.storage_layout ||
                storage->host.format != item.storage_format || is_target(storage)) {
                return nullptr;
            }
        }
        return &set;
    }

    template <typename TextureAt, typename SamplerAt, typename IsTarget>
    void Keep(std::span<const ImageSetWord> words, u64 hash, const ImageSetStamp& stamp,
              const DrawPlan& plan, std::span<const VkDescriptorImageInfo> infos,
              TextureAt&& texture_at, SamplerAt&& sampler_at, IsTarget&& is_target) {
        if (words.empty() || words.size() > MAX_IMAGES || infos.size() != words.size() ||
            plan.bindings.size() != words.size() || plan.images.size() > words.size()) {
            return;
        }
        if (sets.empty()) {
            sets.resize(SETS);
        }
        Set& set = sets[hash % SETS];
        set.count = 0;
        for (size_t i = 0; i < words.size(); ++i) {
            const auto& texture = texture_at(words[i].TextureId());
            const u64 sampler = sampler_at(words[i].SamplerId());
            if (!texture || texture.get() != plan.bindings[i].texture || !texture->storage ||
                texture->storage->scale_owner != nullptr || sampler == 0 ||
                is_target(texture->storage.get())) {
                return;
            }
            const Storage& storage = *texture->storage;
            set.items[i] = {
                .texture = texture.get(),
                .storage = &storage,
                .texture_serial = texture->serial,
                .sampler_serial = sampler,
                .view_epoch = storage.view_epoch,
                .storage_format = storage.host.format,
                .storage_layout = storage.current_layout,
            };
        }
        std::ranges::copy(words, set.words.begin());
        std::ranges::copy(infos, set.infos.begin());
        std::ranges::copy(plan.images, set.images.begin());
        std::ranges::copy(plan.bindings, set.bindings.begin());
        set.heads = plan.image_heads;
        set.tracked_images = plan.tracked_images;
        set.uses = static_cast<u32>(plan.images.size());
        set.stamp = stamp;
        set.hash = hash;
        set.count = static_cast<u32>(words.size());
    }

    static void Serve(const Set& set, DrawPlan& plan,
                      std::vector<VkDescriptorImageInfo>& infos) {
        plan.images.assign(set.images.begin(), set.images.begin() + set.uses);
        plan.bindings.assign(set.bindings.begin(), set.bindings.begin() + set.count);
        plan.image_heads = set.heads;
        plan.tracked_images |= set.tracked_images;
        infos.assign(set.infos.begin(), set.infos.begin() + set.count);
        for (u32 i = 0; i < set.count; ++i) {
            plan.flight->RetainStorage(set.items[i].texture->storage);
        }
    }

    [[nodiscard]] static u64 SampledInGeneral(const Set& set) {
        return std::ranges::count(std::span{set.items}.first(set.count), VK_IMAGE_LAYOUT_GENERAL,
                                  &Item::storage_layout);
    }

private:
    std::vector<Set> sets;
};

}
