// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <limits>

#include <boost/container/small_vector.hpp>

#include "video_core/buffer_cache/buffer_cache_base.h"
#include "video_core/buffer_cache/memory_tracker_base.h"
#include "video_core/buffer_cache/usage_tracker.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/renderer_vulkan/vk_compute_pass.h"
#include "video_core/renderer_vulkan/vk_host_import.h"
#include "video_core/renderer_vulkan/vk_master_semaphore.h"
#include "video_core/renderer_vulkan/vk_multi_range_buffer.h"
#include "video_core/renderer_vulkan/vk_staging_buffer_pool.h"
#include "video_core/renderer_vulkan/vk_stereo_buffer_replay.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/surface.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

class Device;
class DescriptorPool;
class Scheduler;
struct HostVertexBinding;

class BufferCacheRuntime;

class Buffer : public VideoCommon::BufferBase {
public:
    explicit Buffer(BufferCacheRuntime&, VideoCommon::NullBufferParams null_params);
    explicit Buffer(BufferCacheRuntime& runtime, VAddr cpu_addr_, u64 size_bytes_,
                    bool sparse_compatible_);

    [[nodiscard]] VkBufferView View(u32 offset, u32 size, VideoCore::Surface::PixelFormat format);

    [[nodiscard]] VkBuffer Handle() const noexcept {
        return *buffer;
    }

    [[nodiscard]] VkDeviceAddress DeviceAddress() const noexcept {
        return device_address;
    }

    [[nodiscard]] bool IsSparseCompatible() const noexcept {
        return sparse_compatible;
    }

    [[nodiscard]] vk::MemoryLocation Location() const noexcept {
        return buffer.Location();
    }

    [[nodiscard]] bool IsRegionUsed(u64 offset, u64 size) const noexcept;

    [[nodiscard]] bool IsRegionUsedInPass(u64 offset, u64 size) const noexcept;

    void NoteUpload() noexcept;

    void MarkUsage(u64 offset, u64 size) noexcept;

    void ResetUsageTracking() noexcept;

    void ResetPrevUsageTracking() noexcept {
        if (prev_tracker_dirty) {
            prev_tracker.Reset();
            prev_tracker_dirty = false;
        }
        prev_whole_used = false;
        prev_usage_tick = 0;
    }

    [[nodiscard]] u64 LastUsageTick() const noexcept {
        return last_usage_tick;
    }

    operator VkBuffer() const noexcept {
        return *buffer;
    }

private:
    struct BufferView {
        u32 offset;
        u32 size;
        VideoCore::Surface::PixelFormat format;
        vk::BufferView handle;
    };

    const Device* device{};
    Scheduler* scheduler{};
    vk::Buffer buffer;
    std::vector<BufferView> views;
    void RollUsageTick(u64 now) noexcept;
    void MarkUsageWhole(u64 now) noexcept;
    void MarkUsageSlow(u64 offset, u64 size, u64 now) noexcept;

    VideoCommon::UsageTracker tracker;
    VideoCommon::UsageTracker prev_tracker;
    VideoCommon::UsageTracker pass_tracker;
    VkDeviceAddress device_address{};
    u64 last_usage_tick{};
    u64 prev_usage_tick{};
    u64 pass_epoch{};
    u64 last_mark_tick{~u64{0}};
    u64 last_mark_epoch{};
    u64 last_mark_offset{};
    u64 last_mark_size{};
    u64 last_upload_tick{};
    std::array<u64, 2> last_tracked_offset{~u64{0}, ~u64{0}};
    std::array<u64, 2> last_tracked_size{};
    u32 usage_serial{};
    bool is_null{};
    bool sparse_compatible{};
    bool has_usage_tracking{};
    bool curr_whole_used{};
    bool prev_whole_used{};
    bool tracker_dirty{};
    bool prev_tracker_dirty{};
};

class QuadIndexBuffer;

class BufferCacheRuntime {
    friend Buffer;

