// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <chrono>
#include <utility>
#include <vector>

#include <windows.h>
#include <winternl.h>

#include <d3dkmthk.h>

#include "common/windows/gpu_load.h"

namespace Common::Windows {

namespace {

constexpr u64 NANOSECONDS_PER_UNIT = 100;
constexpr u32 MAX_ADAPTERS = 16;

double Percent(u64 part_ns, u64 elapsed_ns) noexcept {
    return elapsed_ns == 0
               ? 0.0
               : std::min(100.0, 100.0 * static_cast<double>(part_ns) / static_cast<double>(elapsed_ns));
}

u64 Growth(u64 before, u64 after) noexcept {
    return after > before ? after - before : 0;
}

}

double GpuLoad::ProcessPercent(GpuEngine engine) const noexcept {
    return Percent(engines[static_cast<size_t>(engine)].process_ns, elapsed_ns);
}

double GpuLoad::OtherPercent(GpuEngine engine) const noexcept {
    return Percent(engines[static_cast<size_t>(engine)].other_ns, elapsed_ns);
}

void GpuLoad::Add(const GpuLoad& load) noexcept {
    elapsed_ns += load.elapsed_ns;
    for (size_t i = 0; i < GPU_ENGINES; ++i) {
        engines[i].process_ns += load.engines[i].process_ns;
        engines[i].other_ns += load.engines[i].other_ns;
    }
    clock_mhz = load.clock_mhz;
    max_clock_mhz = load.max_clock_mhz;
}

GpuLoad BusiestGpuEngines(std::span<const GpuEngineTime> before,
                          std::span<const GpuEngineTime> after, u64 elapsed_ns) {
    GpuLoad load{};
    load.elapsed_ns = elapsed_ns;
    for (size_t i = 0; i < std::min(before.size(), after.size()); ++i) {
        const u64 process = Growth(before[i].process_ns, after[i].process_ns);
        const u64 system = std::max(process, Growth(before[i].system_ns, after[i].system_ns));
        GpuLoad::Share& share = load.engines[static_cast<size_t>(after[i].engine)];
        if (system > share.process_ns + share.other_ns) {
            share = {.process_ns = process, .other_ns = system - process};
        }
    }
    return load;
}

struct GpuLoadSampler::Impl {
    struct Adapter {
        D3DKMT_HANDLE handle{};
        LUID luid{};
        std::vector<GpuEngineTime> engines;
    };

    HMODULE gdi{};
    PFND3DKMT_QUERYSTATISTICS query_statistics{};
    PFND3DKMT_QUERYADAPTERINFO query_adapter{};
    PFND3DKMT_CLOSEADAPTER close_adapter{};
    std::vector<Adapter> adapters;
    std::chrono::steady_clock::time_point last{};
    bool started{};

