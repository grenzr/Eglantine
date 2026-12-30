// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <vector>
#include <catch2/catch_test_macros.hpp>

#include "video_core/buffer_cache/uniform_stream_reuse.h"

namespace {
void Check(bool condition, const char* message) {
    INFO(message);
    REQUIRE(condition);
}

struct Memory {
    std::array<u8, 8192> bytes{};
    void ReadBlockUnsafe(u64 address, void* destination, u32 size) {
        Check(address + size <= bytes.size(), "read outside guest memory");
        std::memcpy(destination, bytes.data() + address, size);
    }
};

struct PointerMemory {
    std::array<u8, 8192> bytes{};
    mutable u32 pointer_lookups{};
    template <typename T>
    const T* GetPointer(u64 address) const {
        ++pointer_lookups;
        return reinterpret_cast<const T*>(bytes.data() + address);
    }
    void ReadBlockUnsafe(u64, void*, u32) {
        Check(false, "mapped uniform fell back to a block read");
    }
};

struct Runtime {
    struct StreamUniformRef {
        size_t allocation;
    };
    std::vector<std::vector<u8>> allocations;
    StreamUniformRef last{}, bound{};
    u32 bound_size{};
    u64 tick{1};
    u64 CurrentTick() const {
        return tick;
    }
    StreamUniformRef LastStreamUniformRef() const {
        return last;
    }
    std::span<u8> BindMappedUniformBuffer(size_t, u32, u32 size) {
        allocations.emplace_back(size);
        last = bound = StreamUniformRef{allocations.size() - 1};
        bound_size = size;
        return allocations.back();
    }
    void RebindStreamUniform(StreamUniformRef ref, u32 size) {
        Check(ref.allocation < allocations.size(), "reused a recycled allocation");
        Check(allocations[ref.allocation].size() >= size, "reused too small an allocation");
        bound = ref;
        bound_size = size;
    }
    void NextTick() {
        ++tick;
        allocations.clear();
    }
};

template <class RuntimeType, class MemoryType>
void CheckBound(const RuntimeType& runtime, const MemoryType& memory, u64 address, u32 size) {
    const auto& bytes = runtime.allocations.at(runtime.bound.allocation);
    Check(runtime.bound_size == size && bytes.size() >= size &&
              std::memcmp(bytes.data(), memory.bytes.data() + address, size) == 0,
          "bound uniform data differs from guest memory");
}
}

TEST_CASE("Uniform streaming checks the current mapping during cooldown",
          "[video_core][uniform_stream]") {
    struct MappedMemory : Memory {
        bool contiguous{true};
        u32 reads{};

        const u8* GetSpan(u64 address, u32 size) const {
            return contiguous && address + size <= bytes.size() ? bytes.data() + address : nullptr;
        }
        void ReadBlockUnsafe(u64 address, void* destination, u32 size) {
            ++reads;
            Memory::ReadBlockUnsafe(address, destination, size);
        }
    } memory;
    Runtime runtime;
    VideoCommon::ResetUniformStreamReuse<Runtime>();
    for (u8 value = 1; value <= 5; ++value) {
        memory.contiguous = value != 4;
        memory.bytes[4096] = value;
        REQUIRE(VideoCommon::BindSmallUniformReusing(runtime, memory, 0, 0, 0, 4080, 64));
        CheckBound(runtime, memory, 4080, 64);
        REQUIRE(memory.reads == (value < 4 ? 0U : 1U));
    }
    VideoCommon::ResetUniformStreamReuse<Runtime>();
}

