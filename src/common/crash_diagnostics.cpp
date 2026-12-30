// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <span>

#include "common/crash_diagnostics.h"
#include "common/crash_record.h"

namespace Common::CrashDiagnostics {
namespace {

std::mutex ipc_mutex;
std::array<IpcCall, MaxIpcCalls> ipc_ring{};
u64 ipc_total{};
std::mutex gpu_mutex;
std::array<GpuBreadcrumb, MaxGpuBreadcrumbs> gpu_ring{};
u64 gpu_total{};
ApiFailure last_api_failure{};
bool has_api_failure{};

bool IsTokenChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c == ':' || c == '.' || c == '-' || c == '<' || c == '>' || c == '~' ||
           c == ',' || c == '*';
}

bool IsGpuTokenChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '.' || c == '-';
}

void CopyToken(std::span<char> out, std::string_view text) {
    size_t at = 0;
    for (const char c : text) {
        if (at + 1 >= out.size()) {
            break;
        }
        out[at++] = IsTokenChar(c) ? c : '_';
    }
    out[at] = '\0';
}

void CopyGpuToken(std::span<char> out, std::string_view text) {
    size_t at = 0;
    for (const char c : text) {
        if (at + 1 >= out.size()) {
            break;
        }
        out[at++] = IsGpuTokenChar(c) ? c : '_';
    }
    out[at] = '\0';
}

void PushGpuBreadcrumb(GpuBreadcrumb breadcrumb) {
    if (!CrashRecord::IsEnabled()) {
        return;
    }
    std::unique_lock lock{gpu_mutex, std::try_to_lock};
    if (!lock.owns_lock()) {
        return;
    }
    breadcrumb.at_s = CrashRecord::ElapsedSeconds();
    gpu_ring[gpu_total % MaxGpuBreadcrumbs] = breadcrumb;
    ++gpu_total;
}

}

const char* GpuBreadcrumbKindName(GpuBreadcrumbKind kind) {
    switch (kind) {
    case GpuBreadcrumbKind::Submit:
        return "submit";
    case GpuBreadcrumbKind::Fence:
        return "fence";
    case GpuBreadcrumbKind::Allocation:
        return "allocation";
    case GpuBreadcrumbKind::Pipeline:
        return "pipeline";
    case GpuBreadcrumbKind::Vram:
        return "vram";
    }
    return "submit";
}

bool GpuBreadcrumbKindFromName(std::string_view name, GpuBreadcrumbKind& kind) {
    if (name == "submit") {
        kind = GpuBreadcrumbKind::Submit;
    } else if (name == "fence") {
        kind = GpuBreadcrumbKind::Fence;
    } else if (name == "allocation") {
        kind = GpuBreadcrumbKind::Allocation;
    } else if (name == "pipeline") {
        kind = GpuBreadcrumbKind::Pipeline;
    } else if (name == "vram") {
        kind = GpuBreadcrumbKind::Vram;
    } else {
        return false;
    }
    return true;
}

void Reset() {
    std::scoped_lock lock{ipc_mutex};
    ipc_ring = {};
    ipc_total = 0;
    std::scoped_lock gpu_lock{gpu_mutex};
    gpu_ring = {};
    gpu_total = 0;
    last_api_failure = {};
    has_api_failure = false;
}

void RecordIpcCall(std::string_view service, std::string_view function, u32 command,
                   u32 result) {
    if (!CrashRecord::IsEnabled()) {
        return;
    }
    std::unique_lock lock{ipc_mutex, std::try_to_lock};
    if (!lock.owns_lock()) {
        return;
    }
    IpcCall& entry = ipc_ring[ipc_total % MaxIpcCalls];
    entry = {};
    entry.at_s = CrashRecord::ElapsedSeconds();
    entry.command = command;
    entry.result = result;
    CopyToken(entry.service, service);
    CopyToken(entry.function, function);
    ++ipc_total;
}

