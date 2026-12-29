// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <vector>

#include "common/common_types.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

struct VmaAllocator_T;
using VmaAllocator = VmaAllocator_T*;

namespace Common {
class HostMemory;
}

namespace Vulkan {
class Device;
}

namespace Vulkan::Nvn {

constexpr VkBufferUsageFlags POOL_BUFFER_USAGE =
    VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
    VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
    VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
    VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT |
    VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT;

constexpr VkBufferUsageFlags POOL_BUFFER_USAGE_ADDRESSABLE =
    POOL_BUFFER_USAGE | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;

struct ImportedBuffer {
    vk::DeviceMemory memory;
    vk::Buffer buffer;
    VkDeviceSize size{};
};

struct ImportedChunk {
    vk::DeviceMemory memory;
    u8* host{};
    VkDeviceSize size{};
    u32 memory_type_bits{};
    u32 type_index{};
    u64 guest_base{};
    vk::Buffer address_buffer;
    u64 device_address{};
    Common::HostMemory* pin_memory{};
    const void* pin_host{};
    u64 pin_size{};
};

struct HostWindow : ImportedChunk {
    HostWindow() = default;
    HostWindow(const HostWindow&) = delete;
    HostWindow& operator=(const HostWindow&) = delete;
    ~HostWindow();
};

class ImportedChunkIndex {
public:
    void Add(std::shared_ptr<ImportedChunk> chunk) {
        std::unique_lock lock{mutex};
        const auto at = std::ranges::upper_bound(chunks, chunk->host, {}, &HostOf);
        chunks.insert(at, std::move(chunk));
    }

    [[nodiscard]] std::shared_ptr<ImportedChunk> Find(const u8* host, u64 size) const {
        std::shared_lock lock{mutex};
        const auto next = std::ranges::upper_bound(chunks, host, {}, &HostOf);
        if (next == chunks.begin()) {
            return nullptr;
        }
        const std::shared_ptr<ImportedChunk>& chunk = *std::prev(next);
        const u64 offset = static_cast<u64>(host - chunk->host);
        return offset <= chunk->size && size <= chunk->size - offset ? chunk : nullptr;
    }

    void Clear() noexcept {
        std::unique_lock lock{mutex};
        chunks.clear();
    }

private:
    [[nodiscard]] static const u8* HostOf(const std::shared_ptr<ImportedChunk>& chunk) noexcept {
        return chunk->host;
    }

    mutable std::shared_mutex mutex;
    std::vector<std::shared_ptr<ImportedChunk>> chunks;
};

class HostImporter {
public:
    HostImporter(const Device& device, VmaAllocator allocator);

    [[nodiscard]] bool Available() const noexcept {
        return get_properties != nullptr;
    }

    [[nodiscard]] u64 Alignment() const noexcept {
        return min_alignment;
    }

    [[nodiscard]] bool IsAligned(const void* ptr, u64 size) const noexcept;

    VkResult Import(void* ptr, VkDeviceSize size, VkBufferUsageFlags usage, ImportedBuffer& out,
                    std::string& error) const;

    [[nodiscard]] bool ProbeSharedMapping(VkBufferUsageFlags usage, std::string& error,
                                          VkResult& out_result) const;

    static void MakeResident(const u8* ptr, VkDeviceSize size);

    struct PhysicalMemory {
        u64 total{};
        u64 available{};
    };

    [[nodiscard]] static PhysicalMemory QueryPhysicalMemory() noexcept;

    struct ImportTiming {
        u64 resident_ns{};
        u64 props_ns{};
        u64 alloc_ns{};
    };

    VkResult ImportChunk(u8* ptr, VkDeviceSize size, VkBufferUsageFlags usage, ImportedChunk& out,
                         std::string& error, ImportTiming* timing = nullptr) const;

    VkResult CreateBufferInChunk(const ImportedChunk& chunk, VkDeviceSize offset, VkDeviceSize size,
                                 VkBufferUsageFlags usage, vk::Buffer& out,
                                 std::string& error) const;

private:
    const Device& device;
    VmaAllocator allocator;
    PFN_vkGetMemoryHostPointerPropertiesEXT get_properties{};
    u64 min_alignment{};
};

}
