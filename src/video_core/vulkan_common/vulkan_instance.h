// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "common/common_types.h"
#include "common/dynamic_library.h"
#include "core/frontend/emu_window.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

[[nodiscard]] VkResult TryCreateInstance(
    const Common::DynamicLibrary& library, vk::InstanceDispatch& dld, u32 required_version,
    vk::Instance& instance,
    Core::Frontend::WindowSystemType window_type = Core::Frontend::WindowSystemType::Headless,
    bool enable_validation = false, bool allow_xr_runtime = false);

/**
 * Create a Vulkan instance
 *
 * @param library            Dynamic library to load the Vulkan instance from
 * @param dld                Dispatch table to load function pointers into
 * @param required_version   Required Vulkan version (for example, VK_API_VERSION_1_1)
 * @param window_type        Window system type's enabled extension
 * @param enable_validation  Whether to enable Vulkan validation layers or not
 * @param allow_xr_runtime   Let the OpenXR runtime create the instance (renderer instance only)
 *
 * @return A new Vulkan instance
 * @throw vk::Exception on failure
 */
[[nodiscard]] inline vk::Instance CreateInstance(
    const Common::DynamicLibrary& library, vk::InstanceDispatch& dld, u32 required_version,
    Core::Frontend::WindowSystemType window_type = Core::Frontend::WindowSystemType::Headless,
    bool enable_validation = false, bool allow_xr_runtime = false) {
    vk::Instance instance;
    vk::Check(TryCreateInstance(library, dld, required_version, instance, window_type,
                                enable_validation, allow_xr_runtime));
    return instance;
}

[[nodiscard]] VkResult TryGetFirstPhysicalDevice(const Common::DynamicLibrary& library,
                                                 vk::InstanceDispatch& dld, vk::Instance& instance,
                                                 vk::PhysicalDevice& physical_device);

}
