// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2026 Lichii Project
// SPDX-License-Identifier: GPL-3.0-or-later
// Adapted from https://github.com/zortos293/Lichii/blob/main/src/frontend_common/automatic_report.cpp

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <map>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <nlohmann/json.hpp>
#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QString>
#include <QSysInfo>

#include "common/cpu_features.h"
#include "common/crash_record.h"
#include "common/fs/fs_paths.h"
#include "common/fs/path_util.h"
#include "common/httplib.h"
#include "common/literals.h"
#include "common/logging.h"
#include "common/memory_detect.h"
#include "common/net/ca_store.h"
#include "common/scope_exit.h"
#include "common/scm_rev.h"
#include "common/settings.h"
#include "video_core/nx2_debug_control.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <unistd.h>
#endif
#include "yuzu/crash_report.h"

namespace CrashReports {

namespace {

using nlohmann::json;

constexpr size_t MaxFrames = 64;
constexpr size_t MaxLogBytes = 256 * 1024;
constexpr size_t MaxSettings = 128;
constexpr std::string_view Other = "other";
constexpr std::string_view Guest = "guest";

constexpr auto SettingNames = std::to_array<std::string_view>({
    "use_multi_core", "memory_layout_mode", "use_speed_limit", "speed_limit", "fast_cpu_time",
    "fast_gpu_time", "use_docked_mode", "graphics_path", "cpu_backend", "cpu_accuracy",
    "cpuopt_page_tables", "cpuopt_block_linking", "cpuopt_return_stack_buffer",
    "cpuopt_fast_dispatcher", "cpuopt_context_elimination", "cpuopt_const_prop", "cpuopt_misc_ir",
    "cpuopt_reduce_misalign_checks", "cpuopt_fastmem", "cpuopt_fastmem_exclusives",
    "cpuopt_recompile_exclusives", "cpuopt_ignore_memory_aborts", "cpuopt_unsafe_unfuse_fma",
    "cpuopt_unsafe_reduce_fp_error", "cpuopt_unsafe_ignore_standard_fpcr",
    "cpuopt_unsafe_inaccurate_nan", "cpuopt_unsafe_fastmem_check",
    "cpuopt_unsafe_ignore_global_monitor", "renderer_backend", "resolution_setup",
    "use_vsync", "scaling_filter", "upscaler", "anti_aliasing", "aspect_ratio",
    "fullscreen_mode", "vsync_mode", "frame_pacing_mode", "graphics_pipeline_library",
    "use_asynchronous_gpu_emulation", "gpu_accuracy", "dma_accuracy", "gpu_fence_behavior",
    "gpu_accuracy", "nvdec_emulation", "max_anisotropy", "accelerate_astc", "astc_recompression",
    "sync_memory_operations", "use_disk_shader_cache", "use_vulkan_driver_pipeline_cache",
    "async_presentation", "use_asynchronous_shaders", "vram_usage_mode", "vram_reserve_mib",
    "frame_gen", "mesh_shader_mode", "enable_compute_pipelines", "use_reactive_flushing",
    "barrier_feedback_loops", "enable_buffer_history", "cold_hint_mode",
    "vertex_input_dynamic_state", "sample_shading_fraction", "emulate_bgr565", "fix_bloom_effects",
    "force_max_clock", "use_video_framerate", "mkw_30fps", "mkw_60fps", "mkw_dynamic_fps",
    "hyrule_dynamic_fps", "hyrule_30fps", "nvidia_dlss", "nvidia_dlss_quality",
    "frame_gen_type", "frame_gen_multiplier", "frame_gen_target_rate", "frame_gen_queue_target",
    "disable_shader_loop_safety_checks", "disable_buffer_reorder", "disable_macro_jit",
    "disable_macro_hle", "debug", "shader_feedback", "nsight_aftermath", "reporting_services",
    "extended_logging", "use_debug_asserts", "enable_fs_access_log", "dump_guest_shaders",
    "dump_macros", "use_dev_keys",
});

constexpr auto GraphicsSettingNames = std::to_array<std::string_view>({
    "renderer_backend", "graphics_path", "resolution_setup", "use_docked_mode", "use_vsync",
    "vsync_mode", "frame_pacing_mode", "scaling_filter", "upscaler", "anti_aliasing",
    "aspect_ratio", "max_anisotropy", "accelerate_astc", "astc_recompression",
    "use_disk_shader_cache", "use_vulkan_driver_pipeline_cache", "graphics_pipeline_library",
    "use_asynchronous_gpu_emulation", "gpu_accuracy", "dma_accuracy", "gpu_fence_behavior",
    "nvdec_emulation", "sync_memory_operations", "async_presentation",
    "use_asynchronous_shaders", "vram_usage_mode", "vram_reserve_mib", "mesh_shader_mode",
    "enable_compute_pipelines", "use_reactive_flushing", "barrier_feedback_loops",
    "enable_buffer_history", "cold_hint_mode", "vertex_input_dynamic_state",
    "sample_shading_fraction", "emulate_bgr565", "fix_bloom_effects", "force_max_clock",
    "use_video_framerate", "mkw_30fps", "mkw_60fps", "mkw_dynamic_fps", "hyrule_dynamic_fps",
    "hyrule_30fps", "nvidia_dlss", "nvidia_dlss_quality", "frame_gen", "frame_gen_type",
    "frame_gen_multiplier", "frame_gen_target_rate", "frame_gen_queue_target",
    "disable_shader_loop_safety_checks", "disable_buffer_reorder", "disable_macro_jit",
    "disable_macro_hle", "nvn_hle",
});

constexpr auto ThreadNames = std::to_array<std::string_view>({
    "main", "AudioManager", "AudioRenderSystemManager", "BugReportUpload", "CPUCore_0",
    "CPUCore_1", "CPUCore_2", "CPUCore_3", "CPUCore_4", "CPUCore_5", "CPUCore_6", "CPUCore_7",
    "CPUCore_8", "CPUCore_9", "CPUCore_10", "CPUCore_11", "CPUCore_12", "CPUCore_13",
    "CPUCore_14", "CPUCore_15", "CPUThread", "DSP_AudioRenderer_Main", "DSP_OpusDecoder_Init",
    "DSP_OpusDecoder_Main", "DebugServer", "DualSenseBTHaptics", "EmuControlThread", "FreezeWatch",
    "GPU", "GPUBack", "GPUFencingThread", "GPURender", "GPUSnapshot", "HostTiming",
    "JoyconInput", "JoyconScanThread", "LogFlush", "NullSinkStream", "NvnLossReport",
    "PlayTimeReport", "ShaderCacheWriter", "ShaderJobsCpu", "ShaderJobsDriver", "ShaderWarmBuild",
    "TextureDecoder", "TimeWorker", "VSyncThread", "VkFragmentBuilder", "VkPipelineSerialization",
    "VulkanPresent", "VulkanPresentWait", "VulkanPresentWatch", "VulkanWorker", "ZeroTrim",
    "nx2:vdec", "Qt", "other",
});


constexpr auto FailureCodes = std::to_array<std::string_view>({
    "SIGSEGV", "SIGBUS", "SIGILL", "SIGFPE", "SIGTRAP", "SIGABRT", "SIGNAL", "terminate",
    "minidump", "device_lost", "out_of_memory", "no_frames", "no_first_frame", "video_core",
    "memory", "system_files", "shared_font", "unknown",
});

constexpr auto FaultAccessValues =
    std::to_array<std::string_view>({"", "read", "write", "execute", "unknown"});
constexpr auto FaultErrorValues = std::to_array<std::string_view>(
    {"", "access_violation", "bus_error", "illegal_instruction", "arithmetic", "stack_overflow",
     "breakpoint", "abort", "other"});
constexpr auto GpuFaultValues = std::to_array<std::string_view>(
    {"", "unavailable", "none", "read_invalid", "write_invalid", "execute_invalid",
     "instruction_pointer_invalid", "instruction_pointer_unknown", "instruction_pointer_fault",
     "vendor", "other"});

using NamePair = std::pair<std::string_view, std::string_view>;
constexpr auto LinuxSystems = std::to_array<NamePair>({
    {"arch", "Arch Linux"}, {"bazzite", "Bazzite"}, {"cachyos", "CachyOS"}, {"debian", "Debian"},
    {"endeavouros", "EndeavourOS"}, {"fedora", "Fedora"}, {"gentoo", "Gentoo"},
    {"linuxmint", "Linux Mint"}, {"manjaro", "Manjaro"}, {"nixos", "NixOS"}, {"nobara", "Nobara"},
    {"opensuse-leap", "openSUSE Leap"}, {"opensuse-tumbleweed", "openSUSE Tumbleweed"},
    {"pop", "Pop OS"}, {"steamos", "SteamOS"}, {"ubuntu", "Ubuntu"}, {"void", "Void Linux"},
    {"zorin", "Zorin OS"},
});

constexpr auto Processors =
    std::to_array<std::string_view>({"AMD ", "Intel", "Apple M", "Snapdragon", "Ampere"});
constexpr auto GraphicsCards = std::to_array<std::string_view>(
    {"NVIDIA ", "GeForce ", "Quadro ", "Tegra ", "AMD ", "Radeon", "Intel", "Apple M", "Adreno",
     "Qualcomm", "Mali", "Turnip", "llvmpipe"});
constexpr auto GpuApis = std::to_array<std::string_view>({"Vulkan", "OpenGL", "Null"});

template <typename List, typename Value>
bool Holds(const List& list, const Value& value) {
    return std::ranges::find(list, value) != std::ranges::end(list);
}

bool IsDigit(char c) {
    return c >= '0' && c <= '9';
}

char Lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool IsHex(std::string_view text) {
    return !text.empty() && std::ranges::all_of(text, [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    });
}

std::string Version(std::string_view text) {
    size_t digits = 0;
    size_t numbers = 1;
    for (const char c : text) {
        if (IsDigit(c) && digits < 5) {
            ++digits;
        } else if (c == '.' && digits != 0 && numbers < 4) {
            digits = 0;
            ++numbers;
        } else {
            return {};
        }
    }
    return digits != 0 ? std::string{text} : std::string{};
}

std::string GpuApi(std::string_view value) {
    if (Holds(GpuApis, value)) {
        return std::string{value};
    }
    if (value.starts_with("OpenGL")) {
        return "OpenGL";
    }
    return {};
}

std::string DriverVersion(std::string_view text) {
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    const size_t space = text.rfind(' ');
    return Version(space == std::string_view::npos ? text : text.substr(space + 1));
}

std::string Model(std::string_view text, std::span<const std::string_view> makers) {
    text = text.substr(0, text.find('\0'));
    text = text.substr(0, text.find(" @"));
    std::string out;
    for (const char c : text) {
        if (c != ' ' || (!out.empty() && out.back() != ' ')) {
            out += c;
        }
    }
    if (out.ends_with(' ')) {
        out.pop_back();
    }
    std::string_view name{out};
    if (const size_t generation = name.find("th Gen "); generation <= 2) {
        name.remove_prefix(generation + 7);
    }
    const bool known =
        out.size() <= 100 &&
        std::ranges::any_of(makers, [&](std::string_view maker) {
            return name.starts_with(maker);
        }) &&
        std::ranges::all_of(out, [](char c) {
            return IsDigit(c) || (Lower(c) >= 'a' && Lower(c) <= 'z') ||
                   Holds(std::string_view{" ()/.,+_-"}, c);
        });
    return known ? out : std::string{Other};
}

std::string Processor() {
#ifdef ARCHITECTURE_x86_64
    const auto& name = Common::g_cpu_caps.cpu_string;
    return Model({name, sizeof(name)}, Processors);
#else
    return std::string{Other};
#endif
}

u32 MemorySize() {
    using namespace Common::Literals;
    const u64 bytes = Common::GetMemInfo().TotalPhysicalMemory;
    for (const u32 size : {2, 4, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256}) {
        if (bytes <= size * 1_GiB + 512_MiB) {
            return size;
        }
    }
    return 512;
}

u32 RoundedGiB(u64 bytes) {
    using namespace Common::Literals;
    const u64 rounded = (bytes + 512_MiB) / 1_GiB;
    return static_cast<u32>(std::min<u64>(rounded, 512));
}

std::string HostOs() {
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__ANDROID__)
    return "android";
#else
    return "linux";
#endif
}

std::string HostArch() {
#if defined(ARCHITECTURE_x86_64)
    return "x86_64";
#elif defined(ARCHITECTURE_arm64)
    return "arm64";
#else
    return "other";
#endif
}

std::string System() {
#if defined(_WIN32)
    const std::string kernel = Version(QSysInfo::kernelVersion().toStdString());
    const size_t point = kernel.rfind('.');
    const std::string product = QSysInfo::productVersion().toStdString();
    const std::string name = product == "11" ? "Windows 11" : "Windows 10";
    return point != std::string::npos ? fmt::format("{} {}", name, kernel.substr(point + 1))
                                      : name;
#elif defined(__APPLE__)
    const std::string version = Version(QSysInfo::productVersion().toStdString());
    return version.empty() ? std::string{"macOS"} : fmt::format("macOS {}", version);
#else
    const std::string product = QSysInfo::productType().toStdString();
    const auto known = std::ranges::find(LinuxSystems, product, &NamePair::first);
    const std::string_view name = known != LinuxSystems.end() ? known->second : "Linux";
    const std::string version = Version(QSysInfo::productVersion().toStdString());
    return version.empty() ? std::string{name} : fmt::format("{} {}", name, version);
#endif
}

std::string BuildTag(std::string_view& channel) {
    const auto is_daily = [](std::string_view text) {
        return text.starts_with("daily-") && text.size() == 14 &&
               std::ranges::all_of(text.substr(6), IsDigit);
    };
    for (const std::string_view candidate : {std::string_view{Common::g_build_id},
                                             std::string_view{Common::g_build_version}}) {
        if (is_daily(candidate)) {
            channel = "daily";
            return std::string{candidate};
        }
    }
    for (const std::string_view version :
         {std::string_view{Common::g_build_version}, std::string_view{Common::g_build_id}}) {
        if (version.size() >= 6 && version[0] == 'v') {
            std::string_view rest = version.substr(1);
            bool valid = true;
            size_t digits = 0;
            size_t periods = 0;
            for (size_t i = 0; i < rest.size(); ++i) {
                const char c = rest[i];
                if (IsDigit(c)) {
                    ++digits;
                } else if (c == '.') {
                    if (digits == 0 || periods == 2) {
                        valid = false;
                        break;
                    }
                    ++periods;
                    digits = 0;
                } else if (c == '-' && rest.substr(i, 3) == "-rc" && periods == 2 &&
                           digits != 0) {
                    const std::string_view rc = rest.substr(i + 3);
                    if (rc.empty() || !std::ranges::all_of(rc, IsDigit)) {
                        valid = false;
                    } else {
                        channel = "rc";
                        return std::string{version};
                    }
                    break;
                } else {
                    valid = false;
                    break;
                }
            }
            if (valid && periods == 2 && digits != 0) {
                channel = "stable";
                return std::string{version};
            }
        }
    }
    channel = "dev";
    return "dev";
}

std::string Commit() {
    const std::string_view rev{Common::g_scm_rev};
    if (rev.size() == 40 && std::ranges::all_of(rev, [](char c) {
            return IsDigit(c) || (Lower(c) >= 'a' && Lower(c) <= 'f');
        })) {
        return std::string{rev};
    }
    return {};
}

std::string Today() {
    const std::chrono::year_month_day day{
        std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now())};
    return fmt::format("{:04}-{:02}-{:02}", static_cast<int>(day.year()),
                       static_cast<unsigned>(day.month()), static_cast<unsigned>(day.day()));
}

