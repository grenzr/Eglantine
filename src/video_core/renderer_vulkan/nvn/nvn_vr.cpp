// SPDX-License-Identifier: GPL-3.0-or-later

// Stereo (VR) rendering on the NVN replay: the tee'd dispatch table, the eye twins and the
// per-frame eye cameras. The rules are in nvn_vr.h; the recording around them is in nvn_draw.cpp
// (passes), nvn_draw_descriptors.cpp (per-eye descriptors) and nvn_exec.cpp (Recorder).

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "common/logging.h"
#include "common/switches.h"
#include "video_core/renderer_vulkan/nvn/nvn_command_stream.h"
#include "video_core/renderer_vulkan/nvn/nvn_impl.h"
#include "video_core/renderer_vulkan/nvn/nvn_vr.h"
#include "video_core/renderer_vulkan/vk_vr_presenter.h"

namespace Vulkan::Nvn {

thread_local TeeTarget tee_target;

namespace {

template <auto Member>
struct Thunk;

template <typename... Args, void (VKAPI_PTR* vk::DeviceDispatch::*Member)(VkCommandBuffer, Args...)>
struct Thunk<Member> {
    static VKAPI_ATTR void VKAPI_CALL Call(VkCommandBuffer cmd, Args... args) {
        const TeeTarget& target = tee_target;
        (target.real->*Member)(cmd, args...);
        if (target.eye != VK_NULL_HANDLE) {
            (target.real->*Member)(target.eye, args...);
        }
    }
};

} // Anonymous namespace

void BuildTeeDispatch(const vk::DeviceDispatch& real, vk::DeviceDispatch& tee) {
    tee = real;
#define TEE(name)                                                                                  \
    if (real.name != nullptr) {                                                                    \
        tee.name = &Thunk<&vk::DeviceDispatch::name>::Call;                                        \
    }
    TEE(vkCmdBindPipeline)
    TEE(vkCmdBindVertexBuffers)
    TEE(vkCmdBindVertexBuffers2EXT)
    TEE(vkCmdBindIndexBuffer)
    // The bindless table's set; a draw's own set is bound per eye (DrawContext::PushPlan).
    TEE(vkCmdBindDescriptorSets)
    TEE(vkCmdPushConstants)
    TEE(vkCmdClearAttachments)
    TEE(vkCmdDraw)
    TEE(vkCmdDrawIndexed)
    TEE(vkCmdDrawIndirect)
    TEE(vkCmdDrawIndexedIndirect)
    TEE(vkCmdDrawIndirectCount)
    TEE(vkCmdDrawIndexedIndirectCount)
    TEE(vkCmdDrawMeshTasksEXT)
    TEE(vkCmdDrawMeshTasksIndirectEXT)
    TEE(vkCmdDrawMeshTasksIndirectCountEXT)
    TEE(vkCmdSetViewport)
    TEE(vkCmdSetScissor)
    TEE(vkCmdSetBlendConstants)
    TEE(vkCmdSetDepthBias)
    TEE(vkCmdSetDepthBounds)
    TEE(vkCmdSetLineWidth)
    TEE(vkCmdSetStencilCompareMask)
    TEE(vkCmdSetStencilReference)
    TEE(vkCmdSetStencilWriteMask)
    TEE(vkCmdSetCullModeEXT)
    TEE(vkCmdSetDepthBoundsTestEnableEXT)
    TEE(vkCmdSetDepthCompareOpEXT)
    TEE(vkCmdSetDepthTestEnableEXT)
    TEE(vkCmdSetDepthWriteEnableEXT)
    TEE(vkCmdSetPrimitiveRestartEnableEXT)
    TEE(vkCmdSetRasterizerDiscardEnableEXT)
    TEE(vkCmdSetDepthBiasEnableEXT)
    TEE(vkCmdSetLogicOpEnableEXT)
    TEE(vkCmdSetDepthClampEnableEXT)
    TEE(vkCmdSetFrontFaceEXT)
    TEE(vkCmdSetPatchControlPointsEXT)
    TEE(vkCmdSetPolygonModeEXT)
    TEE(vkCmdSetLogicOpEXT)
    TEE(vkCmdSetPrimitiveTopologyEXT)
    TEE(vkCmdSetStencilOpEXT)
    TEE(vkCmdSetStencilTestEnableEXT)
    TEE(vkCmdSetVertexInputEXT)
    TEE(vkCmdSetColorWriteMaskEXT)
    TEE(vkCmdSetColorBlendEnableEXT)
    TEE(vkCmdSetColorBlendEquationEXT)
    TEE(vkCmdSetColorWriteEnableEXT)
    TEE(vkCmdSetDepthBias2EXT)
#ifdef VK_EXT_primitive_restart_index
    TEE(vkCmdSetPrimitiveRestartIndexEXT)
#endif
    TEE(vkCmdSetAlphaToCoverageEnableEXT)
    TEE(vkCmdSetAlphaToOneEnableEXT)
    TEE(vkCmdSetConservativeRasterizationModeEXT)
    TEE(vkCmdSetLineRasterizationModeEXT)
    TEE(vkCmdSetLineStippleEnableEXT)
    TEE(vkCmdSetDepthClampRangeEXT)
    TEE(vkCmdSetProvokingVertexModeEXT)
    TEE(vkCmdDrawIndirectByteCountEXT)
#undef TEE
}

Storage* Context::Impl::EyeTwinOf(Storage& s) {
    if (s.eye_owner != nullptr || (s.scale_owner != nullptr && !VrScaledStereo()) || s.sparse) {
        return nullptr;
    }
    if (!s.eye) {
        s.eye = std::make_shared<Storage>();
        s.eye->eye_owner = &s;
        s.eye_valid = false;
    }
    Storage& twin = *s.eye;
    if (!twin.image) {
        // Created like the owner's image is now (its usage and view formats may have grown).
        twin.host = s.host;
        twin.desc = s.desc;
        twin.layout = s.layout;
        twin.type = s.type;
        twin.extent = s.extent;
        twin.samples = s.samples;
        twin.aspect = s.aspect;
        twin.levels = s.levels;
        twin.layers = s.layers;
        twin.create_flags = s.create_flags;
        twin.usage = s.usage;
        twin.view_formats = s.view_formats;
        twin.view_format_count = s.view_format_count;
        twin.vram_bytes = s.vram_bytes;
        // Nothing to upload, nothing to check against memory, never part of an overlap.
        twin.contents_valid = true;
        twin.origin = StorageOrigin::Gpu;
        twin.current_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    }
    return &twin;
}

std::shared_ptr<Texture> Context::Impl::EyeTextureOf(Texture& texture) {
    if (!texture.storage || !texture.storage->eye) {
        return nullptr;
    }
    if (texture.eye && texture.eye->storage == texture.storage->eye) {
        return texture.eye;
    }
    auto twin = std::make_shared<Texture>();
    twin->serial = next_alias_serial--;
    twin->desc = texture.desc;
    twin->host = texture.host;
    twin->storage = texture.storage->eye;
    texture.eye = twin;
    return twin;
}

VkCommandBuffer Context::Impl::AcquireEyeCommandBuffer() {
    {
        std::scoped_lock lock{free_commands_mutex};
        if (!vr.free_eye_cmds.empty()) {
            const VkCommandBuffer buffer = vr.free_eye_cmds.back();
            vr.free_eye_cmds.pop_back();
            return buffer;
        }
    }
    // (The encoder thread may be recording into buffers of this pool.)
    CommandStream::Drain();
    vr.eye_cmd_allocations.push_back(command_pool.Allocate(1, VK_COMMAND_BUFFER_LEVEL_SECONDARY));
    return vr.eye_cmd_allocations.back()[0];
}

namespace {
bool FakeHeadset() {
    static const bool fake = Common::Switch::Get("EDEN_VR_FAKE_HEADSET") != nullptr;
    return fake;
}
} // namespace

bool Context::Impl::VrHeadsetWanted() const {
    return vr_presenter.load(std::memory_order_relaxed) != nullptr || FakeHeadset();
}

bool Context::Impl::VrAcquireHeadset(bool pair, VkExtent2D source_extent) {
    if (FakeHeadset()) {
        // A Quest 2's eye image.
        constexpr VkExtent2D extent{2080, 2096};
        for (vk::Image& image : vr.fake_headset) {
            if (!image) {
                image = allocator->CreateImage({
                    .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                    .pNext = nullptr,
                    .flags = 0,
                    .imageType = VK_IMAGE_TYPE_2D,
                    .format = VK_FORMAT_R8G8B8A8_UNORM,
                    .extent = {extent.width, extent.height, 1},
                    .mipLevels = 1,
                    .arrayLayers = 1,
                    .samples = VK_SAMPLE_COUNT_1_BIT,
                    .tiling = VK_IMAGE_TILING_OPTIMAL,
                    .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                             VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                    .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                    .queueFamilyIndexCount = 0,
                    .pQueueFamilyIndices = nullptr,
                    .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                });
            }
        }
        // (The picture keeps its shape inside the image, as in VrPresenter::EnsureStarted.)
        const float aspect = static_cast<float>(source_extent.width) /
                             static_cast<float>((std::max)(source_extent.height, 1u));
        VkExtent2D content = extent;
        if (static_cast<float>(extent.width) / static_cast<float>(extent.height) > aspect) {
            content.width = static_cast<u32>(static_cast<float>(extent.height) * aspect);
        } else {
            content.height = static_cast<u32>(static_cast<float>(extent.width) / aspect);
        }
        vr.headset = {.acquired = true,
                      .pair = pair,
                      .image = {*vr.fake_headset[0], *vr.fake_headset[1]},
                      .extent = extent,
                      .content = {{static_cast<s32>((extent.width - content.width) / 2),
                                   static_cast<s32>((extent.height - content.height) / 2)},
                                  content}};
        vr.fake_headset_pair = pair;
        return true;
    }
    VrPresenter* const presenter = vr_presenter.load(std::memory_order_acquire);
    if (presenter == nullptr || vr_scheduler == nullptr || vr.headset.acquired) {
        return false;
    }
    if (!presenter->EnsureStartedExternal(device, *vr_scheduler, submit_mutex, source_extent)) {
        return false;
    }
    VrPresenter::ExternalImages images;
    if (!presenter->AcquireExternal(pair, images)) {
        return false;
    }
    vr.headset = {.acquired = true,
                  .pair = pair,
                  .image = images.image,
                  .extent = images.extent,
                  .content = images.content};
    return true;
}

void Context::Impl::VrReleaseHeadset(bool submitted, VkSemaphore semaphore, u64 value) {
    if (!std::exchange(vr.headset.acquired, false)) {
        return;
    }
    if (VrPresenter* const presenter = vr_presenter.load(std::memory_order_acquire)) {
        // (The cameras of the frame presented: VrBeginFrame reads the next frame's after this.)
        // (And when the GPU will have finished the commands that wrote the images.)
        presenter->ReleaseExternal(vr.headset.pair, submitted, vr.poses, vr.frustum,
                                   {semaphore, value});
    }
    if (submitted && vr.headset.pair) {
        VideoCommon::VR::nvn_stereo.pairs.fetch_add(1, std::memory_order_relaxed);
    }
}

void Context::Impl::VrBeginFrame() {
    namespace VR = VideoCommon::VR;
    auto& control = VR::geometry_probe;
    const VR::GeometryProbeSettings settings = control.Snapshot();
    VR::CameraOffset base = settings.mount;
    std::array<VR::EyeFrustum, 2> headset{};
    {
        std::scoped_lock sample{VR::headset_sample_mutex};
        headset = control.HeadsetFrustums();
        vr.poses = control.HeadsetPoses();
        VR::camera_override.ActiveOffset(base);
    }
    const bool was_active = vr.active;
    const bool live =
        settings.enabled && settings.continuous && VR::LiveFrustumsReady(settings, headset);
    const bool behind = vr.look.Seen() == VR::LookAround::Camera::Behind;
    const bool chase = std::exchange(vr.chase_seen, false) || behind;
    const bool other = std::exchange(vr.other_seen, false) && !behind;
    {
        auto& s = VR::nvn_stereo;
        const VrState::FrameMark now{s.eye_passes.load(std::memory_order_relaxed),
                                     s.mono_passes.load(std::memory_order_relaxed),
                                     s.camera_copies.load(std::memory_order_relaxed),
                                     s.eye_copies.load(std::memory_order_relaxed),
                                     s.eye_dispatches.load(std::memory_order_relaxed)};
        const VrState::FrameMark frame{now.eye_passes - vr.mark.eye_passes,
                                       now.mono_passes - vr.mark.mono_passes,
                                       now.camera_copies - vr.mark.camera_copies,
                                       now.eye_copies - vr.mark.eye_copies,
                                       now.eye_dispatches - vr.mark.eye_dispatches};
        if (live && was_active && !chase && !other &&
            s.blank_trace.load(std::memory_order_relaxed) > 0) [[unlikely]] {
            s.blank_trace.fetch_sub(1, std::memory_order_relaxed);
            const VrState::FrameMark& b = vr.frame_before;
            LOG_INFO(Render_Vulkan,
                     "[nvn] vr: frame without a main camera while stereo is on, present {}: eye "
                     "passes {} mono passes {} camera copies {} eye copies {} eye dispatches {}, "
                     "presented image {:#x} as a {}; the frame before: {} {} {} {} {}, image "
                     "{:#x} as a {}",
                     presents_recorded, frame.eye_passes, frame.mono_passes, frame.camera_copies,
                     frame.eye_copies, frame.eye_dispatches, vr.presented_image,
                     vr.presented_pair ? "pair" : "flat picture", b.eye_passes, b.mono_passes,
                     b.camera_copies, b.eye_copies, b.eye_dispatches, vr.presented_before,
                     vr.presented_pair_before ? "pair" : "flat picture");
        }
        vr.mark = now;
        vr.frame_before = frame;
        vr.presented_before = std::exchange(vr.presented_image, 0);
        vr.presented_pair_before = std::exchange(vr.presented_pair, false);
    }
    if (live) {
        auto& counters = VR::nvn_stereo;
        if (chase) {
            counters.chase_presents.fetch_add(1, std::memory_order_relaxed);
        } else if (other) {
            counters.other_presents.fetch_add(1, std::memory_order_relaxed);
        } else {
            counters.blank_presents.fetch_add(1, std::memory_order_relaxed);
            if (was_active) {
                counters.race_blank_presents.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
    const bool race = vr.race_camera.Update(live, chase, other) ||
                      !VR::nvn_stereo.race_only.load(std::memory_order_relaxed);
    vr.active = live && race;
    vr.watch = live && !race;
    VR::nvn_stereo.race.store(vr.active ? 1 : 0, std::memory_order_relaxed);
    if (vr.active != was_active) {
        LOG_INFO(Render_Vulkan, "[nvn] vr: stereo rendering {} at present {}",
                 vr.active ? "on" : "off", presents_recorded);
    }
    VR::look_around.hold.store(
        vr.look.BeginFrame(vr.active, VR::look_around.enabled.load(std::memory_order_relaxed),
                           base, VR::look_around.on_degrees.load(std::memory_order_relaxed),
                           VR::look_around.off_degrees.load(std::memory_order_relaxed)),
        std::memory_order_relaxed);
    VR::look_behind_camera.store(vr.look.Behind(), std::memory_order_relaxed);
    vr.trace = false;
    vr.eye_pass_index = 0;
    vr.scene_camera_draws = 0;
    vr.scene_viewport = {};
    if (!vr.active) {
        vr.seats = 0;
        vr.heading.Reset();
        return;
    }
    vr.heading.Step();
    vr.base = base;
    vr.separation = settings.separation;
    if (VR::nvn_stereo.trace.load(std::memory_order_relaxed) > 0) {
        VR::nvn_stereo.trace.fetch_sub(1, std::memory_order_relaxed);
        vr.trace = true;
        vr.trace_cameras = 0;
        vr.trace_unsnap_logs = 0;
        LOG_INFO(Render_Vulkan, "[nvn] vr trace: frame begins (camera copies by bank: 3={} 4={} "
                                "8={} 9={}; lookups {} by snapshot {} by content {} new {}; "
                                "slow in traced frames: unsnapshotted {} no snapshot {} inline {} "
                                "first {})",
                 vr.bank_matches[3], vr.bank_matches[4], vr.bank_matches[8], vr.bank_matches[9],
                 vr.camera_stats[0], vr.camera_stats[1], vr.camera_stats[2], vr.camera_stats[3],
                 vr.camera_stats[4], vr.camera_stats[5], vr.camera_stats[6], vr.camera_stats[7]);
    }
    {
        std::scoped_lock lock{VR::nvn_stereo.refs_mutex};
        for (size_t i = 0; i < VR::nvn_stereo.refs.size(); ++i) {
            const VR::CameraReference& reference = VR::camera_override.references[i];
            const VR::Matrix& p = reference.projection;
            VR::nvn_stereo.refs[i] = reference.valid
                ? std::array<float, 6>{p[0], p[5], p[2], p[6], p[10], p[11]}
                : std::array<float, 6>{};
        }
    }
    const bool own = headset[0].valid && headset[1].valid;
    vr.frustum[0] = own ? headset[0] : settings.fov;
    // Headset lenses are mirror images; the bench gives the right eye the mirrored frustum.
    vr.frustum[1] = own ? headset[1] : VR::MirrorFrustum(settings.fov);
    // The real distance between the eyes, for the panel; 64 mm without a headset.
    float eye_distance = 0;
    for (size_t i = 0; i < 3; ++i) {
        const float d = vr.poses[1].position[i] - vr.poses[0].position[i];
        eye_distance += d * d;
    }
    eye_distance = eye_distance >= .03f * .03f && eye_distance <= .1f * .1f
                       ? std::sqrt(eye_distance) : .064f;
    for (size_t eye = 0; eye < 2; ++eye) {
        VR::ProbeEyeContext& context = vr.eye[eye];
        context.frustum = vr.frustum[eye];
        context.retarget_lens = settings.retarget_lens;
        context.retarget_sky = settings.retarget_sky;
        context.canonical = eye == 0;
        // The 2D interface and the menus' preview models go onto the head-locked panel, as on the
        // emulated GPU. There the interface's shaders were named by hash; here its camera is
        // known by its contents alone (TransformUiCamera accepts nothing else), in the form that
        // also takes the glyph shader's folded 2D model.
        context.ui_camera = settings.retarget_ui;
        context.ui_combined = true;
        context.panel_camera = settings.retarget_ui;
        context.ui_eye_x = (eye == 0 ? -0.5f : 0.5f) * eye_distance;
    }
    VrPlaceEyes();
    control.live_frames.fetch_add(1, std::memory_order_relaxed);
}

void Context::Impl::VrPlaceEyes() {
    namespace VR = VideoCommon::VR;
    const VR::CameraOffset offset = vr.look.Offset(vr.heading.Apply(vr.base));
    vr.eye[0].offset = VR::OffsetEye(offset, -0.5f * vr.separation);
    vr.eye[1].offset = VR::OffsetEye(offset, 0.5f * vr.separation);
}

void Context::Impl::VrObserveCamera(const VideoCommon::VR::Matrix& view,
                                    const VideoCommon::VR::Matrix& projection) {
    namespace VR = VideoCommon::VR;
    const auto before = vr.look.Seen();
    const bool switched = vr.look.Observe(view, projection);
    if (vr.look.Seen() == before || vr.look.Seen() == VR::LookAround::Camera::Other) {
        return;
    }
    VR::CameraOffset still = vr.base;
    still.has_head = false;
    const VR::Matrix seat = VR::Multiply(VR::RigidInverse(view),
                                         VR::LocalTransform(vr.look.Offset(still)));
    if (switched) {
        if (vr.look.KeepWorld() && vr.seats != 0) {
            vr.heading.Carry(vr.seat[0], seat);
        } else {
            vr.heading.Reset();
        }
        VrPlaceEyes();
        VR::look_behind_camera.store(vr.look.Behind(), std::memory_order_relaxed);
        VR::look_around.switches.fetch_add(1, std::memory_order_relaxed);
    }
    if (switched && vr.seats >= 2) {
        VR::Matrix expected = vr.seat[0];
        for (const size_t i : {3U, 7U, 11U}) {
            expected[i] += vr.seat[0][i] - vr.seat[1][i];
        }
        const VR::Matrix jump = VR::Multiply(VR::RigidInverse(expected), seat);
        const VR::Matrix left =
            VR::Multiply(VR::RigidInverse(expected), VR::Multiply(seat, vr.heading.Rotation()));
        constexpr float degrees = 57.295779513f;
        LOG_INFO(Render_Vulkan,
                 "[nvn] vr: the game's camera now looks {} at present {}{}; the seat moved right "
                 "{:.3f} up {:.3f} back {:.3f}, turned {:.2f}, tilted {:.2f} degrees ({:.2f}, "
                 "{:.2f} left)",
                 vr.look.Behind() ? "behind" : "ahead", presents_recorded,
                 vr.look.KeepWorld() ? "" : " (the player's button)", jump[3], jump[7], jump[11],
                 std::atan2(-jump[2], jump[10]) * degrees,
                 std::asin(std::clamp(-jump[6], -1.0f, 1.0f)) * degrees,
                 std::atan2(-left[2], left[10]) * degrees,
                 std::asin(std::clamp(-left[6], -1.0f, 1.0f)) * degrees);
    }
    vr.seat[1] = vr.seat[0];
    vr.seat[0] = VR::Multiply(seat, vr.heading.Rotation());
    vr.seats = (std::min)(vr.seats + 1, 2U);
}

} // namespace Vulkan::Nvn