std::vector<IpcCall> RecentIpcCalls() {
    std::unique_lock lock{ipc_mutex, std::try_to_lock};
    if (!lock.owns_lock()) {
        return {};
    }
    const u64 count = std::min<u64>(ipc_total, MaxIpcCalls);
    std::vector<IpcCall> calls;
    calls.reserve(static_cast<size_t>(count));
    for (u64 i = ipc_total - count; i < ipc_total; ++i) {
        calls.push_back(ipc_ring[i % MaxIpcCalls]);
    }
    return calls;
}

void RecordGpuSubmit(u64 tick, std::string_view result) {
    GpuBreadcrumb breadcrumb;
    breadcrumb.kind = GpuBreadcrumbKind::Submit;
    breadcrumb.tick = tick;
    CopyGpuToken(breadcrumb.api, "vkQueueSubmit");
    CopyGpuToken(breadcrumb.result, result);
    PushGpuBreadcrumb(breadcrumb);
}

void RecordGpuFence(std::string_view api, u64 tick, std::string_view result) {
    GpuBreadcrumb breadcrumb;
    breadcrumb.kind = GpuBreadcrumbKind::Fence;
    breadcrumb.tick = tick;
    CopyGpuToken(breadcrumb.api, api);
    CopyGpuToken(breadcrumb.result, result);
    PushGpuBreadcrumb(breadcrumb);
}

void RecordGpuAllocation(std::string_view api, std::string_view result, u64 bytes) {
    GpuBreadcrumb breadcrumb;
    breadcrumb.kind = GpuBreadcrumbKind::Allocation;
    breadcrumb.size_bytes = bytes;
    CopyGpuToken(breadcrumb.api, api);
    CopyGpuToken(breadcrumb.result, result);
    PushGpuBreadcrumb(breadcrumb);
}

void RecordGpuPipeline(std::string_view api, u64 hash, std::string_view result) {
    GpuBreadcrumb breadcrumb;
    breadcrumb.kind = GpuBreadcrumbKind::Pipeline;
    breadcrumb.hash = hash;
    CopyGpuToken(breadcrumb.api, api);
    CopyGpuToken(breadcrumb.result, result);
    PushGpuBreadcrumb(breadcrumb);
}

void RecordGpuVram(u64 used_bytes, u64 budget_bytes, std::string_view result) {
    GpuBreadcrumb breadcrumb;
    breadcrumb.kind = GpuBreadcrumbKind::Vram;
    breadcrumb.size_bytes = used_bytes;
    breadcrumb.budget_bytes = budget_bytes;
    CopyGpuToken(breadcrumb.api, "vram");
    CopyGpuToken(breadcrumb.result, result);
    PushGpuBreadcrumb(breadcrumb);
}

std::vector<GpuBreadcrumb> RecentGpuBreadcrumbs() {
    std::unique_lock lock{gpu_mutex, std::try_to_lock};
    if (!lock.owns_lock()) {
        return {};
    }
    const u64 count = std::min<u64>(gpu_total, MaxGpuBreadcrumbs);
    std::vector<GpuBreadcrumb> breadcrumbs;
    breadcrumbs.reserve(static_cast<size_t>(count));
    for (u64 i = gpu_total - count; i < gpu_total; ++i) {
        breadcrumbs.push_back(gpu_ring[i % MaxGpuBreadcrumbs]);
    }
    return breadcrumbs;
}

void RecordApiFailure(std::string_view api, std::string_view result, u64 allocation_bytes) {
    if (!CrashRecord::IsEnabled()) {
        return;
    }
    std::unique_lock lock{gpu_mutex, std::try_to_lock};
    if (!lock.owns_lock()) {
        return;
    }
    last_api_failure = {};
    last_api_failure.allocation_bytes = allocation_bytes;
    CopyGpuToken(last_api_failure.api, api);
    CopyGpuToken(last_api_failure.result, result);
    has_api_failure = true;
}

std::optional<ApiFailure> LastApiFailure() {
    std::unique_lock lock{gpu_mutex, std::try_to_lock};
    if (!lock.owns_lock() || !has_api_failure) {
        return std::nullopt;
    }
    return last_api_failure;
}

}