std::optional<json> SettingValue(std::string_view name) {
    if (name == "nvn_hle") {
        return Settings::ResolveNvnHle().hle;
    }
    if (name == "astc_recompression") {
        return static_cast<u32>(Settings::GetAstcRecompression());
    }
    const auto& settings = Settings::values.linkage.by_key;
    const std::string key{name == "renderer_backend" ? std::string_view{"backend"} : name};
    const auto found = settings.find(key);
    if (found == settings.end()) {
        return std::nullopt;
    }
    const std::string value = found->second->ToString();
    if (value == "true" || value == "false") {
        return value == "true";
    }
    s64 number{};
    const char* const end = value.data() + value.size();
    const auto [stopped, error] = std::from_chars(value.data(), end, number);
    if (error == std::errc{} && stopped == end) {
        return number;
    }
    return std::nullopt;
}

json ChangedSettings() {
    json out = json::object();
    size_t count = 0;
    const auto& settings = Settings::values.linkage.by_key;
    for (const std::string_view name : SettingNames) {
        if (count >= MaxSettings) {
            break;
        }
        const std::string key{name == "renderer_backend" ? std::string_view{"backend"} : name};
        const auto found = settings.find(key);
        if (found == settings.end()) {
            continue;
        }
        const std::string value = found->second->ToString();
        if (value == found->second->DefaultToString()) {
            continue;
        }
        s64 number{};
        const char* const end = value.data() + value.size();
        const auto [stopped, error] = std::from_chars(value.data(), end, number);
        if (value == "true" || value == "false") {
            out[std::string{name}] = value == "true";
            ++count;
        } else if (error == std::errc{} && stopped == end) {
            out[std::string{name}] = number;
            ++count;
        }
    }
    return out;
}