    using PrimitiveTopology = Tegra::Engines::Maxwell3D::Regs::PrimitiveTopology;
    using IndexFormat = Tegra::Engines::Maxwell3D::Regs::IndexFormat;

public:
    explicit BufferCacheRuntime(const Device& device_, MemoryAllocator& memory_manager_,
                                Scheduler& scheduler_, StagingBufferPool& staging_pool_,
                                GuestDescriptorQueue& guest_descriptor_queue,
                                ComputePassDescriptorQueue& compute_pass_descriptor_queue,
                                DescriptorPool& descriptor_pool);

    void TickFrame(Common::SlotVector<Buffer>& slot_buffers) noexcept;

    u32 SetVertexRepackLayout(const Tegra::Engines::Maxwell3D::Regs& regs, bool dynamic_input,
                              bool state_dirty = true);

    [[nodiscard]] u32 VertexRepackBindings() const noexcept {
        return vertex_repack_mask;
    }

    bool IsVertexRepacked(u32 binding) const {
        return (vertex_repack_mask & (1U << binding)) != 0;
    }

    [[nodiscard]] u64 CurrentTick() const noexcept {
        return master_semaphore.CurrentTick();
    }

    bool AnyVertexRepacked() const {
        return vertex_repack_mask != 0;
    }

    bool IsFree(u64 tick);

    void Wait(u64 tick);

    void WaitSubmittedTick(u64 tick);

    void Finish();

    u64 GetDeviceLocalMemory() const;

    u64 GetDeviceMemoryUsage() const;

    bool CanReportMemoryUsage() const;

    u32 GetUniformBufferAlignment() const;

    u32 GetStorageBufferAlignment() const;

    u64 GetMaxStorageBufferRange() const;

    [[nodiscard]] StagingBufferRef UploadStagingBuffer(size_t size);

    [[nodiscard]] StagingBufferRef DownloadStagingBuffer(size_t size, bool deferred = false);

    bool CanReorderUpload(Buffer& buffer, std::span<const VideoCommon::BufferCopy> copies);

    void FreeDeferredStagingBuffer(StagingBufferRef& ref);

    void PreCopyBarrier();

    void CopyBuffer(VkBuffer dst_buffer, VkBuffer src_buffer,
                    std::span<const VideoCommon::BufferCopy> copies, bool barrier,
                    bool can_reorder_upload = false);

    void PostCopyBarrier();

    void ClearBuffer(VkBuffer dest_buffer, u32 offset, size_t size, u32 value);

    void BindIndexBuffer(PrimitiveTopology topology, IndexFormat index_format, u32 first_index,
                         u32 num_indices, VkBuffer buffer, u32 offset, u32 size, bool provoke_last);

    void BindQuadIndexBuffer(PrimitiveTopology topology, u32 first, u32 count, bool provoke_last);
    void BindGeneratedIndexBuffer(const StagingBufferRef& indices);

    void BindVertexBuffer(u32 index, VkBuffer buffer, u32 offset, u32 size, u32 stride);

    void BindVertexBuffers(VideoCommon::HostBindings<Buffer>& bindings);

    void BindTransformFeedbackBuffer(u32 index, VkBuffer buffer, u32 offset, u32 size);

    void BindTransformFeedbackBuffers(VideoCommon::HostBindings<Buffer>& bindings);

    struct StreamUniformRef {
        VkBuffer buffer;
        VkDeviceAddress device_address;
        u32 offset;
        const u8* mapped{};
        u32 alloc_size{};
        u64 stream_epoch0{};
        u64 stream_epoch1{};
    };

    std::span<u8> BindMappedUniformBuffer([[maybe_unused]] size_t stage,
                                          [[maybe_unused]] u32 binding_index,
                                          u32 size) {
        const StagingBufferRef ref = staging_pool.Request(size, MemoryUsage::Upload);
        const bool stream = ref.buffer == staging_pool.StreamBuf();
        const auto epochs =
            stream ? staging_pool.StreamRangeEpochs(ref.offset, size) : std::pair<u64, u64>{0, 0};
        last_stream_uniform = StreamUniformRef{
            .buffer = ref.buffer,
            .device_address = ref.device_address,
            .offset = static_cast<u32>(ref.offset),
            .mapped = ref.mapped_span.data(),
            .alloc_size = size,
            .stream_epoch0 = epochs.first,
            .stream_epoch1 = epochs.second,
        };
        RebindStreamUniform(last_stream_uniform, size);
        return ref.mapped_span;
    }

