// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iterator>
#include <span>
#include <thread>
#include <utility>

#include <fmt/format.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include "common/logging.h"
#include "video_core/vulkan_common/vk_enum_string_helper.h"
#include "video_core/vulkan_common/vulkan_address_log.h"

namespace Vulkan {
namespace {

VkBool32 VKAPI_PTR OnReport(VkDebugUtilsMessageSeverityFlagBitsEXT,
                            VkDebugUtilsMessageTypeFlagsEXT,
                            const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    for (auto* next = static_cast<const VkBaseInStructure*>(data->pNext); next != nullptr;
         next = next->pNext) {
        if (next->sType != VK_STRUCTURE_TYPE_DEVICE_ADDRESS_BINDING_CALLBACK_DATA_EXT) {
            continue;
        }
        const auto& report = *reinterpret_cast<const VkDeviceAddressBindingCallbackDataEXT*>(next);
        VkDebugUtilsObjectNameInfoEXT object{};
        if (data->objectCount != 0) {
            object = data->pObjects[0];
        }
        if (report.bindingType == VK_DEVICE_ADDRESS_BINDING_TYPE_UNBIND_EXT) {
            AddressLog::Get().Release(report.baseAddress, report.size, object.objectHandle);
            continue;
        }
        AddressLog::Get().Bind({
            .address = report.baseAddress,
            .size = report.size,
            .type = object.objectType,
            .handle = object.objectHandle,
            .internal =
                (report.flags & VK_DEVICE_ADDRESS_BINDING_INTERNAL_OBJECT_BIT_EXT) != 0,
            .name = object.pObjectName != nullptr ? object.pObjectName : "",
        });
    }
    return VK_FALSE;
}

u32 ThreadId() {
#ifdef _WIN32
    return static_cast<u32>(GetCurrentThreadId());
#else
    return static_cast<u32>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
#endif
}

void CaptureFrames([[maybe_unused]] std::span<u64> out) {
#ifdef _WIN32
    static const HMODULE self = GetModuleHandleW(nullptr);
    std::array<void*, 48> stack{};
    const USHORT count =
        RtlCaptureStackBackTrace(3, static_cast<DWORD>(stack.size()), stack.data(), nullptr);
    size_t used = 0;
    for (USHORT i = 0; i < count && used < out.size(); ++i) {
        PVOID base = nullptr;
        RtlPcToFileHeader(stack[i], &base);
        if (base == self) {
            out[used++] = reinterpret_cast<u64>(stack[i]) - reinterpret_cast<u64>(base);
        }
    }
#endif
}

std::string DescribeEvent(const char* what, const AddressLog::Event& event,
                          std::chrono::steady_clock::time_point now) {
    std::string text = fmt::format(
        "{} {} us ago by thread {} during submission {} ({} completed), from", what,
        std::chrono::duration_cast<std::chrono::microseconds>(now - event.time).count(),
        event.thread, event.submission, event.completed);
    for (const u64 frame : event.frames) {
        if (frame != 0) {
            text += fmt::format(" +{:#x}", frame);
        }
    }
    return text;
}

std::string DescribeObject(const AddressLog::Object& object) {
    return fmt::format("{}{}{} {:#x}{}{} at {:#x}, size {:#x}",
                       object.released ? "released " : "bound ", object.internal ? "driver " : "",
                       string_VkObjectType(object.type), object.handle,
                       object.name.empty() ? "" : " ", object.name, object.address, object.size);
}

}

bool AddressLog::Enabled() {
    static const bool enabled = [] {
        const char* const value = std::getenv("EDEN_NX2_ADDRESS_LOG");
        return value != nullptr && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}

AddressLog& AddressLog::Get() {
    static AddressLog* const log = new AddressLog;
    return *log;
}

vk::DebugUtilsMessenger AddressLog::CreateMessenger(const vk::Instance& instance) {
    if (!Enabled()) {
        return {};
    }
    return instance.CreateDebugUtilsMessenger(VkDebugUtilsMessengerCreateInfoEXT{
        .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
        .pNext = nullptr,
        .flags = 0,
        .messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT |
                           VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                           VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT |
                           VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT,
        .messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_DEVICE_ADDRESS_BINDING_BIT_EXT,
        .pfnUserCallback = OnReport,
        .pUserData = nullptr,
    });
}

AddressLog::Event AddressLog::Now() const {
    Event event{
        .time = std::chrono::steady_clock::now(),
        .submission = submission.load(std::memory_order_relaxed),
        .completed = completed.load(std::memory_order_relaxed),
        .thread = ThreadId(),
    };
    CaptureFrames(event.frames);
    return event;
}

void AddressLog::Bind(Object object) {
    object.bind = Now();
    std::scoped_lock lock{mutex};
    longest = (std::max)(longest, object.size);
    const u64 address = object.address;
    live.emplace(address, std::move(object));
}

void AddressLog::Release(u64 address, u64 size, u64 handle) {
    Object object{.address = address, .size = size, .handle = handle};
    const Event event = Now();
    std::scoped_lock lock{mutex};
    const auto [begin, end] = live.equal_range(address);
    const auto found = std::find_if(begin, end, [&](const auto& entry) {
        return entry.second.handle == handle && entry.second.size == size;
    });
    if (found != end) {
        object = std::move(found->second);
        live.erase(found);
    }
    object.released = true;
    object.unbind = event;
    released.push_back(std::move(object));
    ++released_total;
    if (released.size() > MAX_RELEASED) {
        released.pop_front();
    }
}

std::vector<AddressLog::Object> AddressLog::Find(u64 address, u64 precision) const {
    const u64 step = (std::max)(precision, u64{1});
    const u64 first = address & ~(step - 1);
    const u64 last = first + (step - 1);
    const auto covers = [&](const Object& object) {
        return object.size != 0 && object.address <= last && object.address + object.size > first;
    };
    std::vector<Object> found;
    std::scoped_lock lock{mutex};
    for (auto it = live.lower_bound(first > longest ? first - longest : 0);
         it != live.end() && it->first <= last; ++it) {
        if (covers(it->second)) {
            found.push_back(it->second);
        }
    }
    std::copy_if(released.rbegin(), released.rend(), std::back_inserter(found), covers);
    return found;
}

std::vector<AddressLog::Object> AddressLog::Neighbours(u64 address) const {
    std::vector<Object> found;
    std::scoped_lock lock{mutex};
    const auto above = live.upper_bound(address);
    if (above != live.begin()) {
        found.push_back(std::prev(above)->second);
    }
    if (above != live.end()) {
        found.push_back(above->second);
    }
    return found;
}

std::vector<std::string> AddressLog::Describe(u64 address, u64 precision) const {
    const auto now = std::chrono::steady_clock::now();
    const std::vector<Object> found = Find(address, precision);
    std::vector<std::string> lines;
    {
        std::scoped_lock lock{mutex};
        lines.push_back(fmt::format("{:#x}: {} of {} bound and {} released objects cover it",
                                    address, found.size(), live.size(), released_total));
    }
    const auto add = [&](const char* prefix, const Object& object) {
        lines.push_back(fmt::format("{}{}", prefix, DescribeObject(object)));
        lines.push_back(DescribeEvent("  bound", object.bind, now));
        if (object.released) {
            lines.push_back(DescribeEvent("  released", object.unbind, now));
        }
    };
    for (size_t i = 0; i < (std::min)(found.size(), MAX_PRINTED); ++i) {
        add("", found[i]);
    }
    if (std::ranges::all_of(found, &Object::released)) {
        for (const Object& object : Neighbours(address)) {
            add("nearest: ", object);
        }
    }
    return lines;
}

}
