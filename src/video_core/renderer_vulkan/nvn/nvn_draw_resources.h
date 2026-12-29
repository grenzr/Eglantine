// SPDX-FileCopyrightText: Copyright (c) 2026 seedds (nxnative)
// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later AND MIT


#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <chrono>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <unordered_set>
#include <vector>

#include "video_core/renderer_vulkan/nvn/nvn_pass_state.h"
#include "video_core/renderer_vulkan/nvn/nvn_impl.h"
#include "video_core/renderer_vulkan/nvn/nvn_pipeline_cache.h"

namespace Vulkan::Nvn {

struct ArenaChunk {
    vk::Buffer buffer;
    u8* pointer{};
    u64 size{};
    u64 used{};
};

struct ShadowChunk {
    vk::Buffer buffer;
    u64 size{};
    u64 used{};
};

struct TextureViews {
    std::shared_ptr<Storage> storage;
    std::vector<std::pair<ViewKey, vk::ImageView>> views;
    bool used_in_framebuffer{false};
};

struct DummyImage {
    vk::Image image;
    vk::ImageView view;
};

struct ClearPipelineKey {
    VkRenderPass render_pass{};
    VkSampleCountFlagBits samples{VK_SAMPLE_COUNT_1_BIT};
    u32 color_mask{};
    bool stencil{};
    u32 stencil_mask{};
    u32 stencil_reference{};
    bool operator==(const ClearPipelineKey&) const = default;
};

struct ClearPipelines {
    explicit ClearPipelines(const Device& device);
    VkPipeline Get(const Device& device, const ClearPipelineKey& key);

    vk::ShaderModule vert;
    vk::ShaderModule color_frag;
    vk::ShaderModule stencil_frag;
    vk::PipelineLayout layout;
    std::vector<std::pair<ClearPipelineKey, vk::Pipeline>> pipelines;
};

struct UpscaleDecodePipelines {
    explicit UpscaleDecodePipelines(const Device& device);
    VkPipeline Get(const Device& device, VkRenderPass render_pass);