    [[nodiscard]] bool IsStreamUniformAlive(const StreamUniformRef& ref) const noexcept {
        if (ref.stream_epoch0 != 0) [[likely]] {
            return staging_pool.IsStreamRangeReusable(ref.offset, ref.alloc_size, ref.stream_epoch0,
                                                      ref.stream_epoch1);
        }
        return false;
    }

    [[nodiscard]] bool HostImportByDefault() const noexcept {
#if defined(__linux__) && !defined(__ANDROID__)
        return device.IsExtExternalMemoryHost() &&
               device.GetDriverID() == VK_DRIVER_ID_NVIDIA_PROPRIETARY;
#else
        return false;
#endif
    }

    [[nodiscard]] bool CanImportHostMemory() const noexcept {
        return host_importer.Usable();
    }

    [[nodiscard]] uintptr_t HostImportChunkSize() const {
        return host_importer.ChunkSize();
    }

    bool TryBindImportedUniformBuffer(const u8* host_ptr, u32 size,
                                      std::span<const u8> chunk = {}) {
        const u64 alignment = device.GetUniformBufferAlignment();
        if (alignment > 1 && (reinterpret_cast<uintptr_t>(host_ptr) & 0xfff) % alignment != 0) {
            return false;
        }
        HostImporter::Ref ref;
        if (!host_importer.Get(host_ptr, size, ref, chunk)) {
            return false;
        }
        guest_descriptor_queue.AddBuffer(ref.buffer, ref.address, ref.offset, size);
        guest_descriptor_queue.TraceMappedBuffer({host_ptr, size});
        return true;
    }

    [[nodiscard]] StreamUniformRef LastStreamUniformRef() const noexcept {
        return last_stream_uniform;
    }

    void RebindStreamUniform(const StreamUniformRef& ref, u32 size) {
        if (ref.stream_epoch0 != 0) [[likely]] {
            staging_pool.TouchStreamRange(ref.offset, ref.alloc_size);
        }
        guest_descriptor_queue.AddBuffer(ref.buffer, ref.device_address, ref.offset, size);
        if (ref.mapped) guest_descriptor_queue.TraceMappedBuffer({ref.mapped, size});
    }

    [[nodiscard]] VkDeviceSize SparseAlignmentFor(bool sparse_compatible) const noexcept {
        if (!sparse_compatible || !multi_range_buffers.use_sparse) {
            return 0;
        }
        return multi_range_buffers.block_size;
    }

    [[nodiscard]] bool PrefersSparseSources() const noexcept {
        return multi_range_buffers.use_sparse;
    }

    void ResetMultiRange() noexcept {
        multi_range_sources.clear();
        multi_range_total = 0;
    }

    void PushMultiRangeSource(const Buffer& buffer, u32 offset, u32 size) {
        const vk::MemoryLocation location = buffer.Location();
        multi_range_sources.push_back(MultiRangeSource{
            .handle = buffer.Handle(),
            .memory = location.memory,
            .memory_offset = location.offset,
            .offset = offset,
            .size = size,
            .write_tick = buffer.getWriteTick(),
            .memory_type = location.memory_type,
        });
        multi_range_total += size;
    }

    bool BindMultiRangeStorageBuffer(u64 key, bool is_written);

    void InvalidateMultiRange(u64 key) {
        multi_range_buffers.Invalidate(key);
    }

    void OnBufferDeleted(const Buffer& buffer) {
        multi_range_buffers.DropOwner(scheduler, buffer.Handle());
    }

    void BindUniformBuffer(const Buffer& buffer, u32 offset, u32 size) {
        if (auto* replay = StereoBufferReplay::Active()) {
            const auto binding = replay->Bind(
                {buffer.Handle(), buffer.DeviceAddress(), offset, size}, false, false);
            guest_descriptor_queue.AddBuffer(binding.buffer, binding.address, binding.offset,
                                             binding.size);
            return;
        }
        BindBuffer(buffer, offset, size);
    }

