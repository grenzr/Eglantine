// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <fmt/ranges.h>

#include "common/game_presets.h"
#include "common/driver_shader_cache.h"
#include "common/logging.h"
#include <ranges>
#include "common/scope_exit.h"
#include "common/settings.h"
#include "core/core_timing.h"
#include "core/frontend/graphics_context.h"
#include "core/hle/nvn/hle_running.h"
#include "video_core/capture.h"
#include "video_core/gpu.h"
#include "video_core/present.h"
#include "video_core/renderer_vulkan/present/util.h"
#ifdef HAS_RESHADE
#include "video_core/post_processing/fx_chain.h"
#endif
#include "video_core/renderer_vulkan/renderer_vulkan.h"
#include "video_core/renderer_vulkan/vk_gpu_pass_timer.h"
#include "video_core/renderer_vulkan/nvn/nvn_settings_notice.h"
#include "video_core/renderer_vulkan/vk_blit_screen.h"
#include "video_core/shader_log.h"
#include "video_core/renderer_vulkan/vk_rasterizer.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_state_tracker.h"
#include "video_core/renderer_vulkan/vk_stereo_present.h"
#include "video_core/renderer_vulkan/vk_swapchain.h"
#include "video_core/textures/decoders.h"
#include "video_core/vulkan_common/vulkan_address_log.h"
#include "video_core/vulkan_common/vulkan_debug_callback.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_instance.h"
#include "video_core/vulkan_common/vulkan_library.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_surface.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"
#include "video_core/vr_presentation.h"
#ifdef EGLANTINE_STREAMLINE
#include "video_core/vulkan_common/streamline.h"
#endif
#ifdef __ANDROID__
#include <jni.h>
#endif
namespace Vulkan {
namespace {

constexpr VkExtent2D CaptureImageSize{
    .width = VideoCore::Capture::LinearWidth,
    .height = VideoCore::Capture::LinearHeight,
};

#ifdef HAS_LSFG
[[nodiscard]] VkExtent2D GuestExtent(std::span<const Tegra::FramebufferConfig> framebuffers) {
    if (framebuffers.empty()) {
        return VkExtent2D{};
    }

    const auto& framebuffer = framebuffers.front();
    if (framebuffer.crop_rect.IsEmpty()) {
        return VkExtent2D{.width = framebuffer.width, .height = framebuffer.height};
    }
    return VkExtent2D{
        .width = static_cast<u32>(framebuffer.crop_rect.GetWidth()),
        .height = static_cast<u32>(framebuffer.crop_rect.GetHeight()),
    };
}
#endif

constexpr VkExtent3D CaptureImageExtent{
    .width = VideoCore::Capture::LinearWidth,
    .height = VideoCore::Capture::LinearHeight,
    .depth = VideoCore::Capture::LinearDepth,
};

constexpr VkFormat CaptureFormat = VK_FORMAT_A8B8G8R8_UNORM_PACK32;

std::string GetReadableVersion(u32 version) {
    return fmt::format("{}.{}.{}", VK_VERSION_MAJOR(version), VK_VERSION_MINOR(version),
                       VK_VERSION_PATCH(version));
}

std::string GetDriverVersion(const Device& device) {
    const u32 version = device.GetDriverVersion();

    if (device.GetDriverID() == VK_DRIVER_ID_NVIDIA_PROPRIETARY) {
        const u32 major = (version >> 22) & 0x3ff;
        const u32 minor = (version >> 14) & 0x0ff;
        const u32 secondary = (version >> 6) & 0x0ff;
        const u32 tertiary = version & 0x003f;
        return fmt::format("{}.{}.{}.{}", major, minor, secondary, tertiary);
    }
    if (device.GetDriverID() == VK_DRIVER_ID_INTEL_PROPRIETARY_WINDOWS) {
        const u32 major = version >> 14;
        const u32 minor = version & 0x3fff;
        return fmt::format("{}.{}", major, minor);
    }
    return GetReadableVersion(version);
}

std::string BuildCommaSeparatedExtensions(
    const std::set<std::string, std::less<>>& available_extensions) {
    return fmt::format("{}", fmt::join(available_extensions, ","));
}

}

namespace {

bool PresentsToWindow() {
    return Settings::values.renderer_backend.GetValue() != Settings::RendererBackend::Null;
}

}

Device CreateDevice(const vk::Instance& instance, const vk::InstanceDispatch& dld, VkSurfaceKHR surface) {
    const std::vector<VkPhysicalDevice> devices = instance.EnumeratePhysicalDevices();
    const u32 device_index = Settings::values.vulkan_device.GetValue();

    VkPhysicalDevice chosen = VK_NULL_HANDLE;
    if (VrRuntime::Instance().PickPhysicalDevice(*instance, chosen)) {
        LOG_INFO(Render_Vulkan, "VR: using the OpenXR runtime's Vulkan device");
    } else {
        if (device_index >= u32(devices.size())) {
            LOG_ERROR(Render_Vulkan, "Invalid device index {}!", device_index);
            throw vk::Exception(VK_ERROR_INITIALIZATION_FAILED);
        }
        chosen = devices[device_index];
    }
    const vk::PhysicalDevice physical_device(chosen, dld);
    return Device(*instance, physical_device, surface, dld);
}

RendererVulkan::RendererVulkan(Core::Frontend::EmuWindow& emu_window,
                               Tegra::MaxwellDeviceMemoryManager& device_memory_,
                               Tegra::GPU& gpu_,
                               std::unique_ptr<Core::Frontend::GraphicsContext> context_,
                               VideoCommon::ShaderWarm::LibraryProgramSource library_programs)
try
    : RendererBase(emu_window, std::move(context_))
    , device_memory(device_memory_)
    , gpu(gpu_)
    , library(OpenLibrary(context.get()))
    , dld()
#ifdef EGLANTINE_STREAMLINE
    , streamline_started(Streamline::Start())
#endif
    , instance(CreateInstance(*library,
                            dld,
                            VK_API_VERSION_1_1,
                            PresentsToWindow() ? render_window.GetWindowInfo().type
                                               : Core::Frontend::WindowSystemType::Headless,
                            Settings::values.renderer_debug.GetValue(),
                            /*allow_xr_runtime=*/true))
    , debug_messenger(Settings::values.renderer_debug ? CreateDebugUtilsCallback(instance)
                                                    : vk::DebugUtilsMessenger{})
    , address_messenger(AddressLog::CreateMessenger(instance))
    , surface(PresentsToWindow() ? CreateSurface(instance, render_window.GetWindowInfo())
                                 : vk::SurfaceKHR{})
    , device(CreateDevice(instance, dld, *surface))
    , memory_allocator(device)
    , state_tracker()
    , scheduler(device, state_tracker)
    , swapchain(*surface, device, scheduler, render_window.GetFramebufferLayout())
    , present_manager(instance,
                      render_window,
                      device,
                      memory_allocator,
                      scheduler,
                      swapchain,
                      surface)
    , blit_swapchain(device_memory,
                   device,
                   memory_allocator,
                   present_manager,
                   scheduler,
                   PresentFiltersForDisplay)
    , blit_capture(device_memory,
                   device,
                   memory_allocator,
                   present_manager,
                   scheduler,
                   PresentFiltersForDisplay)
    , blit_applet(device_memory,
                  device,
                  memory_allocator,
                  present_manager,
                  scheduler,
                  PresentFiltersForAppletCapture)
    , rasterizer(render_window, gpu, device_memory, device, memory_allocator, state_tracker, scheduler)
#ifdef HAS_LSFG
    , frame_gen(memory_allocator, scheduler)
#endif
{

    if (Settings::values.renderer_force_max_clock.GetValue() && device.ShouldBoostClocks()) {
        turbo_mode.emplace(instance, dld);
        scheduler.RegisterOnSubmit([this] { turbo_mode->QueueSubmitted(); });
    }

#ifdef HAS_RESHADE
    VideoCore::FxChain::Instance().LoadFromSettings();
#endif

    if (const Settings::NvnHleChoice choice = Settings::ResolveNvnHle(); choice.hle) {
        const bool device_ok = device.IsBufferDeviceAddressSupported() && device.IsShaderInt64Supported();
        if (!device_ok) {
            LOG_WARNING(Render_Vulkan,
                        "[nvn] graphics path: emulated GPU (the Vulkan device lacks buffer device "
                        "addresses or 64-bit shader integers, which the HLE needs)");
        } else {
            try {
                if (Settings::CurrentProgramIsSwitch2() && Core::NvnHle::HleRenderEntryReady()) {
                    Settings::TranslateNx2ResolutionInfo(Settings::values.nx2_render_target.GetValue(),
                                                         Settings::IsDockedMode(),
                                                         Settings::values.resolution_info);
                }
                nvn_context.emplace(
                    device, scheduler, present_manager, render_window, gpu.ShaderNotify(),
                    gpu.LoadProgress(),
                    turbo_mode ? std::function<void()>{[this] { turbo_mode->QueueSubmitted(); }}
                               : std::function<void()>{},
                    std::move(library_programs));
                nvn_context->SetScreenshotRequests(renderer_settings);
                if (VrPresenter::Requested()) {
                    // The replay presents to the headset itself; Composite leaves it alone.
                    vr_presenter.SetAllocator(&memory_allocator);
                    nvn_context->SetVrPresenter(&vr_presenter, scheduler);
                }
                LOG_INFO(Render_Vulkan, "[nvn] Vulkan replay context created");
                VideoCommon::ShaderLog::Start();
                Settings::SetAstcRecompressionOverride(Settings::AstcRecompression::Uncompressed);
                if (const auto gaps = Nvn::SettingsNotApplied(Nvn::CurrentPresentSettings());
                    !gaps.empty()) {
                    LOG_WARNING(Render_Vulkan,
                                "[nvn] settings the HLE graphics path does not apply: {} (set "
                                "Graphics path to Emulated GPU to use them)",
                                fmt::join(gaps, "; "));
                }
                if (Settings::GetCurrentProgramID() == Settings::MarioKartWorldProgramId &&
                    !present_manager.UsesPresentThread()) {
                    present_manager.EnablePresentThread();
                    LOG_INFO(Render_Vulkan,
                             "[nvn] Mario Kart World: using the Vulkan presentation worker");
                }
            } catch (const std::exception& exception) {
                nvn_context.reset();
                Settings::UpdateRescalingInfo();
                LOG_ERROR(Render_Vulkan,
                          "[nvn] graphics path: emulated GPU (the Vulkan replay context failed: {})",
                          exception.what());
            }
        }
    }

    Report();
} catch (const vk::Exception& exception) {
    LOG_ERROR(Render_Vulkan, "Vulkan initialization failed with error: {}", exception.what());
    throw std::runtime_error{fmt::format("Vulkan initialization error {}", exception.what())};
}

RendererVulkan::~RendererVulkan() {
    nvn_context.reset();
    VideoCommon::ShaderLog::Stop();
    scheduler.RegisterOnSubmit([] {});
    void(device.GetLogical().WaitIdle());
}

std::string RendererVulkan::GetDeviceDriverVersion() const {
    return GetDriverVersion(device);
}

void RendererVulkan::Composite(std::span<const Tegra::FramebufferConfig> framebuffers) {
    const auto gpu_time = scheduler.ScopedGpuTime(GpuTime::Present);
    SCOPE_EXIT {
        render_window.OnFrameDisplayed();
    };

    RenderAppletCaptureLayer(framebuffers);
    RenderScreenshot(framebuffers);

    if (!surface) {
        scheduler.Flush();
        gpu.RendererFrameEndNotify();
        rasterizer.TickFrame();
        return;
    }

    if (!render_window.IsShown()) {
        rasterizer.ServiceNx2DebugRequests();
        return;
    }

    SCOPE_EXIT {
        gpu.RendererFrameEndNotify();
        rasterizer.TickFrame();
    };
    auto& tuning = VideoCommon::VR::vr_tuning;
    const bool requested = VrPresenter::Requested() && !nvn_context;
    const bool mirror = tuning.mirror.load(std::memory_order_relaxed);
    const bool ready_pair = stereo_present.ready && stereo_present.continuous &&
        stereo_present.image[0] && stereo_present.image[1] &&
        stereo_present.fov[0].valid && stereo_present.fov[1].valid;
    bool accelerated_source{};
    if (requested && vr_presenter.Active() && !mirror && ready_pair && framebuffers.size() == 1) {
        const auto& source = framebuffers.front();
        // Display-source selection and frame-dump bookkeeping must still run without a mirror.
        accelerated_source = rasterizer.AccelerateDisplay(
            source, source.address + source.offset, source.stride).has_value();
    }
    const auto path = VideoCommon::VR::ChoosePresentationPath(
        requested, vr_presenter.Active(), mirror, ready_pair, framebuffers.size() == 1,
        accelerated_source);
    const auto& layout = render_window.GetFramebufferLayout();
    if (path == VideoCommon::VR::PresentationPath::DirectStereo) {
        VideoCommon::VR::camera_override.FinishFrame();
        vr_presenter.SetAllocator(&memory_allocator);
        if (vr_presenter.EnsureStarted(device, scheduler, swapchain.GetImageViewFormat(),
                                      VkExtent2D{layout.width, layout.height})) {
            vr_presenter.SubmitEye(VK_NULL_HANDLE, swapchain.GetImageViewFormat(), {});
        }
        scheduler.Flush();
        tuning.direct_frames.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    const bool offscreen = path == VideoCommon::VR::PresentationPath::OffscreenComposite;
    Frame* frame = offscreen ? &vr_frame : present_manager.GetRenderFrame();
    if (!offscreen) {
        frame->is_generated = false;
        frame->generation_index = 0;
        frame->generation_count = 0;
    }

    scheduler.RequestOutsideRenderPassOperationContext();
    blit_swapchain.DrawToFrame(device, rasterizer, frame, framebuffers, layout,
                               present_manager.SwapchainImageCount(),
                               swapchain.GetImageViewFormat());

#ifdef HAS_LSFG
    if (!offscreen) {
        void(frame_gen.WantedGenerations(present_manager.MaxExtraFrames()));

        frame_gen.Process(device, frame, present_manager.SwapchainImageFormat(),
                          GuestExtent(framebuffers));

        const size_t generated_frames = frame_gen.GeneratedFrameCount();
        for (size_t generation = 0; generation < generated_frames; ++generation) {
            Frame* generated = present_manager.TryGetRenderFrame();
            if (!generated) {
                break;
            }
            generated->is_generated = true;
            generated->generation_index = static_cast<u32>(generation);
            generated->generation_count = static_cast<u32>(generated_frames);
            blit_swapchain.PrepareFrame(device, generated, render_window.GetFramebufferLayout());
            frame_gen.GenerateInto(device, generated, generation);
            scheduler.Flush(*generated->render_ready);
            present_manager.Present(generated);
        }
    }
#endif

    VideoCommon::VR::camera_override.FinishFrame();
    vr_presenter.SetAllocator(&memory_allocator);
    if (requested &&
        vr_presenter.EnsureStarted(device, scheduler, swapchain.GetImageViewFormat(),
                                   VkExtent2D{frame->width, frame->height})) {
        // Composition above left the fallback image in the layout the presenter samples.
        vr_presenter.SubmitEye(*frame->image, swapchain.GetImageViewFormat(),
                               VkExtent2D{frame->width, frame->height});
    }

    if (offscreen) {
        scheduler.Flush();
        tuning.offscreen_frames.fetch_add(1, std::memory_order_relaxed);
    } else {
        scheduler.Flush(*frame->render_ready);
        present_manager.Present(frame);
        tuning.mirror_frames.fetch_add(1, std::memory_order_relaxed);
    }
#ifdef HAS_LSFG
    scheduler.DispatchWork();
#endif
}

void RendererVulkan::Report() const {
    using namespace Common::Literals;
    const std::string vendor_name{device.GetVendorName()};
    const std::string model_name{device.GetModelName()};
    const std::string driver_version = GetDriverVersion(device);
    const std::string driver_name = fmt::format("{} {}", vendor_name, driver_version);

    const std::string api_version = GetReadableVersion(device.ApiVersion());

    const std::string extensions = BuildCommaSeparatedExtensions(device.GetAvailableExtensions());

    const auto available_vram = static_cast<f64>(device.GetDeviceLocalMemory()) / f64{1_GiB};

    LOG_INFO(Render_Vulkan, "Driver: {}", driver_name);
    LOG_INFO(Render_Vulkan, "Device: {}", model_name);
    LOG_INFO(Render_Vulkan, "Vulkan: {}", api_version);
    LOG_INFO(Render_Vulkan, "Available VRAM: {:.2f} GiB", available_vram);
    LOG_INFO(Render_Vulkan, "{}", Common::DriverShaderCacheDescription());
}

vk::Buffer RendererVulkan::RenderToBuffer(std::span<const Tegra::FramebufferConfig> framebuffers,
                                          const Layout::FramebufferLayout& layout, VkFormat format,
                                          VkDeviceSize buffer_size) {
    auto frame = [&]() {
        Frame f{};
        f.image =
            CreateWrappedImage(memory_allocator, VkExtent2D{layout.width, layout.height}, format);
        f.image_view = CreateWrappedImageView(device, f.image, format);
        f.framebuffer = blit_capture.CreateFramebuffer(device, layout, *f.image_view, format);
        return f;
    }();

    auto dst_buffer = CreateWrappedBuffer(memory_allocator, buffer_size, MemoryUsage::Download);
    blit_capture.DrawToFrame(device, rasterizer, &frame, framebuffers, layout, 1, format);

    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([&](vk::CommandBuffer cmdbuf) {
        DownloadColorImage(cmdbuf, *frame.image, *dst_buffer,
                           VkExtent3D{layout.width, layout.height, 1});
    });

    scheduler.Finish();

    dst_buffer.Invalidate();
    return dst_buffer;
}

void RendererVulkan::RenderScreenshot(std::span<const Tegra::FramebufferConfig> framebuffers) {
    if (framebuffers.empty() || !renderer_settings.ClaimScreenshot()) {
        return;
    }

    const auto screenshot_layers = Tegra::FilterLayerStack(
        framebuffers, renderer_settings.screenshot_layer_stack, screenshot_layer_scratch);

    const auto& layout{renderer_settings.screenshot_framebuffer_layout};
    try {
        const auto dst_buffer = RenderToBuffer(screenshot_layers, layout,
                                               VK_FORMAT_B8G8R8A8_UNORM,
                                               layout.width * layout.height * 4);
        std::memcpy(renderer_settings.screenshot_bits, dst_buffer.Mapped().data(),
                    dst_buffer.Mapped().size());
    } catch (const std::exception& exception) {
        LOG_ERROR(Render_Vulkan, "Screenshot failed: {}", exception.what());
        renderer_settings.FailScreenshot(fmt::format("rendering the screenshot failed: {}",
                                                     exception.what()));
        return;
    }
    renderer_settings.screenshot_complete_callback(false);
    renderer_settings.FinishScreenshot();
}

std::vector<u8> RendererVulkan::GetAppletCaptureBuffer() {
    using namespace VideoCore::Capture;

    std::vector<u8> out(VideoCore::Capture::TiledSize);

    if (!applet_frame.image) {
        return out;
    }

    const auto dst_buffer =
        CreateWrappedBuffer(memory_allocator, VideoCore::Capture::TiledSize, MemoryUsage::Download);

    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([&](vk::CommandBuffer cmdbuf) {
        DownloadColorImage(cmdbuf, *applet_frame.image, *dst_buffer, CaptureImageExtent);
    });

    scheduler.Finish();

    dst_buffer.Invalidate();
    Tegra::Texture::SwizzleTexture(out, dst_buffer.Mapped(), BytesPerPixel, LinearWidth,
                                   LinearHeight, LinearDepth, BlockHeight, BlockDepth);

    return out;
}

void RendererVulkan::RenderAppletCaptureLayer(
    std::span<const Tegra::FramebufferConfig> framebuffers) {
    const auto capture_layers = Tegra::FilterLayerStack(
        framebuffers, Service::Nvnflinger::LayerStackId::LastFrame, applet_capture_layers);

    if (capture_layers.empty())
        return;

    if (!applet_frame.image) {
        applet_frame.image = CreateWrappedImage(memory_allocator, CaptureImageSize, CaptureFormat);
        applet_frame.image_view = CreateWrappedImageView(device, applet_frame.image, CaptureFormat);
        applet_frame.framebuffer = blit_applet.CreateFramebuffer(device,
            VideoCore::Capture::Layout, *applet_frame.image_view, CaptureFormat);
    }

    scheduler.RequestOutsideRenderPassOperationContext();
    blit_applet.DrawToFrame(device, rasterizer, &applet_frame, capture_layers, VideoCore::Capture::Layout, 1,
                            CaptureFormat);
}

}