    vk::ShaderModule vert;
    vk::ShaderModule frag;
    vk::DescriptorSetLayout set_layout;
    vk::PipelineLayout layout;
    std::vector<std::pair<VkRenderPass, vk::Pipeline>> pipelines;
};

enum class DescReason : u32 {
    TextureNoHandle,
    TextureNoStorage,
    TextureIncompatible,
    TextureNoView,
    TexelBuffer,
    UniformUnbound,
    UniformUnresolved,
    StorageUnbound,
    StorageUnresolved,
    StorageZeroSize,
    VertexUnresolved,
    UniformZeroSize,
    Count,
};

[[nodiscard]] constexpr bool DescReasonIsFallback(DescReason reason) {
    switch (reason) {
    case DescReason::UniformUnbound:
    case DescReason::UniformZeroSize:
    case DescReason::StorageUnbound:
    case DescReason::StorageZeroSize:
        return false;
    default:
        return true;
    }
}

[[nodiscard]] constexpr const char* DescReasonName(DescReason reason) {
    switch (reason) {
    case DescReason::TextureNoHandle:
        return "texture handle names no texture";
    case DescReason::TextureNoStorage:
        return "texture has no image";
    case DescReason::TextureIncompatible:
        return "texture type incompatible with the shader";
    case DescReason::TextureNoView:
        return "image view not created";
    case DescReason::TexelBuffer:
        return "texel buffer descriptor";
    case DescReason::UniformUnbound:
        return "uniform buffer slot unbound";
    case DescReason::UniformUnresolved:
        return "uniform buffer range in no pool";
    case DescReason::StorageUnbound:
        return "storage buffer slot unbound";
    case DescReason::StorageUnresolved:
        return "storage buffer range in no pool";
    case DescReason::StorageZeroSize:
        return "storage buffer bound with an address and size 0 (bound as the rest of its pool)";
    case DescReason::UniformZeroSize:
        return "uniform buffer bound with an address and size 0 (reads zero)";
    case DescReason::VertexUnresolved:
        return "vertex buffer range in no pool";
    default:
        return "unknown";
    }
}

enum class BreakCause : u32 {
    SetRenderTargets,
    Barrier,
    Dispatch,
    ReportCounter,
    ReportValue,
    ResetCounter,
    RenderCondition,
    OtherOp,
    FeedbackCopy,
    ContentsUpload,
    LayoutChange,
    MirrorUpload,
    IndirectUpload,
    PassBufferWrites,
    MaskedClear,
    ShadowAlias,
    ReportRead,
    MeshIndirectConvert,
    InlineUpdate,
    SegmentEnd,
    Other,
    Count,
};

[[nodiscard]] constexpr bool SplitsPassForDraw(BreakCause cause) {
    return cause >= BreakCause::FeedbackCopy && cause <= BreakCause::InlineUpdate;
}

[[nodiscard]] constexpr const char* BreakCauseName(BreakCause cause) {
    switch (cause) {
    case BreakCause::SetRenderTargets:
        return "SetRenderTargets";
    case BreakCause::Barrier:
        return "Barrier";
    case BreakCause::Dispatch:
        return "Dispatch";
    case BreakCause::ReportCounter:
        return "ReportCounter";
    case BreakCause::ReportValue:
        return "ReportValue";
    case BreakCause::ResetCounter:
        return "ResetCounter";
    case BreakCause::RenderCondition:
        return "render condition";
    case BreakCause::OtherOp:
        return "copy/clear/other op";
    case BreakCause::FeedbackCopy:
        return "feedback copy";
    case BreakCause::ContentsUpload:
        return "sampled storage contents upload";
    case BreakCause::LayoutChange:
        return "sampled image layout transition";
    case BreakCause::MirrorUpload:
        return "mirror upload";
    case BreakCause::IndirectUpload:
        return "indirect mirror upload";
    case BreakCause::PassBufferWrites:
        return "indirect after pass buffer writes";
    case BreakCause::MaskedClear:
        return "masked clear";
    case BreakCause::SegmentEnd:
        return "segment end";
    case BreakCause::ShadowAlias:
        return "storage shadow alias";
    case BreakCause::ReportRead:
        return "draw reads a counter report of its pass";
    case BreakCause::MeshIndirectConvert:
        return "mesh indirect argument conversion";
    case BreakCause::InlineUpdate:
        return "inline uniform update flush";
    default:
        return "other";
    }
}

[[nodiscard]] constexpr bool StagedVertexSurvives(BreakCause cause, bool pass_shader_writes,
                                                  bool reports_pending,
                                                  bool mesh_convert_survives = false) {
    if (pass_shader_writes || reports_pending) {
        return false;
    }
    switch (cause) {
    case BreakCause::MeshIndirectConvert:
        return mesh_convert_survives;
    case BreakCause::SetRenderTargets:
    case BreakCause::FeedbackCopy:
    case BreakCause::LayoutChange:
    case BreakCause::MaskedClear:
    case BreakCause::ContentsUpload:
        return true;
    default:
        return false;
    }
}

class ReplayCounter {
public:
    void operator++() noexcept {
        *this += 1;
    }
    void operator++(int) noexcept {
        *this += 1;
    }
    void operator+=(u64 amount) noexcept {
        value.store(value.load(std::memory_order_relaxed) + amount, std::memory_order_relaxed);
    }
    [[nodiscard]] u64 load(std::memory_order order = std::memory_order_relaxed) const noexcept {
        return value.load(order);
    }
    [[nodiscard]] operator u64() const noexcept {
        return load();
    }

private:
    std::atomic<u64> value{};
};

struct DrawCounters {
    ReplayCounter draws{};
    ReplayCounter draws_skipped{};
    ReplayCounter draws_skipped_async{};
    ReplayCounter shapes_absent{};
    ReplayCounter shapes_left_open{};
    ReplayCounter depth_passes_left_out{};
    ReplayCounter pass_begins{};
    ReplayCounter sampled_in_general{};
    ReplayCounter repeated_descriptors{};
    ReplayCounter image_set_hits{};
    ReplayCounter image_set_misses{};
    ReplayCounter table_entries_empty{};
    ReplayCounter feedback_overlapping{};
    ReplayCounter feedback_disjoint{};
    ReplayCounter feedback_skipped{};
    ReplayCounter elided_push_constants{};
    ReplayCounter elided_descriptors{};
    ReplayCounter elided_vertex_binds{};
    ReplayCounter elided_index_binds{};
    ReplayCounter driver_bank_uploads{};
    ReplayCounter handle_bank_uploads{};
    ReplayCounter pipeline_state_reuses{};
    ReplayCounter vertex_stage_passes{};
    ReplayCounter vertex_stage_ranges{};
    ReplayCounter vertex_stage_regions{};
    ReplayCounter vertex_stage_bytes{};
    ReplayCounter vertex_stage_reused_ranges{};
    ReplayCounter vertex_stage_reused_bytes{};
    ReplayCounter vertex_stage_binds{};
    ReplayCounter index_stage_binds{};
    std::atomic<u64> shadow_chunks_created{};
    std::atomic<u64> shadow_chunks_destroyed{};
    ReplayCounter pass_breaks{};
    ReplayCounter descriptors_unsupported{};
    std::array<ReplayCounter, static_cast<size_t>(BreakCause::Count)> break_causes{};
    ReplayCounter inline_updates{};
    ReplayCounter inline_updates_superseded{};
    ReplayCounter inline_update_barriers{};
    ReplayCounter inline_flushes_without_copy{};
    ReplayCounter uniform_snapshot_binds{};
    ReplayCounter uniform_snapshot_upload_bytes{};
    ReplayCounter uniform_snapshot_layers{};
    ReplayCounter feedback_copies{};
    ReplayCounter feedback_unsupported{};
    ReplayCounter placeholder_copies{};
    ReplayCounter feedback_depth{};
    ReplayCounter feedback_color{};
    ReplayCounter barriers_kept{};
    ReplayCounter barriers_without_wait{};
    ReplayCounter flip_transitions{};
    ReplayCounter flip_targets_replaced{};
    ReplayCounter feedback_repeat{};
    ReplayCounter render_targets_ops{};
    ReplayCounter render_targets_same{};
    std::array<std::array<ReplayCounter, 16>, 2> fallbacks{};
    ReplayCounter dispatches{};
    ReplayCounter dispatches_indirect{};
    ReplayCounter dispatches_skipped{};
    ReplayCounter frames_with_async_skips{};
    ReplayCounter dispatch_groups{};
    ReplayCounter shadow_creates{};
    ReplayCounter shadow_redirects{};
    ReplayCounter shadow_flush_segment{};
    ReplayCounter shadow_flush_conflict{};
    ReplayCounter shadow_flush_raw{};
    ReplayCounter shadow_bytes_in{};
    ReplayCounter shadow_bytes_out{};
    ReplayCounter shadow_skipped_alias{};
    ReplayCounter shadow_skipped_open_pass{};
    ReplayCounter shadow_skipped_no_room{};
};

struct DrawResources {
    explicit DrawResources(Context::Impl& impl);
    ~DrawResources();