json EffectiveGraphicsSettings() {
    json out = json::object();
    for (const std::string_view name : GraphicsSettingNames) {
        if (const auto value = SettingValue(name)) {
            out[std::string{name}] = *value;
        }
    }
    return out;
}

json EmptyFailure() {
    return {{"code", ""}, {"where", ""}, {"thread", ""}, {"access", ""}, {"error", ""},
            {"gpu_fault", ""}, {"frames", json::array()}, {"threads", json::array()}};
}

std::string DefaultFaultError(std::string_view code) {
    if (code == "SIGSEGV") {
        return "access_violation";
    }
    if (code == "SIGBUS") {
        return "bus_error";
    }
    if (code == "SIGILL") {
        return "illegal_instruction";
    }
    if (code == "SIGFPE") {
        return "arithmetic";
    }
    if (code == "SIGTRAP") {
        return "breakpoint";
    }
    if (code == "SIGABRT") {
        return "abort";
    }
    return "other";
}

std::string CodeForKind(std::string_view text, std::string_view kind) {
    if (kind == "freeze") {
        return Holds(std::array<std::string_view, 2>{"no_frames", "no_first_frame"}, text)
                   ? std::string{text}
                   : std::string{};
    }
    if (kind == "launch_failed") {
        return Holds(std::array<std::string_view, 5>{"video_core", "memory", "system_files",
                                                     "shared_font", "unknown"},
                     text)
                   ? std::string{text}
                   : std::string{"unknown"};
    }
    if (kind == "out_of_memory") {
        return text == "out_of_memory" || text == "terminate" ? std::string{text}
                                                              : std::string{"out_of_memory"};
    }
    if (kind == "device_lost") {
        return text == "device_lost" ? std::string{text} : std::string{"device_lost"};
    }
    if (Holds(FailureCodes, text)) {
        return std::string{text};
    }
    if (text.size() >= 3 && text.size() <= 18 && text.starts_with("0x") &&
        IsHex(text.substr(2))) {
        return std::string{text};
    }
    return {};
}

std::string SessionId(std::string_view text) {
    if (!text.starts_with("0x") || text.size() < 3 || text.size() > 18 ||
        !IsHex(text.substr(2))) {
        return {};
    }
    std::string out{"0x"};
    for (const char c : text.substr(2)) {
        out.push_back(Lower(c));
    }
    return out;
}

constexpr auto SessionEvents = std::to_array<std::string_view>({
    "launch", "shutdown_requested", "force_stop", "shutdown_complete", "abandoned",
});

constexpr auto FailureKinds = std::to_array<std::string_view>({
    "crash", "device_lost", "out_of_memory", "freeze", "launch_failed",
});
constexpr auto GpuBreadcrumbKinds = std::to_array<std::string_view>({
    "submit", "fence", "allocation", "pipeline", "vram",
});

bool IsGpuToken(std::string_view text, size_t maximum) {
    if (text.empty() || text.size() > maximum) {
        return false;
    }
    return std::ranges::all_of(text, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
    });
}

bool ParseU64(std::string_view text, u64& value) {
    const auto [end, error] =
        std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size();
}

bool ParseHexU64(std::string_view text, u64& value) {
    if (!text.starts_with("0x") || text.size() < 3 || text.size() > 18 ||
        !IsHex(text.substr(2))) {
        return false;
    }
    const auto [end, error] =
        std::from_chars(text.data() + 2, text.data() + text.size(), value, 16);
    return error == std::errc{} && end == text.data() + text.size();
}

bool IsIpcToken(std::string_view text, size_t maximum) {
    if (text.size() > maximum) {
        return false;
    }
    return std::ranges::all_of(text, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == ':' || c == '.' || c == '-' ||
               c == '<' || c == '>' || c == '~' || c == ',' || c == '*';
    });
}

std::string_view NextToken(std::string_view& rest) {
    while (!rest.empty() && rest.front() == ' ') {
        rest.remove_prefix(1);
    }
    const size_t space = rest.find(' ');
    const std::string_view token = rest.substr(0, space);
    rest.remove_prefix(space == std::string_view::npos ? rest.size() : space + 1);
    return token;
}

std::string Source(std::string_view text) {
    const size_t point = text.find('.');
    if (point == std::string_view::npos || point == 0 || point > 60) {
        return {};
    }
    const std::string_view name = text.substr(0, point);
    const std::string_view type = text.substr(point);
    const bool valid =
        (type == ".cpp" || type == ".h" || type == ".hpp" || type == ".inc") &&
        std::ranges::all_of(name, [](char c) {
            return IsDigit(c) || (c >= 'a' && c <= 'z') || c == '_';
        });
    return valid ? std::string{text} : std::string{};
}

std::string Thread(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const auto known = std::ranges::find_if(ThreadNames, [&](std::string_view name) {
        return name == text || (text.size() == 15 && name.starts_with(text));
    });
    return std::string{known != ThreadNames.end() ? *known : Other};
}

std::string Module(std::string_view text) {
    std::string lower;
    lower.reserve(text.size());
    for (const char c : text) {
        lower.push_back(Lower(c));
    }
    if (text == "eglantine" || text == "guest") {
        return std::string{text};
    }
    if (lower.starts_with("eglantine")) {
        return "eglantine";
    }
    if (lower.find(".so") != std::string::npos || lower.starts_with("lib")) {
        if (lower.starts_with("libc.so") || lower == "libc") {
            return "libc";
        }
        if (lower.starts_with("libstdc++")) {
            return "libstdc++";
        }
        if (lower.starts_with("libgcc_s")) {
            return "libgcc_s";
        }
        if (lower.starts_with("libpthread")) {
            return "libpthread";
        }
        if (lower.starts_with("libm.so") || lower == "libm") {
            return "libm";
        }
        if (lower.starts_with("ld-linux")) {
            return "ld-linux";
        }
        if (lower.starts_with("libvulkan")) {
            return "libvulkan";
        }
        if (lower.starts_with("libnvidia") || lower.starts_with("libcuda") ||
            lower.starts_with("libglx_nvidia")) {
            return "nvidia";
        }
        if (lower.starts_with("amdvlk") || lower.starts_with("libdrm_amdgpu") ||
            lower.starts_with("libvulkan_radeon") || lower.starts_with("ati") ||
            lower.starts_with("amd")) {
            return "amd";
        }
        if (lower.starts_with("libvulkan_intel") || lower.starts_with("libvulkan_lvp") ||
            lower.starts_with("ig") || lower.starts_with("intel")) {
            return "intel";
        }
        if (lower.starts_with("libllvm") || lower.starts_with("llvm")) {
            return "llvm";
        }
        if (lower.starts_with("libqt6") || lower.starts_with("qt6")) {
            return "qt";
        }
        if (lower.starts_with("libx11") || lower.starts_with("libxcb") ||
            lower.starts_with("libwayland") || lower.starts_with("libgl") ||
            lower.starts_with("libegl")) {
            return "display";
        }
        if (lower.starts_with("libasound") || lower.starts_with("libpulse") ||
            lower.starts_with("libpipewire")) {
            return "audio";
        }
        if (lower.starts_with("libcrypto") || lower.starts_with("libssl")) {
            return "openssl";
        }
        if (lower.starts_with("mesa") || lower.starts_with("libgl")) {
            return "mesa";
        }
        return std::string{Other};
    }
    if (lower == "ntdll.dll" || lower == "kernel32.dll" || lower == "kernelbase.dll" ||
        lower == "ucrtbase.dll" || lower == "msvcrt.dll" || lower.starts_with("vcruntime") ||
        lower.starts_with("msvcp")) {
        return "system";
    }
    if (lower == "vulkan-1.dll") {
        return "vulkan";
    }
    if (lower.starts_with("nv") || lower.starts_with("nvcuda")) {
        return "nvidia";
    }
    if (lower.starts_with("amd") || lower.starts_with("ati") || lower.starts_with("amf")) {
        return "amd";
    }
    if (lower.starts_with("ig") || lower.starts_with("intel")) {
        return "intel";
    }
    if (lower.starts_with("qt6")) {
        return "qt";
    }
    if (lower.starts_with("d3d") || lower.starts_with("dxgi") || lower.starts_with("dcomp") ||
        lower.starts_with("dwm") || lower.starts_with("gdi")) {
        return "display";
    }
    if (lower.starts_with("audio") || lower == "mmdevapi.dll" || lower == "xinput1_4.dll") {
        return "audio";
    }
    return std::string{Other};
}

json Frame(std::string_view text) {
    const size_t space = text.rfind(' ');
    const std::string module = Module(text.substr(0, space));
    const std::string_view offset =
        space == std::string_view::npos ? std::string_view{} : text.substr(space + 1);
    const bool usable = module != Other && module != Guest && offset.starts_with("0x") &&
                        offset.size() <= 18 && IsHex(offset.substr(2));
    return {{"module", module}, {"offset", usable ? std::string{offset} : "0x0"}};
}