TEST_CASE("Uniform stream reuse preserves data through mutation and session resets",
          "[video_core]") {
    using VideoCommon::BindSmallComputeUniformReusing;
    using VideoCommon::BindSmallUniformReusing;
    Memory memory;
    Runtime runtime;
    VideoCommon::ResetUniformStreamReuse<Runtime>();
    auto bind = [&](size_t stage, u32 slot, u64 address, u32 size) {
        Check(BindSmallUniformReusing(runtime, memory, stage, slot, slot, address, size),
              "valid small uniform rejected");
        CheckBound(runtime, memory, address, size);
    };
    bind(0, 0, 0, 64);
    bind(0, 0, 0, 64);
    Check(runtime.allocations.size() == 1, "identical bytes were copied twice");
    Check(BindSmallComputeUniformReusing(runtime, memory, 0, 0, 0, 64),
          "valid compute uniform rejected");
    Check(runtime.allocations.size() == 2, "compute slot shared graphics allocation");
    Check(BindSmallComputeUniformReusing(runtime, memory, 0, 0, 0, 64),
          "valid compute uniform rejected on repeat");
    Check(runtime.allocations.size() == 2, "identical compute bytes were copied twice");
    VideoCommon::ResetUniformStreamReuse<Runtime>();
    runtime.allocations.clear();
    bind(0, 0, 0, 64);
    bind(0, 0, 0, 64);
    Check(runtime.allocations.size() == 1, "identical bytes were copied twice");
    memory.bytes[7] = 23;
    bind(0, 0, 0, 64);
    Check(runtime.allocations.size() == 2, "changed bytes reused stale data");
    bind(0, 1, 0, 64);
    bind(1, 0, 0, 64);
    Check(runtime.allocations.size() == 4, "stage or slot shared the wrong allocation");
    runtime.NextTick();
    bind(0, 0, 0, 64);
    Check(runtime.allocations.size() == 1, "a new command buffer reused an old allocation");
    VideoCommon::ResetUniformStreamReuse<Runtime>();
    bind(0, 0, 0, 64);
    Check(runtime.allocations.size() == 2, "session reset retained an old allocation");
    bind(4, 17, 0, 4096);
    const auto before = runtime.allocations.size();
    for (auto [stage, slot, size] :
         {std::array<u32, 3>{5, 0, 64}, {0, 18, 64}, {0, 0, 0}, {0, 0, 32769}}) {
        Check(!BindSmallUniformReusing(runtime, memory, stage, slot, slot, 0, size),
              "invalid uniform range did not use the fallback");
    }
    Check(runtime.allocations.size() == before, "fallback allocated stream memory");
    Check(BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 4097),
          "a uniform larger than 4 KiB was rejected");

    u32 random = 17;
    for (u32 index = 0; index < 10000; ++index) {
        random = random * 1664525U + 1013904223U;
        if (index % 37 == 0)
            runtime.NextTick();
        if (index % 503 == 0)
            VideoCommon::ResetUniformStreamReuse<Runtime>();
        const u32 size = 1 + random % 4096;
        const u64 address = (random >> 12) % (memory.bytes.size() - 4096);
        if (index % 3 == 0)
            memory.bytes[address + random % size] ^= u8{0x5a};
        const size_t stage = (random >> 20) % 5;
        const u32 slot = (random >> 24) % 18;
        bind(stage, slot, address, size);
        bind(stage, slot, address, size);
    }
}

TEST_CASE("Uniform stream reuse spans alive submissions and invalidates recycled ranges",
          "[video_core][uniform_stream]") {
    struct AliveRuntime {
        struct StreamUniformRef {
            size_t allocation;
            u64 epoch;
        };
        std::vector<std::vector<u8>> allocations;
        std::vector<u64> epochs;
        StreamUniformRef last{};
        StreamUniformRef bound{};
        u32 bound_size{};
        u64 tick{1};
        u64 CurrentTick() const {
            return tick;
        }
        StreamUniformRef LastStreamUniformRef() const {
            return last;
        }
        std::span<u8> BindMappedUniformBuffer(size_t, u32, u32 size) {
            allocations.emplace_back(size);
            epochs.push_back(epochs.empty() ? 1 : epochs.back() + 1);
            last = {allocations.size() - 1, epochs.back()};
            bound = last;
            bound_size = size;
            return allocations.back();
        }
        void RebindStreamUniform(StreamUniformRef ref, u32 size) {
            Check(ref.allocation < allocations.size(), "reused a recycled allocation");
            Check(epochs[ref.allocation] == ref.epoch, "reused an invalidated range");
            Check(allocations[ref.allocation].size() >= size, "reused too small an allocation");
            bound = ref;
            bound_size = size;
        }
        bool IsStreamUniformAlive(StreamUniformRef ref) const {
            return ref.allocation < epochs.size() && epochs[ref.allocation] == ref.epoch;
        }
        void NextTick() {
            ++tick;
        }
        void Invalidate() {
            for (u64& epoch : epochs) {
                ++epoch;
            }
        }
    };
    using VideoCommon::BindSmallUniformReusing;
    Memory memory;
    AliveRuntime runtime;
    VideoCommon::ResetUniformStreamReuse<AliveRuntime>();
    for (u32 i = 0; i < 32; ++i) {
        memory.bytes[i] = static_cast<u8>(i * 3 + 1);
    }
    REQUIRE(BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 32));
    runtime.NextTick();
    REQUIRE(BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 32));
    CHECK(runtime.allocations.size() == 1);
    CheckBound(runtime, memory, 0, 32);
    memory.bytes[17] ^= 0x5a;
    REQUIRE(BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 32));
    CHECK(runtime.allocations.size() == 2);
    CheckBound(runtime, memory, 0, 32);
    runtime.NextTick();
    runtime.Invalidate();
    REQUIRE(BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 32));
    CHECK(runtime.allocations.size() == 3);
    CheckBound(runtime, memory, 0, 32);
    VideoCommon::ResetUniformStreamReuse<AliveRuntime>();
}

