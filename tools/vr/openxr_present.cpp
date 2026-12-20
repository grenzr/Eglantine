// SPDX-License-Identifier: GPL-3.0-or-later
//
// End-to-end OpenXR + Vulkan presentation test for a Quest 2 over Link.
//
// This is a checkpoint, not the game renderer: it creates a real XR session on the runtime's
// Vulkan device, makes one swapchain per eye, and submits a projection layer whose two eye
// images differ so you can confirm the headset is actually receiving stereo frames.
// No Eglantine integration, no guest memory, no headset firmware interaction.

#define VK_USE_PLATFORM_WIN32_KHR 1
#define XR_USE_GRAPHICS_API_VULKAN 1
#include <vulkan/vulkan.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#include <windows.h>

namespace {

// The OpenXR C headers do not generate PFN typedefs for extension functions.
typedef XrResult(XRAPI_PTR* PFN_xr_req2)(XrInstance, XrSystemId, XrGraphicsRequirementsVulkan2KHR*);
typedef XrResult(XRAPI_PTR* PFN_xr_mkinst)(XrInstance, const XrVulkanInstanceCreateInfoKHR*, VkInstance*,
                                           VkResult*);
typedef XrResult(XRAPI_PTR* PFN_xr_getdev)(XrInstance, const XrVulkanGraphicsDeviceGetInfoKHR*,
                                           VkPhysicalDevice*);
typedef XrResult(XRAPI_PTR* PFN_xr_mkdev)(XrInstance, const XrVulkanDeviceCreateInfoKHR*, VkDevice*,
                                          VkResult*);

PFN_xr_req2 pfnRequirements{};
PFN_xr_mkinst pfnCreateInstance{};
PFN_xr_getdev pfnGetDevice{};
PFN_xr_mkdev pfnCreateDevice{};

// Windows has no Vulkan import library here, so bind the few entry points we use at runtime.
PFN_vkGetInstanceProcAddr pfnVkGetInstanceProcAddr{};
PFN_vkGetDeviceProcAddr pfnVkGetDeviceProcAddr{};

struct VkFns {
    PFN_vkCreateInstance CreateInstance{};
    PFN_vkDestroyInstance DestroyInstance{};
    PFN_vkGetPhysicalDeviceProperties GetPhysicalDeviceProperties{};
    PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties{};
    PFN_vkCreateDevice CreateDevice{};
    PFN_vkDestroyDevice DestroyDevice{};
    PFN_vkGetDeviceQueue GetDeviceQueue{};
    PFN_vkDeviceWaitIdle DeviceWaitIdle{};
    PFN_vkCreateCommandPool CreateCommandPool{};
    PFN_vkDestroyCommandPool DestroyCommandPool{};
    PFN_vkAllocateCommandBuffers AllocateCommandBuffers{};
    PFN_vkFreeCommandBuffers FreeCommandBuffers{};
    PFN_vkBeginCommandBuffer BeginCommandBuffer{};
    PFN_vkEndCommandBuffer EndCommandBuffer{};
    PFN_vkQueueSubmit QueueSubmit{};
    PFN_vkQueueWaitIdle QueueWaitIdle{};
    PFN_vkCmdPipelineBarrier CmdPipelineBarrier{};
    PFN_vkCmdBeginRenderPass CmdBeginRenderPass{};
    PFN_vkCmdEndRenderPass CmdEndRenderPass{};
    PFN_vkCmdClearAttachments CmdClearAttachments{};
    PFN_vkCreateRenderPass CreateRenderPass{};
    PFN_vkDestroyRenderPass DestroyRenderPass{};
    PFN_vkCreateImageView CreateImageView{};
    PFN_vkCreateFramebuffer CreateFramebuffer{};
    PFN_vkDestroyFramebuffer DestroyFramebuffer{};
} vk;

#define vkDestroyInstance vk.DestroyInstance
#define vkGetPhysicalDeviceProperties vk.GetPhysicalDeviceProperties
#define vkGetPhysicalDeviceQueueFamilyProperties vk.GetPhysicalDeviceQueueFamilyProperties
#define vkDestroyDevice vk.DestroyDevice
#define vkGetDeviceQueue vk.GetDeviceQueue
#define vkDeviceWaitIdle vk.DeviceWaitIdle
#define vkCreateCommandPool vk.CreateCommandPool
#define vkDestroyCommandPool vk.DestroyCommandPool
#define vkAllocateCommandBuffers vk.AllocateCommandBuffers
#define vkFreeCommandBuffers vk.FreeCommandBuffers
#define vkBeginCommandBuffer vk.BeginCommandBuffer
#define vkEndCommandBuffer vk.EndCommandBuffer
#define vkQueueSubmit vk.QueueSubmit
#define vkQueueWaitIdle vk.QueueWaitIdle
#define vkCmdPipelineBarrier vk.CmdPipelineBarrier
#define vkCmdBeginRenderPass vk.CmdBeginRenderPass
#define vkCmdEndRenderPass vk.CmdEndRenderPass
#define vkCmdClearAttachments vk.CmdClearAttachments
#define vkCreateRenderPass vk.CreateRenderPass
#define vkDestroyRenderPass vk.DestroyRenderPass
#define vkCreateImageView vk.CreateImageView
#define vkCreateFramebuffer vk.CreateFramebuffer
#define vkDestroyFramebuffer vk.DestroyFramebuffer

template <typename T>
T LoadVk(PFN_vkGetInstanceProcAddr get, VkInstance instance, const char* name) {
    return reinterpret_cast<T>(get(instance, name));
}
template <typename T>
T LoadVkDevice(PFN_vkGetDeviceProcAddr get, VkDevice device, const char* name) {
    return reinterpret_cast<T>(get(device, name));
}

void Fail(const char* what, long long code = 0) {
    std::fprintf(stderr, "FAILED: %s (%lld)\n", what, code);
    std::exit(1);
}
void CheckXr(XrResult r, const char* what) {
    if (XR_FAILED(r)) Fail(what, r);
}
void CheckVk(VkResult r, const char* what) {
    if (r != VK_SUCCESS) Fail(what, r);
}

struct EyeSwapchain {
    XrSwapchain handle{XR_NULL_HANDLE};
    int32_t width{};
    int32_t height{};
    std::vector<XrSwapchainImageVulkanKHR> images;
};

// Simple render pass that paints a per-eye base colour plus a centred band, so the two eyes are
// visibly different without needing a shader pipeline.
struct EyeTarget {
    VkRenderPass pass{VK_NULL_HANDLE};
    std::vector<VkFramebuffer> framebuffers;
};

struct Context {
    XrInstance instance{XR_NULL_HANDLE};
    XrSystemId system{XR_NULL_SYSTEM_ID};
    XrSession session{XR_NULL_HANDLE};
    XrSpace space{XR_NULL_HANDLE};
    VkInstance vk_instance{VK_NULL_HANDLE};
    VkPhysicalDevice phys{VK_NULL_HANDLE};
    VkDevice device{VK_NULL_HANDLE};
    VkQueue queue{VK_NULL_HANDLE};
    uint32_t queue_family{};
    VkCommandPool pool{VK_NULL_HANDLE};
    std::array<EyeSwapchain, 2> eyes{};
    std::array<EyeTarget, 2> targets{};
    std::vector<XrViewConfigurationView> view_config;
    int64_t colour_format{VK_FORMAT_R8G8B8A8_SRGB};
};

VkCommandBuffer BeginCommands(Context& c) {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = c.pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    CheckVk(vkAllocateCommandBuffers(c.device, &ai, &cb), "vkAllocateCommandBuffers");
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    CheckVk(vkBeginCommandBuffer(cb, &bi), "vkBeginCommandBuffer");
    return cb;
}

void EndCommands(Context& c, VkCommandBuffer cb) {
    CheckVk(vkEndCommandBuffer(cb), "vkEndCommandBuffer");
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    CheckVk(vkQueueSubmit(c.queue, 1, &si, VK_NULL_HANDLE), "vkQueueSubmit");
    CheckVk(vkQueueWaitIdle(c.queue), "vkQueueWaitIdle");
    vkFreeCommandBuffers(c.device, c.pool, 1, &cb);
}

void BuildTargets(Context& c) {
    for (size_t eye = 0; eye < 2; ++eye) {
        auto& sc = c.eyes[eye];
        auto& target = c.targets[eye];
        VkAttachmentDescription colour{};
        colour.format = static_cast<VkFormat>(c.colour_format);
        colour.samples = VK_SAMPLE_COUNT_1_BIT;
        colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        colour.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        colour.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        colour.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colour.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &ref;

        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rpci.attachmentCount = 1;
        rpci.pAttachments = &colour;
        rpci.subpassCount = 1;
        rpci.pSubpasses = &subpass;
        CheckVk(vkCreateRenderPass(c.device, &rpci, nullptr, &target.pass), "vkCreateRenderPass");

        target.framebuffers.resize(sc.images.size(), VK_NULL_HANDLE);
        for (size_t i = 0; i < sc.images.size(); ++i) {
            VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vci.image = sc.images[i].image;
            vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vci.format = static_cast<VkFormat>(c.colour_format);
            vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            VkImageView view = VK_NULL_HANDLE;
            CheckVk(vkCreateImageView(c.device, &vci, nullptr, &view), "vkCreateImageView");
            VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            fci.renderPass = target.pass;
            fci.attachmentCount = 1;
            fci.pAttachments = &view;
            fci.width = static_cast<uint32_t>(sc.width);
            fci.height = static_cast<uint32_t>(sc.height);
            fci.layers = 1;
            CheckVk(vkCreateFramebuffer(c.device, &fci, nullptr, &target.framebuffers[i]),
                    "vkCreateFramebuffer");
        }
    }
}

void RenderEye(Context& c, size_t eye, uint32_t image_index) {
    auto& sc = c.eyes[eye];
    auto& target = c.targets[eye];
    VkCommandBuffer cb = BeginCommands(c);

    VkImageMemoryBarrier to_colour{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    to_colour.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    to_colour.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    to_colour.srcAccessMask = 0;
    to_colour.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    to_colour.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_colour.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_colour.image = sc.images[image_index].image;
    to_colour.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &to_colour);

    // Left eye is warm, right eye is cool: a per-eye difference that is impossible to miss.
    VkClearValue clear{};
    clear.color = eye == 0 ? VkClearColorValue{{0.55f, 0.10f, 0.10f, 1.0f}}
                           : VkClearColorValue{{0.05f, 0.35f, 0.55f, 1.0f}};
    VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rbi.renderPass = target.pass;
    rbi.framebuffer = target.framebuffers[image_index];
    rbi.renderArea = {{0, 0}, {static_cast<uint32_t>(sc.width), static_cast<uint32_t>(sc.height)}};
    rbi.clearValueCount = 1;
    rbi.pClearValues = &clear;
    vkCmdBeginRenderPass(cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);

    // A centre band whose tint differs per eye, drawn with attachment clears.
    const float y0 = sc.height * 0.45f;
    const float y1 = sc.height * 0.55f;
    VkClearRect rect{{{0, static_cast<int32_t>(y0)},
                      {static_cast<uint32_t>(sc.width), static_cast<uint32_t>(y1 - y0)}}, 0, 1};
    VkClearAttachment att{};
    att.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    att.colorAttachment = 0;
    att.clearValue.color = eye == 0 ? VkClearColorValue{{1.0f, 0.85f, 0.2f, 1.0f}}
                                    : VkClearColorValue{{0.2f, 1.0f, 0.85f, 1.0f}};
    vkCmdClearAttachments(cb, 1, &att, 1, &rect);

    vkCmdEndRenderPass(cb);
    EndCommands(c, cb);
}

} // namespace