std::string SerializeValue(const json& value) {
    return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::filesystem::path RecordsPath() {
    return Directory() / "pending";
}

std::filesystem::path LogPath() {
    return Common::FS::GetEdenPath(Common::FS::EdenPath::LogDir) / LOG_FILE;
}

std::filesystem::path OldLogPath() {
    auto path = LogPath();
    path += ".old.txt";
    return path;
}

std::filesystem::path LogSnapshotPath(const std::filesystem::path& record) {
    auto path = record;
    path.replace_extension(".log.txt");
    return path;
}

std::string RedactLog(std::string_view raw) {
    std::string text{raw};
    text.erase(std::remove(text.begin(), text.end(), '\0'), text.end());
    const auto replace_all = [&](std::string_view needle, std::string_view replacement) {
        if (needle.size() < 3) {
            return;
        }
        size_t pos = 0;
        while ((pos = text.find(needle, pos)) != std::string::npos) {
            text.replace(pos, needle.size(), replacement);
            pos += replacement.size();
        }
    };
    const std::string home = QDir::homePath().toStdString();
    if (!home.empty()) {
        replace_all(home, "<home>");
        std::string backslash_home = home;
        std::ranges::replace(backslash_home, '/', '\\');
        replace_all(backslash_home, "<home>");
        std::string slash_home = home;
        std::ranges::replace(slash_home, '\\', '/');
        replace_all(slash_home, "<home>");
    }
    try {
        static const std::regex home_pattern(
            R"(([A-Za-z]:)?[\\/](Users|home)[\\/][^\\/\s:"'<>]+)", std::regex::icase);
        text = std::regex_replace(text, home_pattern, "<home>");
        static const std::regex ipv4_pattern(R"(\b(?:\d{1,3}\.){3}\d{1,3}\b)");
        text = std::regex_replace(text, ipv4_pattern, "<ip>");
    } catch (const std::exception&) {
    }
    for (const char* name : {"USER", "USERNAME", "LOGNAME"}) {
        if (const char* value = std::getenv(name); value != nullptr) {
            const std::string_view username{value};
            if (username != "user" && username != "root") {
                replace_all(username, "<user>");
            }
        }
    }
    return text;
}

std::string ReadLogTail(const std::filesystem::path& path) {
    std::ifstream file{path, std::ios::binary};
    if (!file) {
        return {};
    }
    file.seekg(0, std::ios::end);
    const auto end = file.tellg();
    if (end <= 0) {
        return {};
    }
    const u64 size = static_cast<u64>(end);
    const u64 start = size > MaxLogBytes ? size - MaxLogBytes : 0;
    file.seekg(static_cast<std::streamoff>(start));
    std::string text{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    if (start > 0) {
        const size_t newline = text.find('\n');
        if (newline != std::string::npos) {
            text.erase(0, newline + 1);
        }
    }
    return RedactLog(text);
}

void SaveLogSnapshot(const std::filesystem::path& path, std::string_view text) {
    if (text.empty()) {
        return;
    }
    std::error_code error;
    const auto temporary = path.string() + ".tmp";
    {
        std::ofstream file{temporary, std::ios::binary | std::ios::trunc};
        if (!file) {
            return;
        }
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
    }
#ifndef _WIN32
    std::filesystem::permissions(temporary,
                                 std::filesystem::perms::owner_read |
                                     std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, error);
#endif
#ifdef _WIN32
    std::filesystem::remove(path, error);
#endif
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::filesystem::remove(temporary, error);
    }
}

void CaptureLogSnapshot() {
    const auto record = Common::CrashRecord::CurrentPath();
    if (record.empty()) {
        return;
    }
    Common::Log::Stop();
    const std::string log = ReadLogTail(LogPath());
    if (!log.empty()) {
        SaveLogSnapshot(LogSnapshotPath(record), log);
    }
}

std::string ReadPendingLog(const std::filesystem::path& record) {
    std::error_code error;
    const auto snapshot = LogSnapshotPath(record);
    if (!std::filesystem::is_regular_file(snapshot, error)) {
        return {};
    }
    std::ifstream file{snapshot, std::ios::binary};
    if (!file) {
        return {};
    }
    const std::string text{std::istreambuf_iterator<char>{file},
                           std::istreambuf_iterator<char>{}};
    if (text.empty() || text.size() > MaxLogBytes) {
        return {};
    }
    return RedactLog(text);
}

std::filesystem::path SentPath() {
    return Directory() / "sent.json";
}

bool IsProcessAlive(u64 pid) {
    if (pid == 0) {
        return false;
    }
#ifdef _WIN32
    if (pid == GetCurrentProcessId()) {
        return false;
    }
    const HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                      static_cast<DWORD>(pid));
    if (handle == nullptr) {
        return false;
    }
    CloseHandle(handle);
    return true;
#else
    if (pid == static_cast<u64>(getpid())) {
        return false;
    }
    return kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
#endif
}

u64 RecordPid(const std::filesystem::path& path) {
    const std::string name = path.filename().string();
    if (!name.starts_with("crash-")) {
        return 0;
    }
    const size_t dash = name.find('-', 6);
    if (dash == std::string::npos) {
        return 0;
    }
    const std::string_view number{name.data() + 6, dash - 6};
    u64 pid = 0;
    const auto [end, error] =
        std::from_chars(number.data(), number.data() + number.size(), pid);
    return error == std::errc{} && end == number.data() + number.size() ? pid : 0;
}

void WriteJsonFile(const std::filesystem::path& path, const json& value) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    const auto temporary = path.string() + ".tmp";
    {
        std::ofstream file{temporary, std::ios::binary | std::ios::trunc};
        if (!file) {
            return;
        }
        file << value.dump(2, ' ', false, json::error_handler_t::replace) << '\n';
    }
#ifndef _WIN32
    std::filesystem::permissions(temporary,
                                 std::filesystem::perms::owner_read |
                                     std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, error);
#endif
#ifdef _WIN32
    std::filesystem::remove(path, error);
#endif
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::filesystem::remove(temporary, error);
    }
}

json ReadJsonFile(const std::filesystem::path& path, json fallback) {
    std::ifstream file{path, std::ios::binary};
    if (!file) {
        return fallback;
    }
    json value = json::parse(file, nullptr, false);
    return value.is_discarded() ? fallback : value;
}

QByteArray EncodeImage(const QImage& image, const char* format, int quality = -1) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly)) {
        return {};
    }
    const bool ok = format == std::string_view{"PNG"} ? image.save(&buffer, "PNG")
                                                      : image.save(&buffer, "JPEG", quality);
    return ok ? bytes : QByteArray{};
}

