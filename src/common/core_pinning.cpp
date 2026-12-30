// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// Adapted from https://github.com/zortos293/Lichii/commit/b04bdf269eed410d1fa985d434cee2e12dc17112

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include <fmt/ranges.h>

#include "common/core_pinning.h"
#include "common/logging.h"
#include "common/settings.h"
#include "common/switches.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include <fstream>
#include <optional>
#include <pthread.h>
#include <sched.h>
#endif

namespace Common {

GpuThreadPinning PlanGpuThreadPinning(std::span<const LogicalProcessor> processors) {
    GpuThreadPinning plan;
    if (processors.empty()) {
        return plan;
    }
    const u8 fastest =
        std::ranges::max(processors, {}, &LogicalProcessor::efficiency_class).efficiency_class;
    std::vector<u32> cores;
    for (const LogicalProcessor& processor : processors) {
        if (processor.efficiency_class == fastest) {
            cores.push_back(processor.core);
        }
    }
    std::ranges::sort(cores);
    cores.erase(std::unique(cores.begin(), cores.end()), cores.end());
    plan.performance_cores = cores.size();
    plan.domain_cores = cores.size();
    if (cores.size() == CoresForGpuBackCorePinning) {
        const bool hybrid = std::ranges::any_of(processors, [fastest](const auto& processor) {
            return processor.efficiency_class != fastest;
        });
        if (hybrid) {
            const u32 front_core = cores[1];
            const u32 back_core = cores[2];
            for (const LogicalProcessor& processor : processors) {
                if (processor.core == front_core) {
                    plan.front.push_back(processor.id);
                } else if (processor.core == back_core) {
                    plan.back.push_back(processor.id);
                } else {
                    plan.guest.push_back(processor.id);
                }
            }
            plan.render = plan.guest;
        }
        return plan;
    }
    if (cores.size() < MinCoresForGpuThreadPinning) {
        return plan;
    }
    std::vector<u32> domains;
    for (const LogicalProcessor& processor : processors) {
        if (processor.efficiency_class == fastest) {
            domains.push_back(processor.cache_domain);
        }
    }
    std::ranges::sort(domains);
    domains.erase(std::unique(domains.begin(), domains.end()), domains.end());
    bool restrict_domain = false;
    u32 chosen_domain = 0;
    std::vector<u32> best_domain_cores;
    if (domains.size() >= 2) {
        for (const u32 domain : domains) {
            std::vector<u32> domain_cores;
            for (const LogicalProcessor& processor : processors) {
                if (processor.efficiency_class == fastest && processor.cache_domain == domain) {
                    domain_cores.push_back(processor.core);
                }
            }
            std::ranges::sort(domain_cores);
            domain_cores.erase(std::unique(domain_cores.begin(), domain_cores.end()),
                               domain_cores.end());
            if (domain_cores.size() > best_domain_cores.size()) {
                best_domain_cores = std::move(domain_cores);
                chosen_domain = domain;
            }
        }
        if (best_domain_cores.size() >= MinCoresForDedicatedRenderThread) {
            cores = best_domain_cores;
            plan.domain_cores = cores.size();
            plan.single_cache_domain = true;
            restrict_domain = true;
        }
    }
    const bool dedicate_render = cores.size() >= MinCoresForDedicatedRenderThread;
    const std::vector<u32>& gpu_cores =
        (!restrict_domain && best_domain_cores.size() >= (dedicate_render ? 4u : 3u))
            ? best_domain_cores
            : cores;
    const u32 front_core = gpu_cores[1];
    const u32 back_core = gpu_cores[2];
    const u32 render_core = dedicate_render ? gpu_cores[3] : ~u32{0};
    plan.render_core_dedicated = dedicate_render;
    for (const LogicalProcessor& processor : processors) {
        if (processor.efficiency_class != fastest) {
            continue;
        }
        if (restrict_domain && processor.cache_domain != chosen_domain) {
            continue;
        }
        if (processor.core == front_core) {
            plan.front.push_back(processor.id);
        } else if (processor.core == back_core) {
            plan.back.push_back(processor.id);
        } else if (dedicate_render && processor.core == render_core) {
            plan.render.push_back(processor.id);
        } else {
            plan.guest.push_back(processor.id);
        }
    }
    if (!dedicate_render) {
        plan.render = plan.guest;
    }
    return plan;
}

std::vector<u32> ParseCpuList(std::string_view list) {
    std::vector<u32> cpus;
    while (!list.empty() && (list.back() == '\n' || list.back() == ' ')) {
        list.remove_suffix(1);
    }
    const auto number = [](std::string_view text, u32& value) {
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc{} && end == text.data() + text.size();
    };
    while (!list.empty()) {
        const size_t comma = list.find(',');
        const std::string_view range = list.substr(0, comma);
        list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
        const size_t dash = range.find('-');
        u32 first{};
        u32 last{};
        if (!number(range.substr(0, dash), first) ||
            !number(dash == std::string_view::npos ? range.substr(0, dash) : range.substr(dash + 1),
                    last) ||
            last < first || last - first >= 4096) {
            return {};
        }
        for (u64 cpu = first; cpu <= last; ++cpu) {
            cpus.push_back(static_cast<u32>(cpu));
        }
    }
    return cpus;
}

#if defined(__linux__) && !defined(__ANDROID__)
namespace {

cpu_set_t ReadCpuList(const char* path) {
    cpu_set_t set;
    CPU_ZERO(&set);
    std::ifstream file{path};
    std::string list;
    if (!(file >> list)) {
        return set;
    }
    for (const u32 cpu : ParseCpuList(list)) {
        if (cpu < CPU_SETSIZE) {
            CPU_SET(static_cast<int>(cpu), &set);
        }
    }
    return set;
}

std::vector<LogicalProcessor> LinuxProcessors() {
    std::vector<LogicalProcessor> processors;
    cpu_set_t allowed;
    CPU_ZERO(&allowed);
    if (sched_getaffinity(0, sizeof(allowed), &allowed) != 0) {
        return processors;
    }
    const cpu_set_t atom = ReadCpuList("/sys/devices/cpu_atom/cpus");
    const cpu_set_t core = ReadCpuList("/sys/devices/cpu_core/cpus");
    const bool atom_known = CPU_COUNT(&atom) != 0;
    const bool core_known = CPU_COUNT(&core) != 0;
    const auto read = [](int cpu, const char* node) -> std::optional<u32> {
        std::ifstream file{"/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/" + node};
        u32 value{};
        if (file >> value) {
            return value;
        }
        return std::nullopt;
    };
    for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
        if (!CPU_ISSET(cpu, &allowed)) {
            continue;
        }
        const auto core_id = read(cpu, "topology/core_id");
        const auto package = read(cpu, "topology/physical_package_id");
        if (!core_id || !package) {
            return {};
        }
        u8 efficiency = 1;
        if (CPU_ISSET(cpu, &atom)) {
            efficiency = 0;
        } else if (atom_known && core_known && CPU_ISSET(cpu, &core)) {
            efficiency = 1;
        }
        processors.push_back({static_cast<u32>(cpu), (*package << 16) | *core_id, efficiency, 0});
    }
    return processors;
}

void SetCurrentThreadAffinity(const std::vector<u32>& cpus) {
    cpu_set_t set;
    CPU_ZERO(&set);
    for (const u32 cpu : cpus) {
        if (cpu < CPU_SETSIZE) {
            CPU_SET(static_cast<int>(cpu), &set);
        }
    }
    if (const int error = pthread_setaffinity_np(pthread_self(), sizeof(set), &set); error != 0) {
        LOG_WARNING(Common, "pthread_setaffinity_np failed: {}", std::strerror(error));
    }
}

const GpuThreadPinning& LinuxPinningPlan() {
    static const GpuThreadPinning plan = [] {
        const GpuThreadPinning result = PlanGpuThreadPinning(LinuxProcessors());
        if (result.front.empty() || result.back.empty()) {
            LOG_INFO(Common, "GPU thread pinning: no placement for this CPU");
        } else {
            LOG_INFO(Common,
                     "GPU thread pinning: front {} back {} render {} guest {} logical processors",
                     fmt::join(result.front, ","), fmt::join(result.back, ","),
                     fmt::join(result.render, ","), fmt::join(result.guest, ","));
        }
        return result;
    }();
    return plan;
}

}
#endif

bool GpuThreadPinningEnabled() {
    static const bool enabled = [] {
        if (const char* value = Common::Switch::Get("EDEN_NX2_PIN_GPU_THREADS")) {
            return value[0] == '1';
        }
        return Settings::values.pin_gpu_threads.GetValue();
    }();
    return enabled;
}

void PinCurrentThread(PinnedRole role) {
    if (!GpuThreadPinningEnabled()) {
        return;
    }
#if defined(__linux__) && !defined(__ANDROID__)
    const GpuThreadPinning& plan = LinuxPinningPlan();
    const std::vector<u32>& cpus = role == PinnedRole::GpuFront    ? plan.front
                                   : role == PinnedRole::GpuBack   ? plan.back
                                   : role == PinnedRole::GpuRender ? plan.render
                                                                   : plan.guest;
    if (!cpus.empty()) {
        SetCurrentThreadAffinity(cpus);
    }
#else
    (void)role;
#endif
}

}