int main() {
    HMODULE vulkan_module = LoadLibraryA("vulkan-1.dll");
    if (vulkan_module == nullptr) Fail("LoadLibrary vulkan-1.dll");
    pfnVkGetInstanceProcAddr =
        reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(vulkan_module, "vkGetInstanceProcAddr"));
    if (pfnVkGetInstanceProcAddr == nullptr) Fail("GetProcAddress vkGetInstanceProcAddr");

    // ---- XR instance ----
    uint32_t extension_count = 0;
    CheckXr(xrEnumerateInstanceExtensionProperties(nullptr, 0, &extension_count, nullptr), "extensions");
    std::vector<XrExtensionProperties> extensions(extension_count, {XR_TYPE_EXTENSION_PROPERTIES});
    CheckXr(xrEnumerateInstanceExtensionProperties(nullptr, extension_count, &extension_count,
                                                  extensions.data()), "extensions");
    const char* enabled[] = {"XR_KHR_vulkan_enable2"};
    bool have_vulkan2 = false;
    for (const auto& extension : extensions) {
        if (std::strcmp(extension.extensionName, enabled[0]) == 0) {
            have_vulkan2 = true;
        }
    }
    if (!have_vulkan2) Fail("XR_KHR_vulkan_enable2 unavailable");

    Context c;
    XrInstanceCreateInfo ici{XR_TYPE_INSTANCE_CREATE_INFO};
    std::snprintf(ici.applicationInfo.applicationName, XR_MAX_APPLICATION_NAME_SIZE, "Eglantine VR present");
    ici.applicationInfo.applicationVersion = 1;
    ici.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    ici.enabledExtensionCount = 1;
    ici.enabledExtensionNames = enabled;
    CheckXr(xrCreateInstance(&ici, &c.instance), "xrCreateInstance");

    XrSystemGetInfo system_info{XR_TYPE_SYSTEM_GET_INFO};
    system_info.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    CheckXr(xrGetSystem(c.instance, &system_info, &c.system), "xrGetSystem");

    CheckXr(xrGetInstanceProcAddr(c.instance, "xrGetVulkanGraphicsRequirements2KHR",
                                  reinterpret_cast<PFN_xrVoidFunction*>(&pfnRequirements)), "pfn 1");
    CheckXr(xrGetInstanceProcAddr(c.instance, "xrCreateVulkanInstanceKHR",
                                  reinterpret_cast<PFN_xrVoidFunction*>(&pfnCreateInstance)), "pfn 2");
    CheckXr(xrGetInstanceProcAddr(c.instance, "xrGetVulkanGraphicsDevice2KHR",
                                  reinterpret_cast<PFN_xrVoidFunction*>(&pfnGetDevice)), "pfn 3");
    CheckXr(xrGetInstanceProcAddr(c.instance, "xrCreateVulkanDeviceKHR",
                                  reinterpret_cast<PFN_xrVoidFunction*>(&pfnCreateDevice)), "pfn 4");

    XrGraphicsRequirementsVulkan2KHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR};
    CheckXr(pfnRequirements(c.instance, c.system, &requirements), "graphics requirements");

    // ---- Vulkan through the runtime ----
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Eglantine VR present";
    app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo instance_ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instance_ci.pApplicationInfo = &app;
    XrVulkanInstanceCreateInfoKHR xr_instance_ci{XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR};
    xr_instance_ci.systemId = c.system;
    xr_instance_ci.pfnGetInstanceProcAddr = pfnVkGetInstanceProcAddr;
    xr_instance_ci.vulkanCreateInfo = &instance_ci;
    VkResult vk_result = VK_SUCCESS;
    CheckXr(pfnCreateInstance(c.instance, &xr_instance_ci, &c.vk_instance, &vk_result), "xrCreateVulkanInstance");
    CheckVk(vk_result, "vkCreateInstance");

    vk.GetPhysicalDeviceProperties = LoadVk<PFN_vkGetPhysicalDeviceProperties>(
        pfnVkGetInstanceProcAddr, c.vk_instance, "vkGetPhysicalDeviceProperties");
    vk.GetPhysicalDeviceQueueFamilyProperties = LoadVk<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
        pfnVkGetInstanceProcAddr, c.vk_instance, "vkGetPhysicalDeviceQueueFamilyProperties");
    pfnVkGetDeviceProcAddr = LoadVk<PFN_vkGetDeviceProcAddr>(
        pfnVkGetInstanceProcAddr, c.vk_instance, "vkGetDeviceProcAddr");
    if (pfnVkGetDeviceProcAddr == nullptr) Fail("vkGetDeviceProcAddr");

    XrVulkanGraphicsDeviceGetInfoKHR device_info{XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR};
    device_info.systemId = c.system;
    device_info.vulkanInstance = c.vk_instance;
    CheckXr(pfnGetDevice(c.instance, &device_info, &c.phys), "xrGetVulkanGraphicsDevice2");
    VkPhysicalDeviceProperties device_props{};
    vkGetPhysicalDeviceProperties(c.phys, &device_props);
    std::printf("Vulkan: %s\n", device_props.deviceName);

    uint32_t family_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(c.phys, &family_count, nullptr);
    std::vector<VkQueueFamilyProperties> families(family_count);
    vkGetPhysicalDeviceQueueFamilyProperties(c.phys, &family_count, families.data());
    c.queue_family = UINT32_MAX;
    for (uint32_t i = 0; i < family_count; ++i) {
        if (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            c.queue_family = i;
            break;
        }
    }
    if (c.queue_family == UINT32_MAX) Fail("no graphics queue family");

    float priority = 1.0f;
    VkDeviceQueueCreateInfo queue_ci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue_ci.queueFamilyIndex = c.queue_family;
    queue_ci.queueCount = 1;
    queue_ci.pQueuePriorities = &priority;
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    VkDeviceCreateInfo device_ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    device_ci.pNext = &features;
    device_ci.queueCreateInfoCount = 1;
    device_ci.pQueueCreateInfos = &queue_ci;
    XrVulkanDeviceCreateInfoKHR xr_device_ci{XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR};
    xr_device_ci.systemId = c.system;
    xr_device_ci.pfnGetInstanceProcAddr = pfnVkGetInstanceProcAddr;
    xr_device_ci.vulkanPhysicalDevice = c.phys;
    xr_device_ci.vulkanCreateInfo = &device_ci;
    CheckXr(pfnCreateDevice(c.instance, &xr_device_ci, &c.device, &vk_result), "xrCreateVulkanDevice");
    CheckVk(vk_result, "vkCreateDevice");
    vk.GetDeviceQueue = LoadVk<PFN_vkGetDeviceQueue>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkGetDeviceQueue");
    vk.DestroyDevice = LoadVk<PFN_vkDestroyDevice>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkDestroyDevice");
    vk.DeviceWaitIdle = LoadVk<PFN_vkDeviceWaitIdle>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkDeviceWaitIdle");
    vk.CreateCommandPool = LoadVk<PFN_vkCreateCommandPool>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkCreateCommandPool");
    vk.DestroyCommandPool = LoadVk<PFN_vkDestroyCommandPool>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkDestroyCommandPool");
    vk.AllocateCommandBuffers = LoadVk<PFN_vkAllocateCommandBuffers>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkAllocateCommandBuffers");
    vk.FreeCommandBuffers = LoadVk<PFN_vkFreeCommandBuffers>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkFreeCommandBuffers");
    vk.BeginCommandBuffer = LoadVk<PFN_vkBeginCommandBuffer>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkBeginCommandBuffer");
    vk.EndCommandBuffer = LoadVk<PFN_vkEndCommandBuffer>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkEndCommandBuffer");
    vk.QueueSubmit = LoadVk<PFN_vkQueueSubmit>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkQueueSubmit");
    vk.QueueWaitIdle = LoadVk<PFN_vkQueueWaitIdle>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkQueueWaitIdle");
    vk.CmdPipelineBarrier = LoadVk<PFN_vkCmdPipelineBarrier>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkCmdPipelineBarrier");
    vk.CmdBeginRenderPass = LoadVk<PFN_vkCmdBeginRenderPass>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkCmdBeginRenderPass");
    vk.CmdEndRenderPass = LoadVk<PFN_vkCmdEndRenderPass>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkCmdEndRenderPass");
    vk.CmdClearAttachments = LoadVk<PFN_vkCmdClearAttachments>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkCmdClearAttachments");
    vk.CreateRenderPass = LoadVk<PFN_vkCreateRenderPass>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkCreateRenderPass");
    vk.DestroyRenderPass = LoadVk<PFN_vkDestroyRenderPass>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkDestroyRenderPass");
    vk.CreateImageView = LoadVk<PFN_vkCreateImageView>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkCreateImageView");
    vk.CreateFramebuffer = LoadVk<PFN_vkCreateFramebuffer>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkCreateFramebuffer");
    vk.DestroyFramebuffer = LoadVk<PFN_vkDestroyFramebuffer>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkDestroyFramebuffer");
    vkDestroyInstance = LoadVk<PFN_vkDestroyInstance>(pfnVkGetInstanceProcAddr, c.vk_instance, "vkDestroyInstance");
    if (!vk.GetDeviceQueue || !vk.CmdPipelineBarrier || !vk.CreateRenderPass) Fail("device fn load");

    vkGetDeviceQueue(c.device, c.queue_family, 0, &c.queue);

    VkCommandPoolCreateInfo pool_ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool_ci.queueFamilyIndex = c.queue_family;
    CheckVk(vkCreateCommandPool(c.device, &pool_ci, nullptr, &c.pool), "vkCreateCommandPool");

    // ---- Session ----
    XrGraphicsBindingVulkan2KHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR};
    binding.instance = c.vk_instance;
    binding.physicalDevice = c.phys;
    binding.device = c.device;
    binding.queueFamilyIndex = c.queue_family;
    binding.queueIndex = 0;
    XrSessionCreateInfo session_ci{XR_TYPE_SESSION_CREATE_INFO};
    session_ci.next = &binding;
    session_ci.systemId = c.system;
    CheckXr(xrCreateSession(c.instance, &session_ci, &c.session), "xrCreateSession");

    XrReferenceSpaceCreateInfo space_ci{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    space_ci.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    space_ci.poseInReferenceSpace = {{0, 0, 0, 1}, {0, 0, 0}};
    CheckXr(xrCreateReferenceSpace(c.session, &space_ci, &c.space), "xrCreateReferenceSpace");

    uint32_t view_count = 0;
    CheckXr(xrEnumerateViewConfigurationViews(c.instance, c.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                              0, &view_count, nullptr), "view count");
    c.view_config.assign(view_count, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    CheckXr(xrEnumerateViewConfigurationViews(c.instance, c.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                              view_count, &view_count, c.view_config.data()), "views");
    if (view_count != 2) Fail("expected a stereo view configuration");

    for (size_t eye = 0; eye < 2; ++eye) {
        auto& sc = c.eyes[eye];
        sc.width = static_cast<int32_t>(c.view_config[eye].recommendedImageRectWidth);
        sc.height = static_cast<int32_t>(c.view_config[eye].recommendedImageRectHeight);
        XrSwapchainCreateInfo sci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        sci.format = c.colour_format;
        sci.sampleCount = 1;
        sci.width = sc.width;
        sci.height = sc.height;
        sci.faceCount = 1;
        sci.arraySize = 1;
        sci.mipCount = 1;
        CheckXr(xrCreateSwapchain(c.session, &sci, &sc.handle), "xrCreateSwapchain");
        uint32_t count = 0;
        CheckXr(xrEnumerateSwapchainImages(sc.handle, 0, &count, nullptr), "swapchain images");
        sc.images.assign(count, XrSwapchainImageVulkanKHR{XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
        CheckXr(xrEnumerateSwapchainImages(sc.handle, count, &count,
                                           reinterpret_cast<XrSwapchainImageBaseHeader*>(sc.images.data())),
                "swapchain images");
        std::printf("Eye %zu: %dx%d, %u images\n", eye, sc.width, sc.height, count);
    }
    BuildTargets(c);

    // ---- Frame loop ----
    int64_t display_time = 0;
    uint32_t rendered = 0;
    const uint32_t target_frames = 600; // roughly ten seconds at 60 Hz
    XrSessionState state = XR_SESSION_STATE_UNKNOWN;
    bool running = false;
    bool exit_requested = false;

    while (!exit_requested && rendered < target_frames) {
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        while (xrPollEvent(c.instance, &event) == XR_SUCCESS) {
            if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                const auto* changed = reinterpret_cast<const XrEventDataSessionStateChanged*>(&event);
                state = changed->state;
                if (state == XR_SESSION_STATE_READY) {
                    XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
                    begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    CheckXr(xrBeginSession(c.session, &begin), "xrBeginSession");
                    running = true;
                } else if (state == XR_SESSION_STATE_STOPPING) {
                    CheckXr(xrEndSession(c.session), "xrEndSession");
                    running = false;
                    exit_requested = true;
                } else if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) {
                    running = false;
                    exit_requested = true;
                }
            } else if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {
                exit_requested = true;
            }
            event = {XR_TYPE_EVENT_DATA_BUFFER};
        }
        if (!running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        XrFrameState frame{XR_TYPE_FRAME_STATE};
        CheckXr(xrWaitFrame(c.session, nullptr, &frame), "xrWaitFrame");
        CheckXr(xrBeginFrame(c.session, nullptr), "xrBeginFrame");
        display_time = frame.predictedDisplayTime;

        std::array<XrCompositionLayerProjectionView, 2> layer_views{};
        std::vector<XrCompositionLayerProjectionView> views(2);
        std::vector<XrView> xr_views(2, {XR_TYPE_VIEW});
        XrViewState view_state{XR_TYPE_VIEW_STATE};
        XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
        locate.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        locate.displayTime = display_time;
        locate.space = c.space;
        uint32_t located = 0;
        const XrResult locate_result = xrLocateViews(c.session, &locate, &view_state, 2, &located, xr_views.data());

        const bool compose = frame.shouldRender != XR_FALSE && locate_result == XR_SUCCESS &&
                             (view_state.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT) != 0;

        if (compose) {
            for (size_t eye = 0; eye < 2; ++eye) {
                uint32_t image_index = 0;
                XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
                CheckXr(xrAcquireSwapchainImage(c.eyes[eye].handle, &acquire, &image_index), "acquire");
                XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
                wait.timeout = XR_INFINITE_DURATION;
                CheckXr(xrWaitSwapchainImage(c.eyes[eye].handle, &wait), "wait");
                RenderEye(c, eye, image_index);
                XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
                CheckXr(xrReleaseSwapchainImage(c.eyes[eye].handle, &release), "release");

                views[eye].type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
                views[eye].pose = xr_views[eye].pose;
                views[eye].fov = xr_views[eye].fov;
                views[eye].subImage.swapchain = c.eyes[eye].handle;
                views[eye].subImage.imageRect = {{0, 0},
                    {c.eyes[eye].width, c.eyes[eye].height}};
                views[eye].subImage.imageArrayIndex = 0;
            }
            XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
            projection.space = c.space;
            projection.viewCount = 2;
            projection.views = views.data();
            const XrCompositionLayerBaseHeader* layers[] = {
                reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection)};
            XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
            end.displayTime = display_time;
            end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
            end.layerCount = 1;
            end.layers = layers;
            CheckXr(xrEndFrame(c.session, &end), "xrEndFrame");
            ++rendered;
        } else {
            XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
            end.displayTime = display_time;
            end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
            end.layerCount = 0;
            end.layers = nullptr;
            CheckXr(xrEndFrame(c.session, &end), "xrEndFrame (no render)");
        }
    }

    std::printf("Submitted %u stereo frames to the headset.\n", rendered);

    vkDeviceWaitIdle(c.device);
    for (auto& target : c.targets) {
        for (VkFramebuffer framebuffer : target.framebuffers) {
            vkDestroyFramebuffer(c.device, framebuffer, nullptr);
        }
        vkDestroyRenderPass(c.device, target.pass, nullptr);
    }
    for (auto& sc : c.eyes) {
        xrDestroySwapchain(sc.handle);
    }
    xrDestroySpace(c.space);
    xrDestroySession(c.session);
    vkDestroyCommandPool(c.device, c.pool, nullptr);
    vkDestroyDevice(c.device, nullptr);
    vkDestroyInstance(c.vk_instance, nullptr);
    xrDestroyInstance(c.instance);
    return 0;
}
