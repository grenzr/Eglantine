// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <mutex>
#include <optional>
#include <string_view>
#include <vector>

#include "common/common_types.h"

namespace Common::CrashDiagnostics {

constexpr size_t MaxIpcCalls = 24;
constexpr size_t MaxServiceLength = 64;
constexpr size_t MaxFunctionLength = 96;
constexpr size_t MaxGpuBreadcrumbs = 24;
constexpr size_t MaxGpuApiLength = 64;

enum class GpuBreadcrumbKind : u8 {
    Submit = 1,
    Fence,
    Allocation,
    Pipeline,
    Vram,
};

const char* GpuBreadcrumbKindName(GpuBreadcrumbKind kind);
bool GpuBreadcrumbKindFromName(std::string_view name, GpuBreadcrumbKind& kind);

struct IpcCall {
    u32 at_s{};
    u32 command{};
    u32 result{};
    std::array<char, MaxServiceLength + 1> service{};
    std::array<char, MaxFunctionLength + 1> function{};
};

struct GpuBreadcrumb {
    u32 at_s{};
    GpuBreadcrumbKind kind{GpuBreadcrumbKind::Submit};
    u64 hash{};
    u64 size_bytes{};
    u64 budget_bytes{};
    u64 tick{};
    std::array<char, MaxGpuApiLength + 1> api{};
    std::array<char, MaxGpuApiLength + 1> result{};
};

struct ApiFailure {
    u64 allocation_bytes{};
    std::array<char, MaxGpuApiLength + 1> api{};
    std::array<char, MaxGpuApiLength + 1> result{};
};

void Reset();
void RecordIpcCall(std::string_view service, std::string_view function, u32 command,
                   u32 result);
std::vector<IpcCall> RecentIpcCalls();
void RecordGpuSubmit(u64 tick, std::string_view result);
void RecordGpuFence(std::string_view api, u64 tick, std::string_view result);
void RecordGpuAllocation(std::string_view api, std::string_view result, u64 bytes);
void RecordGpuPipeline(std::string_view api, u64 hash, std::string_view result);
void RecordGpuVram(u64 used_bytes, u64 budget_bytes, std::string_view result);
std::vector<GpuBreadcrumb> RecentGpuBreadcrumbs();
void RecordApiFailure(std::string_view api, std::string_view result, u64 allocation_bytes);
std::optional<ApiFailure> LastApiFailure();

}