std::optional<Attachment> EncodeAttachment(const std::filesystem::path& path,
                                           std::string name, std::string kind) {
    const QString source_path = QString::fromStdString(Common::FS::PathToUTF8String(path));
    const QImage source{source_path};
    if (source.isNull()) {
        return std::nullopt;
    }
    for (const u32 side : {1280u, 960u, 720u, 512u}) {
        QImage candidate = source;
        if (static_cast<u32>(std::max(candidate.width(), candidate.height())) > side) {
            candidate = candidate.scaled(static_cast<int>(side), static_cast<int>(side),
                                         Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        QByteArray png = EncodeImage(candidate, "PNG");
        if (!png.isEmpty() && static_cast<size_t>(png.size()) <= MaxAttachmentBytes) {
            return Attachment{
                .name = std::move(name) + ".png",
                .kind = std::move(kind),
                .mime = "image/png",
                .bytes = {png.begin(), png.end()},
            };
        }
        QByteArray jpeg = EncodeImage(candidate.convertToFormat(QImage::Format_RGB888), "JPEG", 90);
        if (!jpeg.isEmpty() && static_cast<size_t>(jpeg.size()) <= MaxAttachmentBytes) {
            return Attachment{
                .name = std::move(name) + ".jpg",
                .kind = std::move(kind),
                .mime = "image/jpeg",
                .bytes = {jpeg.begin(), jpeg.end()},
            };
        }
    }
    return std::nullopt;
}

bool SafeCaptureName(std::string_view name) {
    return !name.empty() && name.size() <= 120 && name.find('/') == std::string_view::npos &&
           name.find('\\') == std::string_view::npos && name != "." && name != "..";
}

ReportCapture ReadCaptureDirectory(const std::filesystem::path& directory) {
    ReportCapture out;
    struct Entry {
        std::string file;
        std::string key;
        u32 pass{};
        int slot{};
        size_t order{};
    };
    std::string screenshot_file;
    std::vector<Entry> colors;
    std::unordered_map<std::string, size_t> seen;
    std::ifstream manifest{directory / "manifest.jsonl", std::ios::binary};
    std::error_code error;
    size_t order = 0;
    for (std::string line; std::getline(manifest, line);) {
        const json entry = json::parse(line, nullptr, false);
        if (!entry.is_object()) {
            continue;
        }
        const std::string kind = entry.value("kind", std::string{});
        if (kind == "frame") {
            if (entry.contains("image") && entry["image"].is_string()) {
                const std::string file = entry["image"].get<std::string>();
                if (SafeCaptureName(file) &&
                    std::filesystem::is_regular_file(directory / file, error)) {
                    screenshot_file = file;
                }
            }
        } else if (kind == "present") {
            std::string file;
            if (entry.contains("png") && entry["png"].is_string()) {
                file = entry["png"].get<std::string>();
            }
            if (file.empty() && entry.contains("presentation_png") &&
                entry["presentation_png"].is_string()) {
                file = entry["presentation_png"].get<std::string>();
            }
            if (SafeCaptureName(file) &&
                std::filesystem::is_regular_file(directory / file, error)) {
                screenshot_file = file;
            }
        } else if (kind == "pass") {
            if (!entry.contains("png") || !entry["png"].is_string()) {
                continue;
            }
            const int slot = entry.contains("slot") && entry["slot"].is_number_integer()
                                 ? entry["slot"].get<int>()
                                 : 0;
            if (slot < 0 || slot > 7) {
                continue;
            }
            const std::string file = entry["png"].get<std::string>();
            if (!SafeCaptureName(file) ||
                !std::filesystem::is_regular_file(directory / file, error)) {
                continue;
            }
            std::string key;
            if (entry.contains("gpu_addr") && entry["gpu_addr"].is_string()) {
                key = fmt::format("{}|{}|{}|{}|{}|{}", entry["gpu_addr"].get<std::string>(), slot,
                                  entry.value("width", 0), entry.value("height", 0),
                                  entry.value("level", 0), entry.value("layer", 0));
            }
            if (key.empty()) {
                key = file;
            }
            Entry item{
                .file = file,
                .key = std::move(key),
                .pass = static_cast<u32>(std::max(0, entry.value("pass", 0))),
                .slot = slot,
                .order = order,
            };
            if (const auto found = seen.find(item.key); found != seen.end()) {
                colors[found->second] = std::move(item);
            } else {
                seen.emplace(item.key, colors.size());
                colors.push_back(std::move(item));
            }
        }
        ++order;
    }
    std::ranges::sort(colors, [](const Entry& a, const Entry& b) {
        if (a.pass != b.pass) {
            return a.pass > b.pass;
        }
        if (a.slot != b.slot) {
            return a.slot < b.slot;
        }
        return a.order > b.order;
    });
    size_t total = 0;
    if (!screenshot_file.empty()) {
        if (auto attachment =
                EncodeAttachment(directory / screenshot_file, "screenshot", "screenshot")) {
            total += attachment->bytes.size();
            out.attachments.push_back(std::move(*attachment));
        }
    }
    size_t color_count = 0;
    for (const Entry& entry : colors) {
        if (color_count >= MaxColorAttachments) {
            break;
        }
        const std::string base = fmt::format("pass{:03}_rt{}", entry.pass, entry.slot);
        if (auto attachment =
                EncodeAttachment(directory / entry.file, base, "color_attachment")) {
            if (total + attachment->bytes.size() > MaxTotalAttachmentBytes) {
                continue;
            }
            total += attachment->bytes.size();
            out.attachments.push_back(std::move(*attachment));
            ++color_count;
        }
    }
    return out;
}

}

std::string ServerUrl() {
    const char* const overridden = std::getenv("EGLANTINE_CRASH_REPORT_URL");
    if (overridden != nullptr && overridden[0] != '\0') {
        return CheckedServer(overridden);
    }
    return DefaultServer;
}

std::string CheckedServer(std::string_view url) {
    while (url.ends_with('/')) {
        url.remove_suffix(1);
    }
    if (url.starts_with("https://") && url.size() > 8) {
        return std::string{url};
    }
    if (url.starts_with("http://127.0.0.1") || url.starts_with("http://localhost") ||
        url.starts_with("http://[::1]")) {
        return std::string{url};
    }
    return {};
}

std::filesystem::path Directory() {
    return Common::FS::GetEdenPath(Common::FS::EdenPath::CrashReportsDir);
}

std::string RecentLog() {
    Common::Log::Stop();
    std::string log = ReadLogTail(LogPath());
    if (log.empty()) {
        log = ReadLogTail(OldLogPath());
    }
    return log;
}

ReportCapture CaptureCurrentFrame(const std::atomic<bool>& cancel,
                                  std::chrono::milliseconds timeout) {
    ReportCapture out;
    static std::atomic<u64> captures{};
    const u64 serial = ++captures;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory =
        Directory() / fmt::format("capture-{}-{}", static_cast<unsigned long long>(stamp), serial);
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);
    if (error) {
        out.error = "The capture folder could not be created.";
        return out;
    }
#ifndef _WIN32
    std::filesystem::permissions(directory,
                                 std::filesystem::perms::owner_all,
                                 std::filesystem::perm_options::replace, error);
#endif
    SCOPE_EXIT {
        std::error_code cleanup;
        std::filesystem::remove_all(directory, cleanup);
    };
    VideoCore::Nx2Debug::BeginSession();
    SCOPE_EXIT {
        VideoCore::Nx2Debug::EndSession();
    };
    const auto submitted = VideoCore::Nx2Debug::RequestCapture({
        .directory = directory,
        .sampled = false,
        .buffers = false,
        .previews_only = true,
        .preview_max = 1024,
    });
    if (!submitted.error.empty()) {
        out.error = submitted.error;
        return out;
    }
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    std::optional<VideoCore::Nx2Debug::CaptureResult> finished;
    while (std::chrono::steady_clock::now() < deadline) {
        if (cancel.load(std::memory_order_relaxed)) {
            VideoCore::Nx2Debug::CancelCapture(submitted.ticket);
            return out;
        }
        finished = VideoCore::Nx2Debug::WaitCapture(submitted.ticket, std::chrono::milliseconds{100});
        if (finished) {
            break;
        }
    }
    if (!finished) {
        VideoCore::Nx2Debug::CancelCapture(submitted.ticket);
        out.error = "No frame was captured in time (the game may be paused or loading).";
        return out;
    }
    if (!finished->error.empty()) {
        out.error = finished->error;
        return out;
    }
    return ReadCaptureDirectory(directory);
}

std::string Serialize(const json& value) {
    return SerializeValue(value);
}

json WithConsent(const json& report) {
    json out = report;
    out["consent"] = {{"granted", true}, {"version", PolicyVersion}};
    return out;
}

json BuildReport(const SessionFacts& facts) {
    std::string_view channel;
    const std::string tag = BuildTag(channel);
    const Common::MemoryInfo& memory = Common::GetMemInfo();
    json out = {
        {"schema", SchemaVersion},
        {"kind", ""},
        {"day", Today()},
        {"build", {{"tag", tag}, {"commit", Commit()}, {"channel", channel}}},
        {"platform", {{"os", HostOs()}, {"os_version", System()}, {"arch", HostArch()}}},
        {"game", nullptr},
        {"state", facts.in_game ? (facts.loading ? "loading" : "running") : "menu"},
        {"hardware",
         {{"cpu", Processor()},
          {"memory_gib", MemorySize()},
          {"available_gib", RoundedGiB(memory.AvailablePhysicalMemory)},
          {"pagefile_gib", RoundedGiB(memory.TotalSwapMemory)},
          {"gpu", facts.gpu.empty() ? std::string{} : Model(facts.gpu, GraphicsCards)},
          {"gpu_driver", DriverVersion(facts.gpu_driver)},
          {"gpu_api", GpuApi(facts.gpu_api)}}},
        {"failure", EmptyFailure()},
        {"settings", ChangedSettings()},
        {"graphics", EffectiveGraphicsSettings()},
    };
    if (HostOs() == "windows") {
        out["hardware"]["commit_used_gib"] = RoundedGiB(memory.CommitUsedMemory);
        out["hardware"]["commit_limit_gib"] = RoundedGiB(memory.CommitLimitMemory);
    }
    if (const u64 family = facts.program_id >> 48; family == 0x0100 || family == 0x0400) {
        out["game"] = {{"program_id", fmt::format("{:016X}", facts.program_id)},
                       {"version", Version(facts.game_version)}};
    }
    return out;
}

json BuildManualReport(const SessionFacts& facts) {
    json out = BuildReport(facts);
    out["kind"] = "manual";
    out["description"] = "";
    return out;
}

std::string SessionContext(const SessionFacts& facts) {
    return json{{"title", facts.game_title}, {"report", BuildReport(facts)}}
        .dump(-1, ' ', true, json::error_handler_t::replace);
}