    Context::Impl& impl;
    std::unique_ptr<PipelineCache> cache_instance;
    [[nodiscard]] PipelineCache& Cache();
    void OpenCache(u64 title_id, const std::array<u8, 32>& build_id);
    void CollectCacheRows(std::vector<PipelineCache::Row>& rows);
    std::mutex cache_mutex;
    bool shader_refresh{};
    std::chrono::steady_clock::time_point last_shader_refresh{};
    void MaybeRefreshShaders();
    void OnPresent();
    ClearPipelines clears;
    UpscaleDecodePipelines upscale_decode;
    DrawCounters counters;
    void NoteAsyncSkips(u64 present);
    u64 noted_draw_skips{};
    u64 noted_shapes_absent{};
    u64 noted_shapes_left_open{};
    u64 noted_depth_passes{};
    u64 async_skip_lines{};

    struct FrameTrace {
        std::map<std::pair<u32, u32>, u32> passes;
        u32 dispatches{};
        u32 dispatches_128{};
        std::pair<u32, u32> last_main{};
        std::chrono::steady_clock::time_point last_present{};
    } frame_trace;
    void TracePass(u32 width, u32 height);
    void TraceDispatch(bool tensor_like);
    void TracePresent(u64 present);

    std::unordered_map<u64, std::array<u64, STAGE_COUNT>> program_hashes;
    std::unordered_set<u64> unsubmitted_programs;
    u32 mkw_ground_id{};
    u64 mkw_ground_serial{};
    std::array<u8, 3> mkw_grass_source{};
    u32 mkw_grass_source_lines{};
    struct ParsedComputeControl {
        bool clear_grass_counter{};
        std::optional<VC::NvnControl> control;
        std::string error;
    };
    std::unordered_map<u64, ParsedComputeControl> compute_controls;
    void OnProgramCreated(const std::shared_ptr<const VC::ProgramDesc>& program);
    void ReleaseProgram(u64 serial);
    std::unordered_set<u64> compute_programs;