    void BindStorageBuffer(const Buffer& buffer, u32 offset, u32 size,
                           bool is_written) {
        if (auto* replay = StereoBufferReplay::Active()) {
            const auto binding = replay->Bind(
                {buffer.Handle(), buffer.DeviceAddress(), offset, size}, is_written, true);
            guest_descriptor_queue.AddBuffer(binding.buffer, binding.address, binding.offset,
                                             binding.size);
            return;
        }
        BindBuffer(buffer, offset, size);
    }

    void BindTextureBuffer(Buffer& buffer, u32 offset, u32 size,
                           VideoCore::Surface::PixelFormat format) {
        if (auto* replay = StereoBufferReplay::Active()) {
            replay->Reject(); // Texel-buffer aliases are not isolated by this diagnostic yet.
        }
        // An unmapped texture buffer has no format; its view is the null buffer's anyway.
        if (format == VideoCore::Surface::PixelFormat::Invalid) {
            format = VideoCore::Surface::PixelFormat::R8_UNORM;
        }
        guest_descriptor_queue.AddTexelBuffer(buffer.View(offset, size, format),
                                              buffer.DeviceAddress(), offset, size,
                                              TexelBufferFormat(format));
    }

    bool ShouldLimitDynamicStorageBuffers() const {
        return limit_dynamic_storage_buffers;
    }

    u32 GetMaxDynamicStorageBuffers() const {
        return max_dynamic_storage_buffers;
    }

private:
    bool hoist_next_upload{};

    void BindBuffer(const Buffer& buffer, u32 offset, u32 size) {
        const VkBuffer handle = buffer.Handle();
        if (handle == VK_NULL_HANDLE) {
            guest_descriptor_queue.AddBuffer(handle, 0, 0, VK_WHOLE_SIZE);
        } else {
            guest_descriptor_queue.AddBuffer(handle, buffer.DeviceAddress(), offset, size);
        }
    }

    VkFormat TexelBufferFormat(VideoCore::Surface::PixelFormat format) const;

    void ReserveNullBuffer();
    vk::Buffer CreateNullBuffer();

    const Device& device;
    MemoryAllocator& memory_allocator;
    Scheduler& scheduler;
    const MasterSemaphore& master_semaphore;
    StagingBufferPool& staging_pool;
    HostImporter host_importer;
    GuestDescriptorQueue& guest_descriptor_queue;

    std::array<std::shared_ptr<QuadIndexBuffer>, 2> quad_array_index_buffers;
    std::array<std::shared_ptr<QuadIndexBuffer>, 2> quad_strip_index_buffers;

    vk::Buffer null_buffer;

    std::unique_ptr<Uint8Pass> uint8_pass;
    std::unique_ptr<VertexRepackPass> vertex_repack_pass;
    u32 vertex_repack_mask{};
    bool static_vertex_repack{};
    bool vertex_repack_layout_valid{};
    bool vertex_repack_dynamic_input{};
    QuadIndexedPass quad_index_pass;

    MultiRangeBufferCache multi_range_buffers;
    boost::container::small_vector<MultiRangeSource, 16> multi_range_sources;
    VkDeviceSize multi_range_total{};

    StreamUniformRef last_stream_uniform{};

    bool limit_dynamic_storage_buffers = false;
    u32 max_dynamic_storage_buffers = (std::numeric_limits<u32>::max)();

    VkBuffer bound_index_buffer = VK_NULL_HANDLE;
    VkDeviceSize bound_index_offset = 0;
    VkIndexType bound_index_type = VK_INDEX_TYPE_UINT32;
    u64 bound_index_epoch = 0;
    PrimitiveTopology bound_index_topology{};
    IndexFormat bound_index_format{};
    u32 bound_index_first = 0;
    u32 bound_index_num = 0;
    VkBuffer bound_index_source = VK_NULL_HANDLE;
    u32 bound_index_source_offset = 0;
    bool bound_index_provoke_last = false;
    bool bound_index_valid = false;
};

struct BufferCacheParams {
    using Runtime = Vulkan::BufferCacheRuntime;
    using Buffer = Vulkan::Buffer;
    using Async_Buffer = Vulkan::StagingBufferRef;
    using MemoryTracker = VideoCommon::MemoryTrackerBase<Tegra::MaxwellDeviceMemoryManager>;
};

using BufferCache = VideoCommon::BufferCache<BufferCacheParams>;

}