void SetSessionContext(const SessionFacts& facts) {
    Common::CrashRecord::SetContext(SessionContext(facts));
}

void RecordLaunchFailure(const SessionFacts& facts, std::string_view reason) {
    static constexpr std::array<std::string_view, 5> reasons{
        "video_core", "memory", "system_files", "shared_font", "unknown"};
    const std::string_view code =
        Holds(reasons, reason) ? reason : std::string_view{"unknown"};
    Common::CrashRecord::WriteHere(Common::CrashRecord::Kind::LaunchFailed,
                                   std::source_location::current(), code.data());
    CaptureLogSnapshot();
}

void RecordFreeze(const SessionFacts& facts, int elapsed_s, int still_s, bool ever_presented) {
    static_cast<void>(facts);
    Common::CrashRecord::WriteFreeze(std::source_location::current(),
                                     ever_presented ? "no_frames" : "no_first_frame", elapsed_s,
                                     still_s, ever_presented);
    CaptureLogSnapshot();
}

std::optional<PendingReport> ReadPendingReport(const std::filesystem::path& path) {
    std::ifstream file{path, std::ios::binary};
    if (!file) {
        return std::nullopt;
    }
    const std::string text{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    std::string_view record{text};
    const auto next_line = [&] {
        const size_t end = record.find('\n');
        const std::string_view line = record.substr(0, end);
        record.remove_prefix(end == std::string_view::npos ? record.size() : end + 1);
        return line;
    };
    if (next_line() != "eglantine-crash-record 1") {
        return std::nullopt;
    }
    PendingReport report;
    json failure = EmptyFailure();
    json primary_frames = json::array();
    json extra_threads = json::array();
    json session_events = json::array();
    json ipc_calls = json::array();
    json gpu_breadcrumbs = json::array();
    json failed_api = json::object();
    json first_failure = json::object();
    bool primary_thread_seen = false;
    std::string kind;
    std::string session_id;
    bool presented = false;
    bool session_force_stopped = false;
    bool session_after_shutdown = false;
    while (!record.empty()) {
        const std::string_view line = next_line();
        const std::string_view key = line.substr(0, line.find(' '));
        const std::string_view value = line.substr(std::min(line.size(), key.size() + 1));
        if (key == "context") {
            const json context = json::parse(value, nullptr, false);
            if (!context.is_object()) {
                return std::nullopt;
            }
            const auto body = context.find("report");
            const auto title = context.find("title");
            if (body == context.end() || !body->is_object() || title == context.end() ||
                !title->is_string()) {
                return std::nullopt;
            }
            report.body = *body;
            report.title = *title;
        } else if (key == "kind") {
            kind = std::string{value};
        } else if (key == "code") {
            failure["code"] = std::string{value};
        } else if (key == "where") {
            failure["where"] = Source(value);
        } else if (key == "thread") {
            const std::string name = Thread(value);
            if (!primary_thread_seen) {
                failure["thread"] = name;
                primary_thread_seen = true;
            } else if (extra_threads.size() < 16) {
                extra_threads.push_back({{"thread", name}, {"frames", json::array()}});
            }
        } else if (key == "access") {
            failure["access"] = std::string{value};
        } else if (key == "error") {
            failure["error"] = std::string{value};
        } else if (key == "gpu_fault") {
            failure["gpu_fault"] = std::string{value};
        } else if (key == "elapsed_s") {
            s64 number = 0;
            const auto [end, error] =
                std::from_chars(value.data(), value.data() + value.size(), number);
            if (error == std::errc{} && end == value.data() + value.size() && number >= 0 &&
                number <= 86400) {
                failure["elapsed_s"] = number;
            }
        } else if (key == "still_s") {
            s64 number = 0;
            const auto [end, error] =
                std::from_chars(value.data(), value.data() + value.size(), number);
            if (error == std::errc{} && end == value.data() + value.size() && number >= 0 &&
                number <= 86400) {
                failure["still_s"] = number;
            }
        } else if (key == "presented") {
            presented = true;
        } else if (key == "session") {
            session_id = SessionId(value);
            if (session_id.empty()) {
                return std::nullopt;
            }
        } else if (key == "force_stopped") {
            session_force_stopped = true;
        } else if (key == "after_shutdown") {
            session_after_shutdown = true;
        } else if (key == "session_event") {
            const size_t space = value.find(' ');
            if (space == std::string_view::npos || session_events.size() >= 32) {
                continue;
            }
            s64 number = 0;
            const std::string_view seconds = value.substr(0, space);
            const auto [end, error] =
                std::from_chars(seconds.data(), seconds.data() + seconds.size(), number);
            const std::string_view event = value.substr(space + 1);
            if (error != std::errc{} || end != seconds.data() + seconds.size() ||
                number < 0 || number > 86400 || !Holds(SessionEvents, event)) {
                continue;
            }
            session_events.push_back(
                {{"at_s", number}, {"event", std::string{event}}});
        } else if (key == "first_kind") {
            if (Holds(FailureKinds, value)) {
                first_failure["kind"] = std::string{value};
            }
        } else if (key == "first_code") {
            first_failure["code"] = std::string{value};
        } else if (key == "first_where") {
            first_failure["where"] = Source(value);
        } else if (key == "first_thread") {
            first_failure["thread"] = Thread(value);
        } else if (key == "first_access") {
            first_failure["access"] = std::string{value};
        } else if (key == "first_error") {
            first_failure["error"] = std::string{value};
        } else if (key == "first_gpu_fault") {
            first_failure["gpu_fault"] = std::string{value};
        } else if (key == "first_at_s") {
            s64 number = 0;
            const auto [end, error] =
                std::from_chars(value.data(), value.data() + value.size(), number);
            if (error == std::errc{} && end == value.data() + value.size() && number >= 0 &&
                number <= 86400) {
                first_failure["at_s"] = number;
            }
        } else if (key == "ipc") {
            if (ipc_calls.size() >= 24) {
                continue;
            }
            std::string_view rest = value;
            const std::string_view seconds = NextToken(rest);
            const std::string_view service = NextToken(rest);
            const std::string_view command_text = NextToken(rest);
            const std::string_view result_text = NextToken(rest);
            std::string_view function = NextToken(rest);
            s64 at_s = 0;
            const auto [at_end, at_error] =
                std::from_chars(seconds.data(), seconds.data() + seconds.size(), at_s);
            u32 command = 0;
            const auto [cmd_end, cmd_error] = std::from_chars(
                command_text.data(), command_text.data() + command_text.size(), command);
            u32 result = 0;
            bool result_ok = result_text.starts_with("0x");
            if (result_ok) {
                const auto [res_end, res_error] =
                    std::from_chars(result_text.data() + 2, result_text.data() + result_text.size(),
                                    result, 16);
                result_ok = res_error == std::errc{} &&
                            res_end == result_text.data() + result_text.size();
            }
            if (function == "-") {
                function = {};
            }
            if (at_error != std::errc{} || at_end != seconds.data() + seconds.size() ||
                at_s < 0 || at_s > 86400 || !IsIpcToken(service, 64) || service.empty() ||
                cmd_error != std::errc{} ||
                cmd_end != command_text.data() + command_text.size() || !result_ok ||
                !IsIpcToken(function, 96)) {
                continue;
            }
            ipc_calls.push_back({
                {"at_s", at_s},
                {"service", std::string{service}},
                {"command", command},
                {"result", result},
                {"function", std::string{function}},
            });
        } else if (key == "gpu") {
            if (gpu_breadcrumbs.size() >= 24) {
                continue;
            }
            std::string_view rest = value;
            const std::string_view seconds = NextToken(rest);
            const std::string_view breadcrumb_kind = NextToken(rest);
            const std::string_view api = NextToken(rest);
            const std::string_view result = NextToken(rest);
            const std::string_view hash_text = NextToken(rest);
            const std::string_view size_text = NextToken(rest);
            const std::string_view budget_text = NextToken(rest);
            const std::string_view tick_text = NextToken(rest);
            u64 seconds_value = 0;
            u64 hash = 0;
            u64 size_bytes = 0;
            u64 budget_bytes = 0;
            u64 tick = 0;
            if (!ParseU64(seconds, seconds_value) || seconds_value > 86400 ||
                !Holds(GpuBreadcrumbKinds, breadcrumb_kind) || !IsGpuToken(api, 64) ||
                !IsGpuToken(result, 64) || !ParseHexU64(hash_text, hash) ||
                !ParseU64(size_text, size_bytes) || size_bytes > (u64{1} << 50) ||
                !ParseU64(budget_text, budget_bytes) || budget_bytes > (u64{1} << 50) ||
                !ParseU64(tick_text, tick)) {
                continue;
            }
            gpu_breadcrumbs.push_back({
                {"at_s", seconds_value},
                {"kind", std::string{breadcrumb_kind}},
                {"api", std::string{api}},
                {"result", std::string{result}},
                {"hash", hash_text},
                {"size_bytes", size_bytes},
                {"budget_bytes", budget_bytes},
                {"tick", tick},
            });
        } else if (key == "api_failure") {
            std::string_view rest = value;
            const std::string_view api = NextToken(rest);
            const std::string_view result = NextToken(rest);
            const std::string_view bytes_text = NextToken(rest);
            u64 allocation_bytes = 0;
            if (IsGpuToken(api, 64) && IsGpuToken(result, 64) &&
                ParseU64(bytes_text, allocation_bytes) &&
                allocation_bytes <= (u64{1} << 50)) {
                failed_api = {
                    {"api", std::string{api}},
                    {"result", std::string{result}},
                    {"allocation_bytes", allocation_bytes},
                };
            }
        } else if (key == "frame") {
            if (!extra_threads.empty()) {
                auto& frames = extra_threads.back()["frames"];
                if (frames.size() < 32) {
                    frames.push_back(Frame(value));
                }
            } else if (primary_frames.size() < MaxFrames) {
                primary_frames.push_back(Frame(value));
            }
        }
    }
    failure["frames"] = std::move(primary_frames);
    failure["threads"] = std::move(extra_threads);
    if (!report.body.is_object() || report.body.value("schema", 0) != SchemaVersion) {
        return std::nullopt;
    }
    if (kind != "crash" && kind != "device_lost" && kind != "out_of_memory" &&
        kind != "freeze" && kind != "launch_failed") {
        return std::nullopt;
    }
    const std::string code =
        CodeForKind(failure["code"].is_string() ? failure["code"].get<std::string>()
                                                : std::string{},
                    kind);
    if (code.empty()) {
        return std::nullopt;
    }
    failure["code"] = code;
    if (failure["where"].is_string()) {
        failure["where"] = Source(failure["where"].get<std::string>());
    }
    if (failure["thread"].is_string()) {
        failure["thread"] = Thread(failure["thread"].get<std::string>());
    }
    std::string access = failure["access"].is_string()
                             ? failure["access"].get<std::string>()
                             : std::string{};
    std::string error = failure["error"].is_string()
                            ? failure["error"].get<std::string>()
                            : std::string{};
    if (!Holds(FaultAccessValues, access)) {
        access.clear();
    }
    if (!Holds(FaultErrorValues, error)) {
        error.clear();
    }
    if (kind == "crash") {
        if (error.empty()) {
            error = DefaultFaultError(code);
        }
        if (access.empty()) {
            access = "unknown";
        }
    } else {
        access.clear();
        error.clear();
    }
    failure["access"] = std::move(access);
    failure["error"] = std::move(error);
    std::string gpu_fault = failure["gpu_fault"].is_string()
                                ? failure["gpu_fault"].get<std::string>()
                                : std::string{};
    if (!Holds(GpuFaultValues, gpu_fault)) {
        gpu_fault.clear();
    }
    if (kind == "device_lost") {
        if (gpu_fault.empty()) {
            gpu_fault = "unavailable";
        }
    } else {
        gpu_fault.clear();
    }
    failure["gpu_fault"] = std::move(gpu_fault);
    if (kind != "freeze") {
        failure["threads"] = json::array();
    }
    if (kind == "crash" && failure["frames"].empty()) {
        failure["frames"].push_back(Frame({}));
    }
    report.body["kind"] = kind;
    report.body["failure"] = std::move(failure);
    if (!session_id.empty()) {
        report.body["session"] = {
            {"id", session_id},
            {"force_stopped", session_force_stopped},
            {"after_shutdown", session_after_shutdown},
            {"events", std::move(session_events)},
        };
    }
    if (first_failure.contains("kind") && first_failure.contains("code")) {
        const std::string first_kind = first_failure.value("kind", std::string{});
        const std::string first_code = CodeForKind(
            first_failure.value("code", std::string{}), first_kind);
        std::string where = first_failure.value("where", std::string{});
        where = Source(where);
        const std::string thread =
            Thread(first_failure.value("thread", std::string{}));
        std::string first_access = first_failure.value("access", std::string{});
        std::string first_error = first_failure.value("error", std::string{});
        if (!Holds(FaultAccessValues, first_access)) {
            first_access.clear();
        }
        if (!Holds(FaultErrorValues, first_error)) {
            first_error.clear();
        }
        if (first_kind == "crash") {
            if (first_error.empty()) {
                first_error = DefaultFaultError(first_code);
            }
            if (first_access.empty()) {
                first_access = "unknown";
            }
        } else {
            first_access.clear();
            first_error.clear();
        }
        std::string first_gpu_fault = first_failure.value("gpu_fault", std::string{});
        if (!Holds(GpuFaultValues, first_gpu_fault)) {
            first_gpu_fault.clear();
        }
        if (first_kind == "device_lost") {
            if (first_gpu_fault.empty()) {
                first_gpu_fault = "unavailable";
            }
        } else {
            first_gpu_fault.clear();
        }
        if (!first_code.empty()) {
            report.body["first_failure"] = {
                {"kind", first_kind},
                {"code", first_code},
                {"where", where},
                {"thread", thread},
                {"access", first_access},
                {"error", first_error},
                {"gpu_fault", first_gpu_fault},
                {"at_s", first_failure.value("at_s", 0)},
            };
        }
    }
    if (!ipc_calls.empty()) {
        report.body["ipc"] = std::move(ipc_calls);
    }
    if (!gpu_breadcrumbs.empty()) {
        report.body["gpu_breadcrumbs"] = std::move(gpu_breadcrumbs);
    }
    if (!failed_api.empty()) {
        report.body["failed_api"] = std::move(failed_api);
    }
    if (presented && report.body.value("state", "") == "loading") {
        report.body["state"] = "running";
    }
    report.path = path;
    report.log = ReadPendingLog(path);
    return report;
}

std::vector<PendingReport> ReadPendingReports() {
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> found;
    std::error_code error;
    const auto directory = RecordsPath();
    std::filesystem::create_directories(directory, error);
    for (const auto& item : std::filesystem::directory_iterator{directory, error}) {
        if (!item.is_regular_file()) {
            continue;
        }
        const auto name = item.path().filename().string();
        if (!name.starts_with("crash-") || item.path().extension() != ".txt") {
            continue;
        }
        if (IsProcessAlive(RecordPid(item.path()))) {
            continue;
        }
        found.emplace_back(item.last_write_time(error), item.path());
    }
    std::ranges::sort(found, std::greater{}, &std::pair<std::filesystem::file_time_type,
                                                        std::filesystem::path>::first);
    std::vector<PendingReport> reports;
    for (const auto& [time, path] : found) {
        if (auto report = ReadPendingReport(path)) {
            reports.push_back(std::move(*report));
        }
        if (reports.size() >= 10) {
            break;
        }
    }
    return reports;
}

void DeletePendingReport(const std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::remove(path, error);
    std::filesystem::remove(LogSnapshotPath(path), error);
}

void PrunePendingReports() {
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> found;
    std::error_code error;
    const auto directory = RecordsPath();
    std::filesystem::create_directories(directory, error);
    const auto cutoff = std::filesystem::file_time_type::clock::now() - std::chrono::days{30};
    for (const auto& item : std::filesystem::directory_iterator{directory, error}) {
        if (!item.is_regular_file()) {
            continue;
        }
        const auto name = item.path().filename().string();
        if (!name.starts_with("crash-") || item.path().extension() != ".txt") {
            continue;
        }
        const auto time = item.last_write_time(error);
        if (time < cutoff) {
            std::filesystem::remove(item.path(), error);
            std::filesystem::remove(LogSnapshotPath(item.path()), error);
            continue;
        }
        if (IsProcessAlive(RecordPid(item.path()))) {
            continue;
        }
        found.emplace_back(time, item.path());
    }
    if (found.size() <= 10) {
        return;
    }
    std::ranges::sort(found, std::greater{}, &std::pair<std::filesystem::file_time_type,
                                                        std::filesystem::path>::first);
    for (size_t i = 10; i < found.size(); ++i) {
        std::filesystem::remove(found[i].second, error);
        std::filesystem::remove(LogSnapshotPath(found[i].second), error);
    }
}

UploadResult Submit(const json& report) {
    UploadResult out;
    const std::string server = ServerUrl();
    if (server.empty()) {
        out.error = "No report server is configured for this build.";
        return out;
    }
    try {
        httplib::Client client(server);
        if (!client.is_valid()) {
            out.error = "The report server address is invalid.";
            return out;
        }
        client.set_connection_timeout(15);
        client.set_read_timeout(30);
        client.set_write_timeout(30);
        client.set_follow_location(false);
        client.set_payload_max_length(16 * 1024 * 1024);
        client.set_default_headers({
            {"User-Agent", fmt::format("Eglantine/{}", Common::g_build_version)},
            {"Accept", "application/json"},
        });
        Common::Net::ConfigureCaStore(client);
        const std::string body = SerializeValue(report);
        const httplib::Result result = client.Post("/v1/reports", body, "application/json");
        if (!result) {
            out.error = "The report server could not be reached.";
            return out;
        }
        out.status = result->status;
        const json response = json::parse(result->body, nullptr, false);
        if (result->status >= 200 && result->status < 300 && response.is_object()) {
            out.id = response.value("id", "");
            out.delete_key = response.value("delete_key", "");
            if (!out.id.empty() && !out.delete_key.empty()) {
                out.ok = true;
                return out;
            }
        }
        if (response.is_object() && response.contains("error") &&
            response["error"].is_object()) {
            out.error = response["error"].value("message", "The report was refused.");
        } else {
            out.error = fmt::format("The report server answered with HTTP {}.", result->status);
        }
    } catch (const std::exception& exception) {
        out.error = fmt::format("The report could not be sent: {}", exception.what());
    }
    return out;
}

bool DeleteRemoteReport(std::string_view id, std::string_view delete_key) {
    const std::string server = ServerUrl();
    if (server.empty() || id.empty() || delete_key.empty()) {
        return false;
    }
    try {
        httplib::Client client(server);
        if (!client.is_valid()) {
            return false;
        }
        client.set_connection_timeout(15);
        client.set_read_timeout(15);
        client.set_write_timeout(15);
        client.set_follow_location(false);
        client.set_default_headers({
            {"User-Agent", fmt::format("Eglantine/{}", Common::g_build_version)},
            {"Accept", "application/json"},
            {"X-Delete-Key", std::string{delete_key}},
        });
        Common::Net::ConfigureCaStore(client);
        const std::string path = fmt::format("/v1/reports/{}", id);
        const httplib::Result result = client.Delete(path);
        return result && (result->status == 204 || result->status == 200 ||
                          result->status == 404 || result->status == 410);
    } catch (const std::exception&) {
        return false;
    }
}

namespace {

std::string ResponseError(const json& response, int status, std::string_view fallback) {
    if (response.is_object() && response.contains("error") && response["error"].is_object()) {
        return response["error"].value("message", std::string{fallback});
    }
    if (status == 404) {
        return "Report not found or its private key is no longer valid.";
    }
    return fmt::format("The report server answered with HTTP {}.", status);
}

}

ReportMessages FetchReportMessages(std::string_view id, std::string_view delete_key,
                                   bool mark_read) {
    ReportMessages out;
    const std::string server = ServerUrl();
    if (server.empty() || id.empty() || delete_key.empty()) {
        out.error = "No report server or private key is available.";
        return out;
    }
    try {
        httplib::Client client(server);
        if (!client.is_valid()) {
            out.error = "The report server address is invalid.";
            return out;
        }
        client.set_connection_timeout(15);
        client.set_read_timeout(15);
        client.set_write_timeout(15);
        client.set_follow_location(false);
        client.set_default_headers({
            {"User-Agent", fmt::format("Eglantine/{}", Common::g_build_version)},
            {"Accept", "application/json"},
            {"X-Delete-Key", std::string{delete_key}},
        });
        Common::Net::ConfigureCaStore(client);
        std::string path = fmt::format("/v1/reports/{}/messages", id);
        if (mark_read) {
            path += "?mark_read=1";
        }
        const httplib::Result result = client.Get(path);
        if (!result) {
            out.error = "The report server could not be reached.";
            return out;
        }
        out.status = result->status;
        const json response = json::parse(result->body, nullptr, false);
        if (result->status >= 200 && result->status < 300 && response.is_object() &&
            response.contains("messages") && response["messages"].is_array()) {
            out.ok = true;
            out.status_label = response.value("status_label", "");
            out.unread_messages = response.value("unread_messages", 0);
            out.marked_read = response.value("marked_read", 0);
            for (const auto& item : response["messages"]) {
                if (!item.is_object()) {
                    continue;
                }
                ReportMessage message{
                    .id = item.value("id", 0),
                    .author = item.value("author", ""),
                    .author_login = item.value("author_login", ""),
                    .body = item.value("body", ""),
                    .created_at = item.value("created_at", ""),
                    .read = item.value("read", false),
                };
                out.messages.push_back(std::move(message));
            }
            return out;
        }
        out.error = ResponseError(response, result->status, "The messages could not be read.");
    } catch (const std::exception& exception) {
        out.error = fmt::format("Messages could not be read: {}", exception.what());
    }
    return out;
}

SendMessageResult SendReportMessage(std::string_view id, std::string_view delete_key,
                                    std::string_view body) {
    SendMessageResult out;
    const std::string server = ServerUrl();
    if (server.empty() || id.empty() || delete_key.empty()) {
        out.error = "No report server or private key is available.";
        return out;
    }
    if (body.empty() || body.find_first_not_of(" \t\r\n") == std::string_view::npos) {
        out.error = "The message is empty.";
        return out;
    }
    if (body.size() > static_cast<size_t>(MaxMessageLength) * 4) {
        out.error = "The message is too long.";
        return out;
    }
    try {
        httplib::Client client(server);
        if (!client.is_valid()) {
            out.error = "The report server address is invalid.";
            return out;
        }
        client.set_connection_timeout(15);
        client.set_read_timeout(15);
        client.set_write_timeout(15);
        client.set_follow_location(false);
        client.set_default_headers({
            {"User-Agent", fmt::format("Eglantine/{}", Common::g_build_version)},
            {"Accept", "application/json"},
            {"X-Delete-Key", std::string{delete_key}},
        });
        Common::Net::ConfigureCaStore(client);
        const std::string payload = json{{"body", std::string{body}}}.dump();
        const std::string path = fmt::format("/v1/reports/{}/messages", id);
        const httplib::Result result = client.Post(path, payload, "application/json");
        if (!result) {
            out.error = "The report server could not be reached.";
            return out;
        }
        out.status = result->status;
        const json response = json::parse(result->body, nullptr, false);
        if (result->status >= 200 && result->status < 300 && response.is_object()) {
            out.ok = true;
            return out;
        }
        out.error = ResponseError(response, result->status, "The message could not be sent.");
    } catch (const std::exception& exception) {
        out.error = fmt::format("The message could not be sent: {}", exception.what());
    }
    return out;
}

UnreadSummary CheckUnreadMessages() {
    UnreadSummary summary;
    for (const auto& report : SentReports()) {
        const ReportMessages messages =
            FetchReportMessages(report.id, report.delete_key, false);
        if (!messages.ok) {
            if (messages.status == 0) {
                break;
            }
            continue;
        }
        if (messages.unread_messages > 0) {
            ++summary.unread_reports;
            summary.unread_messages += messages.unread_messages;
        }
    }
    return summary;
}

std::vector<SentReport> SentReports() {
    const json data = ReadJsonFile(SentPath(), json::array());
    std::vector<SentReport> reports;
    if (!data.is_array()) {
        return reports;
    }
    for (const auto& item : data) {
        if (!item.is_object()) {
            continue;
        }
        SentReport report{
            .id = item.value("id", ""),
            .delete_key = item.value("delete_key", ""),
            .day = item.value("day", ""),
            .kind = item.value("kind", ""),
            .game_id = item.value("game_id", ""),
        };
        if (!report.id.empty() && !report.delete_key.empty()) {
            reports.push_back(std::move(report));
        }
    }
    return reports;
}

namespace {

json SentToJson(const SentReport& report) {
    json item = json::object();
    item["id"] = report.id;
    item["delete_key"] = report.delete_key;
    item["day"] = report.day;
    item["kind"] = report.kind;
    item["game_id"] = report.game_id;
    return item;
}

}

void AddSentReport(const SentReport& report) {
    json data = json::array();
    json entry = SentToJson(report);
    data.push_back(entry);
    for (const auto& item : SentReports()) {
        if (item.id == report.id) {
            continue;
        }
        data.push_back(SentToJson(item));
    }
    while (data.size() > 50) {
        data.erase(data.size() - 1);
    }
    WriteJsonFile(SentPath(), data);
}

void RemoveSentReport(std::string_view id) {
    json data = json::array();
    for (const auto& item : SentReports()) {
        if (item.id == id) {
            continue;
        }
        data.push_back(SentToJson(item));
    }
    WriteJsonFile(SentPath(), data);
}

std::vector<std::string_view> ReportedSettings() {
    return {SettingNames.begin(), SettingNames.end()};
}

std::vector<std::string_view> ReportedGraphicsSettings() {
    return {GraphicsSettingNames.begin(), GraphicsSettingNames.end()};
}

}