    struct SamplerVariant {
        s32 steps;
        vk::Sampler sampler;
    };
    std::unordered_map<u64, std::vector<SamplerVariant>> samplers;
    vk::Sampler fallback_sampler;
    s32 anisotropy_steps{0};
    f32 max_sampler_anisotropy{16.0f};
    void RefreshSamplerSetting();
    VkSampler GetSampler(u64 serial, bool boosted);
    [[nodiscard]] std::optional<VideoCommon::PathDiff::Sampler> DescribeSampler(u64 serial) const;
    void ReleaseSampler(u64 serial, u64 after_seq);

    u64 framebuffer_views_epoch{1};
    u64 samplers_epoch{1};
    VkImageView GetView(const Texture& texture, const ViewKey& key, bool for_framebuffer = false);
    std::shared_ptr<TextureViews> TakeViews(Texture& texture);
    std::vector<vk::ImageView> TakeStorageViews(Storage& storage);

    struct Scratch {
        std::shared_ptr<Storage> storage;
        std::shared_ptr<Texture> texture;
        u32 slot{};
        FeedbackSnapshot<Storage> copied;
    };
    std::vector<Scratch> scratch_images;
    u64 next_scratch_serial{0x8000'0000'0000'0000ull};
    Scratch* GetScratch(const Storage& source, u32 slot);
    Scratch* FindScratch(const Storage& storage);
    enum class RetypeTarget { Volume, Cube, Row };
    Scratch* GetRetypedScratch(const Storage& source, u32 slot, RetypeTarget target);
    void TrimScratchImages(u64 present, u64 max_age);

    std::mutex arena_mutex;
    std::vector<std::shared_ptr<ArenaChunk>> free_arenas;
    std::shared_ptr<ArenaChunk> AcquireArena(u64 min_size);
    void ReleaseArenas(std::vector<std::shared_ptr<ArenaChunk>>& chunks);

    std::mutex shadow_mutex;
    std::vector<std::shared_ptr<ShadowChunk>> free_shadows;
    std::shared_ptr<ShadowChunk> AcquireShadow(u64 min_size);
    void ReleaseShadows(std::vector<std::shared_ptr<ShadowChunk>>& chunks);

    std::mutex descriptor_pool_mutex;
    std::vector<std::shared_ptr<vk::DescriptorPool>> free_descriptor_pools;
    std::shared_ptr<vk::DescriptorPool> AcquireDescriptorPool(u32 max_sets);
    void ReleaseDescriptorPools(std::vector<std::shared_ptr<vk::DescriptorPool>>& pools);


    vk::Buffer dummy_buffer;
    vk::Buffer missing_input_buffer;
    std::array<DummyImage, 7> dummy_images;
    VkImageView DummyView(VkImageViewType type);
    VkBuffer DummyBuffer();
    [[nodiscard]] VkBuffer MissingInputBuffer() const {
        return *missing_input_buffer;
    }

    vk::Buffer sink_buffer;
    [[nodiscard]] u64 SinkSlice(u64 program_hash, u32 stage, u32 slot);
    [[nodiscard]] VkBuffer SinkBuffer() const {
        return *sink_buffer;
    }
    void CheckSink(u64 present);
    static constexpr u64 SINK_SLICE_SIZE = 4096;
    static constexpr u32 SINK_SLICES = 256;
    static constexpr u64 SINK_CHECK_PRESENTS = 120;
    struct SinkKey {
        u64 program_hash{};
        u32 stage{};
        u32 slot{};
        bool reported{false};
    };
    std::vector<SinkKey> sink_keys;
    std::map<std::tuple<u64, u32, u32>, u32> sink_index;
    bool sink_overflow_reported{false};

    std::unordered_map<const PipelineBase*, std::array<vk::Buffer, STAGE_COUNT>> constant_buffers;
    VkBuffer ProgramConstants(const PipelineBase& pipeline, u32 stage);

};

}