TEST_CASE("Uniform stream same-tick reuse skips range liveness queries",
          "[video_core][uniform_stream]") {
    struct TickRuntime {
        struct StreamUniformRef {
            size_t allocation;
        };
        std::vector<std::vector<u8>> allocations;
        StreamUniformRef last{}, bound{};
        u64 tick{7};
        mutable u32 alive_queries{};
        u64 CurrentTick() const {
            return tick;
        }
        StreamUniformRef LastStreamUniformRef() const {
            return last;
        }
        std::span<u8> BindMappedUniformBuffer(size_t, u32, u32 size) {
            allocations.emplace_back(size);
            last = bound = StreamUniformRef{allocations.size() - 1};
            return allocations.back();
        }
        void RebindStreamUniform(StreamUniformRef ref, u32 size) {
            Check(ref.allocation < allocations.size(), "reused a recycled allocation");
            Check(allocations[ref.allocation].size() == size, "reused wrong allocation size");
            bound = ref;
        }
        bool IsStreamUniformAlive(StreamUniformRef ref) const {
            ++alive_queries;
            return ref.allocation < allocations.size();
        }
        void NextTick() {
            ++tick;
        }
    };
    using VideoCommon::BindSmallUniformReusing;
    Memory memory;
    TickRuntime runtime;
    VideoCommon::ResetUniformStreamReuse<TickRuntime>();
    REQUIRE(BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 32));
    REQUIRE(runtime.alive_queries == 0);
    REQUIRE(BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 32));
    REQUIRE(runtime.alive_queries == 0);
    runtime.NextTick();
    REQUIRE(BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 32));
    REQUIRE(runtime.alive_queries == 1);
    VideoCommon::ResetUniformStreamReuse<TickRuntime>();
}

TEST_CASE("Uniform stream small byte helpers cover short and long lengths",
          "[video_core][uniform_stream]") {
    std::array<u8, 4096> a{};
    std::array<u8, 4096> b{};
    std::array<u8, 4096> out{};
    for (u32 i = 0; i < a.size(); ++i) {
        a[i] = static_cast<u8>(i * 37 + 11);
        b[i] = a[i];
    }
    for (u32 size : {0U, 1U, 3U, 4U, 7U, 8U, 15U, 16U, 17U, 31U, 32U, 33U, 64U, 511U, 512U,
                     513U, 1024U, 4096U}) {
        INFO(size);
        REQUIRE(VideoCommon::SmallBytesEqual(a.data(), b.data(), size));
        VideoCommon::SmallBytesCopy(out.data(), a.data(), size);
        REQUIRE(VideoCommon::SmallBytesEqual(out.data(), a.data(), size));
        if (size != 0) {
            b[size - 1] ^= 1;
            CHECK_FALSE(VideoCommon::SmallBytesEqual(a.data(), b.data(), size));
            b[size - 1] ^= 1;
        }
    }
}

TEST_CASE("Uniform stream host pointer cache tracks guest bytes without re-resolving",
          "[video_core][uniform_stream]") {
    struct CachedMemory : Memory {
        u32 lookups{};
        const u8* GetSpan(u64 address, u32 size) {
            ++lookups;
            return address + size <= bytes.size() ? bytes.data() + address : nullptr;
        }
    };
    struct HostRuntime : Runtime {};
    CachedMemory memory;
    HostRuntime runtime;
    VideoCommon::ResetUniformStreamReuse<HostRuntime>();
    for (u32 i = 0; i < 64; ++i) {
        memory.bytes[64 + i] = static_cast<u8>(i);
    }
    const u64 serial = 0x1234;
    REQUIRE(VideoCommon::BindSmallUniformReusing(runtime, memory, 0, 0, 0, 64, 64, serial));
    REQUIRE(VideoCommon::BindSmallUniformReusing(runtime, memory, 0, 0, 0, 64, 64, serial));
    CHECK(memory.lookups == 1);
    memory.bytes[64 + 5] ^= 0xff;
    REQUIRE(VideoCommon::BindSmallUniformReusing(runtime, memory, 0, 0, 0, 64, 64, serial));
    CHECK(memory.lookups == 1);
    CheckBound(runtime, memory, 64, 64);
    VideoCommon::ResetUniformStreamReuse<HostRuntime>();
}

TEST_CASE("Uniform stream reuse accepts a larger allocation prefix",
          "[video_core][uniform_stream]") {
    Memory memory;
    Runtime runtime;
    VideoCommon::ResetUniformStreamReuse<Runtime>();
    for (u32 i = 0; i < 64; ++i) {
        memory.bytes[i] = static_cast<u8>(i * 5 + 3);
    }
    REQUIRE(VideoCommon::BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 64));
    const auto allocations = runtime.allocations.size();
    REQUIRE(VideoCommon::BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 32));
    CHECK(runtime.allocations.size() == allocations);
    CheckBound(runtime, memory, 0, 32);
    VideoCommon::ResetUniformStreamReuse<Runtime>();
}

TEST_CASE("Uniform stream direct pointer resolution prefers mapped pages",
          "[video_core][uniform_stream]") {
    PointerMemory memory;
    Runtime runtime;
    VideoCommon::ResetUniformStreamReuse<Runtime>();
    for (u32 i = 0; i < 64; ++i) {
        memory.bytes[i] = static_cast<u8>(i);
    }
    const u64 serial = 0x55aa;
    REQUIRE(VideoCommon::BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 64, serial));
    REQUIRE(VideoCommon::BindSmallUniformReusing(runtime, memory, 0, 0, 0, 0, 64, serial));
    CHECK(memory.pointer_lookups == 1);
    CheckBound(runtime, memory, 0, 64);
    VideoCommon::ResetUniformStreamReuse<Runtime>();
}
