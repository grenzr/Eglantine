// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdlib>
#include <optional>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "common/dynamic_library.h"
#include "video_core/vulkan_common/vulkan_instance.h"
#include "video_core/vulkan_common/vulkan_library.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace {

struct Probe {
    explicit Probe(const Common::DynamicLibrary& library)
        : result{Vulkan::TryGetFirstPhysicalDevice(library, dld, instance, device)} {}

    Vulkan::vk::InstanceDispatch dld;
    Vulkan::vk::Instance instance;
    Vulkan::vk::PhysicalDevice device;
    VkResult result;
};

#ifdef __linux__
class ScopedDriverFiles {
public:
    explicit ScopedDriverFiles(const char* value) {
        if (const char* const current = std::getenv(Name)) {
            previous = current;
        }
        setenv(Name, value, 1);
    }

    ~ScopedDriverFiles() {
        if (previous) {
            setenv(Name, previous->c_str(), 1);
        } else {
            unsetenv(Name);
        }
    }

private:
    static constexpr const char* Name = "VK_DRIVER_FILES";
    std::optional<std::string> previous;
};
#endif

}

TEST_CASE("A missing Vulkan library is reported without throwing", "[vulkan_probe]") {
    const Probe probe{Common::DynamicLibrary{}};
    CHECK(probe.result == VK_ERROR_INITIALIZATION_FAILED);
    CHECK_FALSE(static_cast<bool>(probe.instance));
    CHECK(static_cast<VkPhysicalDevice>(probe.device) == VK_NULL_HANDLE);
}

#ifdef __linux__
TEST_CASE("A Vulkan loader without drivers is reported without throwing", "[vulkan_probe]") {
    const auto library = Vulkan::OpenLibrary();
    if (!library->IsOpen()) {
        SKIP("No Vulkan loader");
    }
    const ScopedDriverFiles no_drivers{"/nonexistent/driver.json"};
    const Probe probe{*library};
    CHECK(probe.result != VK_SUCCESS);
    CHECK(static_cast<VkPhysicalDevice>(probe.device) == VK_NULL_HANDLE);
}
#endif

TEST_CASE("The first Vulkan device can be queried", "[vulkan_probe]") {
    const auto library = Vulkan::OpenLibrary();
    if (!library->IsOpen()) {
        SKIP("No Vulkan loader");
    }
    const Probe probe{*library};
    if (probe.result != VK_SUCCESS) {
        SKIP("No Vulkan device");
    }
    CHECK(probe.device.GetProperties().apiVersion >= VK_API_VERSION_1_0);
    CHECK_FALSE(std::string{probe.device.GetProperties().deviceName}.empty());
}
