// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstring>
#include <iostream>
#include <vector>
#include <openxr/openxr.h>

// Queries the active runtime; no registry changes, session, swapchains or headset presentation.
int main() {
    XrInstance instance = XR_NULL_HANDLE;
    const auto error = [&](const char* operation, XrResult result) {
        char name[XR_MAX_RESULT_STRING_SIZE]{};
        if (instance != XR_NULL_HANDLE) {
            xrResultToString(instance, result, name);
        }
        std::cerr << operation << ": " << result << " " << name << '\n';
    };
    uint32_t count = 0;
    XrResult result = xrEnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr);
    if (XR_FAILED(result)) {
        error("xrEnumerateInstanceExtensionProperties", result);
        return 1;
    }
    std::vector<XrExtensionProperties> extensions(count, {XR_TYPE_EXTENSION_PROPERTIES});
    result = xrEnumerateInstanceExtensionProperties(nullptr, count, &count, extensions.data());
    if (XR_FAILED(result)) {
        error("xrEnumerateInstanceExtensionProperties", result);
        return 1;
    }
    bool vulkan2 = false;
    for (const auto& extension : extensions) {
        if (std::strcmp(extension.extensionName, "XR_KHR_vulkan_enable2") == 0) {
            vulkan2 = true;
        }
    }
    const char* vulkan_extension = "XR_KHR_vulkan_enable2";
    XrInstanceCreateInfo create{XR_TYPE_INSTANCE_CREATE_INFO};
    std::strcpy(create.applicationInfo.applicationName, "Eglantine VR runtime probe");
    create.applicationInfo.applicationVersion = 1;
    create.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    create.enabledExtensionCount = vulkan2 ? 1 : 0;
    create.enabledExtensionNames = vulkan2 ? &vulkan_extension : nullptr;
    result = xrCreateInstance(&create, &instance);
    if (XR_FAILED(result)) {
        error("xrCreateInstance", result);
        return 1;
    }
    struct Cleanup {
        XrInstance instance;
        ~Cleanup() { xrDestroyInstance(instance); }
    } cleanup{instance};
    XrInstanceProperties runtime{XR_TYPE_INSTANCE_PROPERTIES};
    result = xrGetInstanceProperties(instance, &runtime);
    if (XR_FAILED(result)) {
        error("xrGetInstanceProperties", result);
        return 1;
    }
    std::cout << "Runtime: " << runtime.runtimeName << '\n'
              << "Vulkan enable2: " << (vulkan2 ? "supported" : "unavailable") << '\n';
    XrSystemGetInfo get_system{XR_TYPE_SYSTEM_GET_INFO};
    get_system.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XrSystemId system = XR_NULL_SYSTEM_ID;
    result = xrGetSystem(instance, &get_system, &system);
    if (XR_FAILED(result)) {
        error("xrGetSystem", result);
        std::cout << "No usable HMD system returned. This does not establish headset connectivity.\n";
        return 2;
    }
    XrSystemProperties properties{XR_TYPE_SYSTEM_PROPERTIES};
    result = xrGetSystemProperties(instance, system, &properties);
    if (XR_FAILED(result)) {
        error("xrGetSystemProperties", result);
        return 1;
    }
    std::cout << "System: " << properties.systemName << '\n'
              << "Orientation tracking: " << properties.trackingProperties.orientationTracking << '\n'
              << "Position tracking: " << properties.trackingProperties.positionTracking << '\n';
    count = 0;
    result = xrEnumerateViewConfigurationViews(instance, system,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &count, nullptr);
    if (XR_FAILED(result)) {
        error("xrEnumerateViewConfigurationViews", result);
        return 1;
    }
    std::vector<XrViewConfigurationView> views(count, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    result = xrEnumerateViewConfigurationViews(instance, system,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, count, &count, views.data());
    if (XR_FAILED(result)) {
        error("xrEnumerateViewConfigurationViews", result);
        return 1;
    }
    for (size_t eye = 0; eye < views.size(); ++eye) {
        std::cout << "Eye " << eye << ": " << views[eye].recommendedImageRectWidth << 'x'
                  << views[eye].recommendedImageRectHeight << '\n';
    }
    std::cout << "Probe only: no head pose or stereo frame has been submitted.\n";
    return count == 2 && vulkan2 ? 0 : 3;
}