    Impl() {
        gdi = LoadLibraryExW(L"gdi32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!gdi) {
            return;
        }
        const auto load = [this]<typename T>(T& function, const char* name) {
            function = reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(gdi, name)));
        };
        PFND3DKMT_ENUMADAPTERS2 enumerate{};
        load(enumerate, "D3DKMTEnumAdapters2");
        load(query_statistics, "D3DKMTQueryStatistics");
        load(query_adapter, "D3DKMTQueryAdapterInfo");
        load(close_adapter, "D3DKMTCloseAdapter");
        if (!enumerate || !query_statistics || !query_adapter || !close_adapter) {
            return;
        }
        std::array<D3DKMT_ADAPTERINFO, MAX_ADAPTERS> infos{};
        D3DKMT_ENUMADAPTERS2 list{};
        list.NumAdapters = MAX_ADAPTERS;
        list.pAdapters = infos.data();
        if (enumerate(&list) < 0) {
            return;
        }
        for (u32 i = 0; i < std::min<u32>(list.NumAdapters, MAX_ADAPTERS); ++i) {
            D3DKMT_QUERYSTATISTICS query{};
            query.Type = D3DKMT_QUERYSTATISTICS_ADAPTER;
            query.AdapterLuid = infos[i].AdapterLuid;
            const bool known = query_statistics(&query) >= 0;
            adapters.push_back({.handle = infos[i].hAdapter, .luid = infos[i].AdapterLuid,
                                .engines = {}});
            if (known) {
                std::vector<GpuEngineTime>& engines = adapters.back().engines;
                engines.resize(query.QueryResult.AdapterInformation.NodeCount);
                for (u32 node = 0; node < engines.size(); ++node) {
                    engines[node].engine = EngineOf(infos[i].hAdapter, node);
                }
            }
        }
    }

    ~Impl() {
        for (const Adapter& adapter : adapters) {
            const D3DKMT_CLOSEADAPTER close{.hAdapter = adapter.handle};
            close_adapter(&close);
        }
        if (gdi) {
            FreeLibrary(gdi);
        }
    }

    [[nodiscard]] GpuEngine EngineOf(D3DKMT_HANDLE adapter, u32 node) const {
        D3DKMT_NODEMETADATA data{};
        data.NodeOrdinalAndAdapterIndex = node;
        D3DKMT_QUERYADAPTERINFO query{};
        query.hAdapter = adapter;
        query.Type = KMTQAITYPE_NODEMETADATA;
        query.pPrivateDriverData = &data;
        query.PrivateDriverDataSize = sizeof(data);
        if (query_adapter(&query) < 0) {
            return GpuEngine::Compute;
        }
        switch (data.NodeData.EngineType) {
        case DXGK_ENGINE_TYPE_3D:
            return GpuEngine::Graphics;
        case DXGK_ENGINE_TYPE_COPY:
            return GpuEngine::Copy;
        case DXGK_ENGINE_TYPE_VIDEO_DECODE:
        case DXGK_ENGINE_TYPE_VIDEO_ENCODE:
        case DXGK_ENGINE_TYPE_VIDEO_PROCESSING:
            return GpuEngine::Video;
        default:
            return GpuEngine::Compute;
        }
    }

    [[nodiscard]] std::vector<GpuEngineTime> Read(const Adapter& adapter) const {
        std::vector<GpuEngineTime> engines = adapter.engines;
        for (u32 node = 0; node < engines.size(); ++node) {
            D3DKMT_QUERYSTATISTICS query{};
            query.Type = D3DKMT_QUERYSTATISTICS_NODE;
            query.AdapterLuid = adapter.luid;
            query.QueryNode.NodeId = node;
            if (query_statistics(&query) >= 0) {
                engines[node].system_ns =
                    static_cast<u64>(query.QueryResult.NodeInformation.GlobalInformation
                                         .RunningTime.QuadPart) *
                    NANOSECONDS_PER_UNIT;
            }
            query = {};
            query.Type = D3DKMT_QUERYSTATISTICS_PROCESS_NODE;
            query.AdapterLuid = adapter.luid;
            query.hProcess = GetCurrentProcess();
            query.QueryProcessNode.NodeId = node;
            if (query_statistics(&query) >= 0) {
                engines[node].process_ns =
                    static_cast<u64>(
                        query.QueryResult.ProcessNodeInformation.RunningTime.QuadPart) *
                    NANOSECONDS_PER_UNIT;
            }
        }
        return engines;
    }

    void ReadClock(const Adapter& adapter, GpuLoad& load) const {
        D3DKMT_NODE_PERFDATA data{};
        D3DKMT_QUERYADAPTERINFO query{};
        query.hAdapter = adapter.handle;
        query.Type = KMTQAITYPE_NODEPERFDATA;
        query.pPrivateDriverData = &data;
        query.PrivateDriverDataSize = sizeof(data);
        if (query_adapter(&query) >= 0) {
            load.clock_mhz = static_cast<u32>(data.Frequency / 1'000'000);
            load.max_clock_mhz = static_cast<u32>(data.MaxFrequency / 1'000'000);
        }
    }
};

GpuLoadSampler::GpuLoadSampler() : impl{std::make_unique<Impl>()} {}

GpuLoadSampler::~GpuLoadSampler() = default;

std::optional<GpuLoad> GpuLoadSampler::Sample() {
    const auto now = std::chrono::steady_clock::now();
    const u64 elapsed = static_cast<u64>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now - std::exchange(impl->last, now))
            .count());
    std::optional<GpuLoad> result;
    u64 most = 0;
    const Impl::Adapter* chosen = nullptr;
    for (Impl::Adapter& adapter : impl->adapters) {
        std::vector<GpuEngineTime> engines = impl->Read(adapter);
        const GpuLoad load = BusiestGpuEngines(adapter.engines, engines, elapsed);
        u64 process = 0;
        for (const GpuLoad::Share& share : load.engines) {
            process += share.process_ns;
        }
        adapter.engines = std::move(engines);
        if (process > most) {
            most = process;
            result = load;
            chosen = &adapter;
        }
    }
    if (!std::exchange(impl->started, true) || !result) {
        return std::nullopt;
    }
    impl->ReadClock(*chosen, *result);
    return result;
}

}
