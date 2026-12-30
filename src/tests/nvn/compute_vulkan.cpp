// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later


#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "common/diag_request.h"
#include "common/frame_stats.h"
#include "common/game_presets.h"
#include "common/literals.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "shader_recompiler/program_header.h"
#include "video_core/nvn/guest_memory.h"
#include "video_core/nvn/nvn_types.h"
#include "video_core/nvn/record.h"
#include "video_core/nvn/shader/nvn_program_map.h"
#include "video_core/nvn/sink.h"
#include "video_core/nvn/state_layouts.h"
#include "video_core/shader_notify.h"
#include "video_core/textures/decoders.h"
#include "video_core/renderer_vulkan/nvn/nvn_bc_encode.h"
#include "video_core/renderer_vulkan/nvn/nvn_context.h"
#include "video_core/renderer_vulkan/nvn/nvn_counters.h"
#include "video_core/renderer_vulkan/nvn/nvn_debug.h"
#include "video_core/renderer_vulkan/nvn/nvn_draw.h"
#include "video_core/renderer_vulkan/nvn/nvn_sparse_layout.h"
#include "video_core/renderer_vulkan/nvn/nvn_texture_layout.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_instance.h"
#include "video_core/vulkan_common/vulkan_library.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"
#include "tests/nvn/vulkan_fixture.h"

namespace {

namespace VC = VideoCommon::Nvn;
using namespace Common::Literals;
using namespace std::chrono_literals;
using NvnTest::HeadlessVulkan;
using NvnTest::MakeHeadlessVulkan;

class FakeMemory final : public VC::GuestMemory {
public:
    u8* Add(u64 va, size_t size, size_t alignment = 4096) {
        Region region;
        region.base = va;
        region.size = size;
        region.raw.resize(size + alignment);
        const auto raw = reinterpret_cast<uintptr_t>(region.raw.data());
        region.data = reinterpret_cast<u8*>((raw + alignment - 1) / alignment * alignment);
        std::memset(region.data, 0, size);
        regions.push_back(std::move(region));
        return regions.back().data;
    }
    void Alias(u64 va, u8* data, size_t size) {
        Region region;
        region.base = va;
        region.size = size;
        region.data = data;
        regions.push_back(std::move(region));
    }
    bool Read(u64 va, void* dst, size_t size) override {
        auto* out = static_cast<u8*>(dst);
        while (size != 0) {
            const size_t chunk = Chunk(va, size);
            const u8* source = chunk ? Find(va, chunk) : nullptr;
            if (!source) {
                return false;
            }
            std::memcpy(out, source, chunk);
            out += chunk;
            va += chunk;
            size -= chunk;
        }
        return true;
    }
    bool Write(u64 va, const void* src, size_t size) override {
        const auto* in = static_cast<const u8*>(src);
        while (size != 0) {
            const size_t chunk = Chunk(va, size);
            u8* target = chunk ? Find(va, chunk) : nullptr;
            if (!target) {
                return false;
            }
            std::memcpy(target, in, chunk);
            in += chunk;
            va += chunk;
            size -= chunk;
        }
        return true;
    }
    u8* Pointer(u64 va) override {
        return Find(va, 1);
    }

    u64 Track(u64 va, u64 size) override {
        if (!tracking) {
            return 0;
        }
        static_cast<void>(va);
        static_cast<void>(size);
        trackers.emplace_back();
        return trackers.size();
    }
    void Untrack(u64 id) override {
        trackers.at(id - 1) = {};
    }
    void Arm(u64 id, u64 va, u64 size) override {
        Tracker& t = trackers.at(id - 1);
        for (u64 page = va >> 12; page < (va + size + 0xFFF) >> 12; ++page) {
            t.armed.insert(page);
            t.dirty.erase(page);
        }
    }
    void TakeWritten(u64 id, u64 va, u64 size, std::vector<std::pair<u64, u64>>& runs) override {
        Tracker& t = trackers.at(id - 1);
        for (u64 page = va >> 12; page < (va + size + 0xFFF) >> 12; ++page) {
            if (t.dirty.erase(page) == 0) {
                continue;
            }
            if (!runs.empty() && runs.back().second == page << 12) {
                runs.back().second += 0x1000;
            } else {
                runs.emplace_back(page << 12, (page + 1) << 12);
            }
        }
    }
    bool SupportsDisarmWritten() const override {
        return true;
    }
    void DisarmWritten(u64 id, u64 va, u64 size,
                       std::vector<std::pair<u64, u64>>& runs) override {
        Tracker& t = trackers.at(id - 1);
        const size_t first = runs.size();
        TakeWritten(id, va, size, runs);
        for (size_t i = first; i < runs.size(); ++i) {
            const auto [begin, end] = runs[i];
            for (u64 page = begin >> 12; page < end >> 12; ++page) {
                t.armed.erase(page);
                ++disarmed_pages;
            }
        }
        if (auto after_disarm = std::exchange(after_disarm_written, {})) {
            after_disarm();
        }
    }
    u64 disarmed_pages{};
    std::function<void()> after_disarm_written;
    std::shared_ptr<const std::atomic<u64>> WriteEpoch(u64 id) override {
        return trackers.at(id - 1).epoch;
    }
    bool AnyWritten(u64 id, u64 va, u64 size) override {
        const Tracker& t = trackers.at(id - 1);
        for (u64 page = va >> 12; page < (va + size + 0xFFF) >> 12; ++page) {
            if (t.dirty.contains(page)) {
                return true;
            }
        }
        return false;
    }
    void CpuWrite(u64 va, const void* src, size_t size) {
        REQUIRE(Write(va, src, size));
        for (Tracker& t : trackers) {
            for (u64 page = va >> 12; page < (va + size + 0xFFF) >> 12; ++page) {
                if (t.armed.contains(page) && t.dirty.insert(page).second) {
                    t.epoch->fetch_add(1, std::memory_order_release);
                }
            }
        }
    }
    bool tracking{true};

private:
    struct Tracker {
        std::set<u64> armed;
        std::set<u64> dirty;
        std::shared_ptr<std::atomic<u64>> epoch{std::make_shared<std::atomic<u64>>(0)};
    };
    std::vector<Tracker> trackers;

    size_t Chunk(u64 va, size_t size) const {
        for (const Region& region : regions) {
            if (va >= region.base && va - region.base < region.size) {
                return (std::min)(size, static_cast<size_t>(region.size - (va - region.base)));
            }
        }
        return 0;
    }
    struct Region {
        u64 base{};
        size_t size{};
        std::vector<u8> raw;
        u8* data{};
    };
    u8* Find(u64 va, size_t size) {
        for (Region& region : regions) {
            if (va >= region.base && va - region.base <= region.size &&
                size <= region.size - (va - region.base)) {
                return region.data + (va - region.base);
            }
        }
        return nullptr;
    }
    std::vector<Region> regions;
};


template <typename T>
void Push(std::vector<u64>& list, VC::Op op, const T& payload,
          std::span<const u8> extra = {}, u16 flags = 0) {
    const size_t bytes = sizeof(VC::RecordHeader) + sizeof(T) + extra.size();
    const size_t words = (bytes + 7) / 8;
    const size_t at = list.size();
    list.resize(at + words, 0);
    auto* header = reinterpret_cast<VC::RecordHeader*>(&list[at]);
    header->op = static_cast<u16>(op);
    header->flags = flags;
    header->size = static_cast<u32>(words * 8);
    auto* bytes_out = reinterpret_cast<u8*>(&list[at]) + sizeof(VC::RecordHeader);
    std::memcpy(bytes_out, &payload, sizeof(T));
    if (!extra.empty()) {
        std::memcpy(bytes_out + sizeof(T), extra.data(), extra.size());
    }
}

void PushEnd(std::vector<u64>& list) {
    list.push_back(0);
    auto* header = reinterpret_cast<VC::RecordHeader*>(&list.back());
    header->op = static_cast<u16>(VC::Op::End);
    header->size = 8;
}


struct Inst {
    u32 w[4];
};

constexpr u32 Sched = 0x000fe200;
constexpr Inst S2R(u32 rd, u32 special) {
    return {{0x00007919 | (rd << 16), 0, special << 8, 0x000e2200}};
}
constexpr Inst MovC0(u32 rd, u32 byte_offset) {
    return {{0xff007624 | (rd << 16), byte_offset << 6, 0x078e00ff, Sched}};
}
constexpr Inst MulImm(u32 rd, u32 ra, u32 imm) {
    return {{0x00007824 | (rd << 16) | (ra << 24), imm, 0x078e02ff, Sched}};
}
constexpr Inst Add(u32 rd, u32 ra, u32 rb) {
    return {{0x00007210 | (rd << 16) | (ra << 24), rb, 0x07ffe0ff, Sched}};
}
constexpr Inst AddImm(u32 rd, u32 ra, u32 imm) {
    return {{0x00007810 | (rd << 16) | (ra << 24), imm, 0x07ffe0ff, Sched}};
}
constexpr Inst Stg(u32 ra, u32 rs) {
    return {{0x00007386 | (ra << 24), rs, 0x0010a900, Sched}};
}
constexpr Inst Exit{{0x0000794d, 0, 0x03800000, 0x000fea00}};

constexpr u32 SR_CTAID_X = 0x25;

void Put32(std::vector<u8>& bytes, size_t offset, u32 value) {
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
}

struct Counts {
    u32 push_words{};
    u32 uniform{};
    u32 storage{};
    u32 textures{};
    u32 images{};
};

VC::ProgramDesc MakeProgram(u64 serial, std::span<const Inst> program, Counts counts) {
    const u32 inst_bytes = static_cast<u32>(program.size() * sizeof(Inst));
    const u32 c1_offset = (inst_bytes + 0xff) / 0x100 * 0x100;
    std::vector<u8> control(0x100, 0);
    Put32(control, 0, VC::ControlMagic);
    Put32(control, 4, VC::ControlVersion);
    Put32(control, 0x38, inst_bytes);
    Put32(control, 0x40, c1_offset);
    Put32(control, 0x44, c1_offset);
    control[0x4c] = 12;
    control[0x56] = 5;
    Put32(control, 0x58, 1);
    Put32(control, 0x5c, 1);
    Put32(control, 0x60, 1);
    control[0xa9] = static_cast<u8>(counts.push_words);
    control[0xb1] = static_cast<u8>(counts.uniform);
    control[0xb2] = static_cast<u8>(counts.storage);
    control[0xb3] = static_cast<u8>(counts.textures);
    control[0xb6] = static_cast<u8>(counts.images);
    const u32 align = VC::ComputeEntryTableAlign;
    const u32 tables = (0x10 + counts.push_words * 4 + align - 1) / align * align;
    const u32 total = tables + (counts.uniform + counts.storage) * 0x10 +
                      (counts.textures + counts.images) * VC::HandleStride;
    control[0xba] = static_cast<u8>(total);
    control[0xbb] = static_cast<u8>(total >> 8);
    std::vector<u8> code(c1_offset, 0);
    std::memcpy(code.data(), program.data(), inst_bytes);
    VC::ProgramDesc desc{};
    desc.serial = serial;
    desc.control[5] = std::move(control);
    desc.code[5] = std::move(code);
    desc.stage_mask = 1u << 5;
    return desc;
}

constexpr u64 POOL_CPU_CACHED = 4;
constexpr u64 POOL_VA = 0x4000'0000;
constexpr u64 PROGRAM = 100;

void BindCompute(std::vector<u64>& list, u64 program, u64 storage_address, u64 storage_size) {
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = program, .stages = 1u << 5});
    const VC::BufferRange range{storage_address, storage_size};
    Push(list, VC::Op::BindStorageBuffers,
         VC::BindBuffersPayload{.stage = 5, .first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&range), sizeof(range)});
}

VC::Submission MakeSubmission(u64 seq, std::vector<u64> list, std::vector<u64> retained) {
    VC::Submission submission{};
    submission.seq = seq;
    submission.queue = 0;
    submission.lists.push_back(std::move(list));
    submission.retained_serials = std::move(retained);
    return submission;
}

std::array<Inst, 8> FillProgram(u32 storage_entry_offset) {
    return {{S2R(0, SR_CTAID_X), MovC0(2, storage_entry_offset), MovC0(3, storage_entry_offset + 4),
             MulImm(5, 0, 4), Add(2, 2, 5), AddImm(6, 0, 100), Stg(2, 6), Exit}};
}

void RunFill(HeadlessVulkan& vulkan, bool allow_import, bool indirect, u64 skew = 0) {
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    const u64 storage_va = POOL_VA + 0x1000 + skew;
    constexpr u64 ARGS_VA = POOL_VA + 0x2000;
    constexpr u32 GROUPS = 6;
    const u32 args[3] = {GROUPS, 1, 1};
    std::memcpy(data + 0x2000, args, sizeof(args));

    Vulkan::Nvn::Context context(*vulkan.device, vulkan.submit_mutex, nullptr,
                                 {.allow_host_import = allow_import});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    const auto program = FillProgram(0x20);
    context.CreateProgram(MakeProgram(PROGRAM, program, {.uniform = 1, .storage = 1}));

    std::vector<u64> list;
    BindCompute(list, PROGRAM, storage_va, 4096 - skew);
    if (indirect) {
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.indirect = ARGS_VA});
    } else {
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = GROUPS, .y = 1, .z = 1});
    }
    PushEnd(list);
    context.Submit(MakeSubmission(1, std::move(list), {PROGRAM, 1}));
    REQUIRE(context.Wait(1, 60s));

    u32 words[GROUPS + 2];
    for (u64 at = 0; at < skew; ++at) {
        REQUIRE(data[0x1000 + at] == 0xCD);
    }
    std::memcpy(words, data + 0x1000 + skew, sizeof(words));
    for (u32 i = 0; i < GROUPS; ++i) {
        INFO("group " << i);
        REQUIRE(words[i] == 100 + i);
    }
    REQUIRE(words[GROUPS] == 0xCDCDCDCDu);
    const Vulkan::Nvn::ContextStats stats = context.Stats();
    REQUIRE(stats.ops_failed == 0);
    REQUIRE(stats.ops_unsupported == 0);
    std::vector<VC::SinkStat> rows;
    context.CollectStats(rows);
    u64 dispatches = 0;
    u64 skipped = 0;
    for (const VC::SinkStat& row : rows) {
        if (row.reason == "dispatches") {
            dispatches = row.count;
        } else if (row.reason == "dispatches_skipped") {
            skipped = row.count;
        }
    }
    REQUIRE(dispatches == 1);
    REQUIRE(skipped == 0);
}

}

TEST_CASE("NVN compute: a storage buffer bound between 16-byte boundaries is written in place",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const bool allow_import = GENERATE(true, false);
    const u64 skew = GENERATE(u64{4}, u64{8}, u64{12});
    INFO("host import " << allow_import << " skew " << skew);
    RunFill(*vulkan, allow_import, false, skew);
}

TEST_CASE("NVN compute: a dispatch runs its groups against a bound storage buffer",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    SECTION("direct, host import") {
        RunFill(*vulkan, true, false);
    }
    SECTION("direct, mirror") {
        RunFill(*vulkan, false, false);
    }
}

TEST_CASE("NVN compute: an indirect dispatch reads its group counts from memory",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    SECTION("host import") {
        RunFill(*vulkan, true, true);
    }
    SECTION("mirror") {
        RunFill(*vulkan, false, true);
    }
}

TEST_CASE("NVN compute: push constants reach the driver bank", "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    const std::array<Inst, 6> program{{S2R(0, SR_CTAID_X), MovC0(2, 0x30), MovC0(3, 0x34),
                                       MovC0(6, 0x18), Stg(2, 6), Exit}};
    context.CreateProgram(MakeProgram(PROGRAM, program, {.push_words = 4, .uniform = 1, .storage = 1}));

    const u32 push[4] = {11, 22, 33, 44};
    std::vector<u64> list;
    BindCompute(list, PROGRAM, POOL_VA + 0x1000, 256);
    Push(list, VC::Op::PushConstants,
         VC::PushConstantsPayload{.compute = 1, .offset = 0, .size = sizeof(push)},
         {reinterpret_cast<const u8*>(push), sizeof(push)});
    Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
    PushEnd(list);
    context.Submit(MakeSubmission(1, std::move(list), {PROGRAM, 1}));
    REQUIRE(context.Wait(1, 60s));
    u32 value;
    std::memcpy(&value, data + 0x1000, sizeof(value));
    REQUIRE(value == 33);
    REQUIRE(context.Stats().ops_failed == 0);
}

TEST_CASE("NVN compute: the driver bank header holds its size and the group counts",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    const std::array<Inst, 14> program{{MovC0(2, 0x10), MovC0(3, 0x14), MovC0(6, 0x0), Stg(2, 6),
                                        AddImm(2, 2, 4), MovC0(6, 0x4), Stg(2, 6),
                                        AddImm(2, 2, 4), MovC0(6, 0x8), Stg(2, 6),
                                        AddImm(2, 2, 4), MovC0(6, 0xc), Stg(2, 6), Exit}};
    context.CreateProgram(MakeProgram(PROGRAM, program, {.push_words = 0, .uniform = 0, .storage = 1}));

    std::vector<u64> list;
    BindCompute(list, PROGRAM, POOL_VA + 0x1000, 256);
    Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 3, .y = 2, .z = 5});
    PushEnd(list);
    context.Submit(MakeSubmission(1, std::move(list), {PROGRAM, 1}));
    REQUIRE(context.Wait(1, 60s));
    u32 header[4];
    std::memcpy(header, data + 0x1000, sizeof(header));
    CHECK(header[0] == 0x20);
    CHECK(header[1] == 3);
    CHECK(header[2] == 2);
    CHECK(header[3] == 5);
    REQUIRE(context.Stats().ops_failed == 0);
}

TEST_CASE("NVN compute: with asynchronous shaders a dispatch waits for its pipeline",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    struct RestoreSetting {
        bool previous = Settings::values.use_asynchronous_shaders.GetValue();
        ~RestoreSetting() {
            Settings::values.use_asynchronous_shaders.SetValue(previous);
        }
    } restore;
    Settings::values.use_asynchronous_shaders.SetValue(true);

    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    constexpr u32 GROUPS = 6;
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    const auto program = FillProgram(0x20);
    context.CreateProgram(MakeProgram(PROGRAM, program, {.uniform = 1, .storage = 1}));

    const auto dispatch = [&](u64 seq) {
        std::vector<u64> list;
        BindCompute(list, PROGRAM, POOL_VA + 0x1000, 4096);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = GROUPS, .y = 1, .z = 1});
        PushEnd(list);
        context.Submit(MakeSubmission(seq, std::move(list), {PROGRAM, 1}));
        REQUIRE(context.Wait(seq, 60s));
    };
    const auto row = [&](const char* name) {
        std::vector<VC::SinkStat> rows;
        context.CollectStats(rows);
        for (const VC::SinkStat& stat : rows) {
            if (stat.reason == name) {
                return stat.count;
            }
        }
        return u64{~0ull};
    };

    dispatch(1);
    u32 words[GROUPS];
    std::memcpy(words, data + 0x1000, sizeof(words));
    for (u32 i = 0; i < GROUPS; ++i) {
        REQUIRE(words[i] == 100 + i);
    }
    REQUIRE(row("draw skipped awaiting async pipeline") == 0);
    REQUIRE(row("dispatches_skipped") == 0);
    REQUIRE(context.Stats().ops_failed == 0);
}


namespace {

std::array<Inst, 8> FillProgramBase(u32 storage_entry_offset, u32 base) {
    return {{S2R(0, SR_CTAID_X), MovC0(2, storage_entry_offset), MovC0(3, storage_entry_offset + 4),
             MulImm(5, 0, 4), Add(2, 2, 5), AddImm(6, 0, base), Stg(2, 6), Exit}};
}

constexpr u64 PROGRAM_2 = 101;
constexpr u64 PROGRAM_ARGS = 110;
constexpr u64 PROGRAM_COPY = 111;
constexpr u64 STORAGE_VA = POOL_VA + 0x1000;

constexpr Inst LdgE(u32 rd, u32 ra) {
    return {{0x00007981 | (rd << 16) | (ra << 24), 0, 0x0c1e1900, 0x000ea800}};
}
constexpr u64 PROGRAM_RAW_READ = 113;
constexpr u64 PROGRAM_RAW_WRITE = 114;

std::array<Inst, 7> RawReadProgram() {
    return {{MovC0(2, 0x10), MovC0(3, 0x14), LdgE(4, 2), MovC0(8, 0x20),
             MovC0(9, 0x24), Stg(8, 4), Exit}};
}

std::array<Inst, 8> RawWriteProgram() {
    return {{MovC0(2, 0x10), MovC0(3, 0x14), AddImm(6, 255, 0x1234), Stg(2, 6),
             MovC0(8, 0x20), MovC0(9, 0x24), Stg(8, 6), Exit}};
}

void PushRawAddress(std::vector<u64>& list, u64 address) {
    const VC::PushConstantsPayload payload{.compute = 1, .offset = 0, .size = 2 * sizeof(u32)};
    Push(list, VC::Op::PushConstants, payload,
         {reinterpret_cast<const u8*>(&address), sizeof(address)});
}

std::array<Inst, 12> CopyPlusOneProgram() {
    return {{S2R(0, SR_CTAID_X), MovC0(2, 0x20), MovC0(3, 0x24), MulImm(5, 0, 4), Add(2, 2, 5),
             LdgE(4, 2), MovC0(8, 0x30), MovC0(9, 0x34), Add(8, 8, 5), AddImm(6, 4, 1), Stg(8, 6),
             Exit}};
}

std::array<Inst, 13> FillTwoProgram() {
    return {{S2R(0, SR_CTAID_X), MovC0(2, 0x20), MovC0(3, 0x24), MulImm(5, 0, 4), Add(2, 2, 5),
             AddImm(6, 0, 100), Stg(2, 6), MovC0(8, 0x30), MovC0(9, 0x34), Add(8, 8, 5),
             AddImm(7, 0, 200), Stg(8, 7), Exit}};
}

constexpr u64 PROGRAM_TWO = 112;

void BindCompute2(std::vector<u64>& list, u64 program, u64 source, u64 destination, u64 size) {
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = program, .stages = 1u << 5});
    const VC::BufferRange ranges[2] = {{source, size}, {destination, size}};
    Push(list, VC::Op::BindStorageBuffers,
         VC::BindBuffersPayload{.stage = 5, .first = 0, .count = 2},
         {reinterpret_cast<const u8*>(ranges), sizeof(ranges)});
}

u32 WordAt(const u8* data, u64 offset) {
    u32 value;
    std::memcpy(&value, data + offset, sizeof(value));
    return value;
}

struct ShadowRig {
    explicit ShadowRig(HeadlessVulkan& vulkan, u32 pool_mirror = 0)
        : ShadowRig(vulkan, Vulkan::Nvn::ContextOptions{.pool_mirror = pool_mirror}) {}
    ShadowRig(HeadlessVulkan& vulkan, const Vulkan::Nvn::ContextOptions& options)
        : context(*vulkan.device, vulkan.submit_mutex, nullptr, options),
          import_expected{vulkan.device->IsExtExternalMemoryHostSupported() &&
                          options.allow_host_import} {
        data = memory.Add(POOL_VA, 64_KiB);
        std::memset(data, 0xCD, 64_KiB);
        context.SetGuestMemory(&memory);
        context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                            .flags = POOL_CPU_CACHED});
        context.CreateProgram(MakeProgram(PROGRAM, FillProgramBase(0x20, 100), {.uniform = 1, .storage = 1}));
        context.CreateProgram(MakeProgram(PROGRAM_2, FillProgramBase(0x20, 200), {.uniform = 1, .storage = 1}));
        context.CreateProgram(MakeProgram(PROGRAM_ARGS, FillProgramBase(0x20, 1), {.uniform = 1, .storage = 1}));
        context.CreateProgram(MakeProgram(PROGRAM_COPY, CopyPlusOneProgram(), {.uniform = 1, .storage = 2}));
        context.CreateProgram(MakeProgram(PROGRAM_TWO, FillTwoProgram(), {.uniform = 1, .storage = 2}));
        context.CreateProgram(MakeProgram(PROGRAM_RAW_READ, RawReadProgram(),
                                          {.push_words = 2, .storage = 1}));
        context.CreateProgram(MakeProgram(PROGRAM_RAW_WRITE, RawWriteProgram(),
                                          {.push_words = 2, .storage = 1}));
    }

    void Run(u64 seq, std::vector<u64> list) {
        PushEnd(list);
        context.Submit(MakeSubmission(seq, std::move(list),
                                      {PROGRAM, PROGRAM_2, PROGRAM_ARGS, PROGRAM_COPY,
                                       PROGRAM_TWO, PROGRAM_RAW_READ, PROGRAM_RAW_WRITE, 1}));
        REQUIRE(context.Wait(seq, 60s));
    }
    [[nodiscard]] bool Imported() const {
        const Vulkan::Nvn::ContextStats stats = context.Stats();
        const bool imported = stats.pools_imported != 0;
        if (import_expected && !imported) {
            FAIL("the pool was not imported although the device has VK_EXT_external_memory_host "
                 "(mirrored " << stats.pools_mirrored << ", import failures "
                              << stats.host_import_failures << ")");
        }
        return imported;
    }

    FakeMemory memory;
    u8* data{};
    Vulkan::Nvn::Context context;
    const bool import_expected;
};

void Dispatch(std::vector<u64>& list, u64 program, u64 address, u64 size, u32 groups) {
    BindCompute(list, program, address, size);
    Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = groups, .y = 1, .z = 1});
}

}

TEST_CASE("NVN storage shadow: dispatches over one range share a shadow and write it back once",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan);
    std::vector<u64> list;
    Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
    Dispatch(list, PROGRAM_2, STORAGE_VA, 4096, 3);
    rig.Run(1, std::move(list));

    const u32 expected[] = {200, 201, 202, 103, 104, 105};
    for (u32 i = 0; i < 6; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == expected[i]);
    }
    REQUIRE(WordAt(rig.data, 0x1000 + 6 * 4) == 0xCDCDCDCDu);
    REQUIRE(WordAt(rig.data, 0x1000 + 4092) == 0xCDCDCDCDu);
    REQUIRE(WordAt(rig.data, 0x0FFC) == 0xCDCDCDCDu);
    REQUIRE(WordAt(rig.data, 0x2000) == 0xCDCDCDCDu);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    REQUIRE(stats.ops_unsupported == 0);
    if (rig.Imported()) {
        CHECK(stats.shadow_creates == 1);
        CHECK(stats.shadow_redirects == 2);
        CHECK(stats.shadow_flush_segment == 1);
        CHECK(stats.shadow_flush_conflict == 0);
        CHECK(stats.shadow_bytes_in == 4096);
        CHECK(stats.shadow_bytes_out == 4096);
    }
}

TEST_CASE("NVN storage shadow: a copy in the same submission reads what the dispatch wrote",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan);
    std::vector<u64> list;
    Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
    Push(list, VC::Op::CopyBufferToBuffer,
         VC::CopyBufferToBufferPayload{.src = STORAGE_VA, .dst = POOL_VA + 0x3000, .size = 32});
    rig.Run(1, std::move(list));

    for (u32 i = 0; i < 6; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == 100 + i);
        REQUIRE(WordAt(rig.data, 0x3000 + i * 4) == 100 + i);
    }
    REQUIRE(WordAt(rig.data, 0x3000 + 6 * 4) == 0xCDCDCDCDu);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    if (rig.Imported()) {
        CHECK(stats.shadow_creates == 1);
        CHECK(stats.shadow_flush_conflict == 1);
        CHECK(stats.shadow_flush_segment == 0);
    }
}

TEST_CASE("NVN storage shadow: a partly overlapping range is not served from the shadow",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan);
    std::vector<u64> list;
    Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
    Dispatch(list, PROGRAM_2, STORAGE_VA + 16, 4096, 3);
    rig.Run(1, std::move(list));

    const u32 expected[] = {100, 101, 102, 103, 200, 201, 202};
    for (u32 i = 0; i < 7; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == expected[i]);
    }
    REQUIRE(WordAt(rig.data, 0x1000 + 7 * 4) == 0xCDCDCDCDu);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    if (rig.Imported()) {
        CHECK(stats.shadow_creates == 2);
        CHECK(stats.shadow_flush_conflict == 1);
        CHECK(stats.shadow_flush_segment == 1);
    }
}

TEST_CASE("NVN storage shadow: guest writes between submissions reach the next shadow",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan);
    std::vector<u64> first;
    Dispatch(first, PROGRAM, STORAGE_VA, 4096, 6);
    rig.Run(1, std::move(first));
    for (u32 i = 0; i < 6; ++i) {
        REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == 100 + i);
    }
    const u32 guest_word = 0x12345678;
    rig.memory.CpuWrite(STORAGE_VA + 4 * 8, &guest_word, sizeof(guest_word));
    rig.memory.CpuWrite(STORAGE_VA + 4 * 2, &guest_word, sizeof(guest_word));
    std::vector<u64> second;
    Dispatch(second, PROGRAM_2, STORAGE_VA, 4096, 2);
    rig.Run(2, std::move(second));

    REQUIRE(WordAt(rig.data, 0x1000) == 200);
    REQUIRE(WordAt(rig.data, 0x1004) == 201);
    REQUIRE(WordAt(rig.data, 0x1008) == guest_word);
    REQUIRE(WordAt(rig.data, 0x100c) == 103);
    REQUIRE(WordAt(rig.data, 0x1000 + 4 * 8) == guest_word);
    REQUIRE(rig.context.Stats().ops_failed == 0);
    if (rig.Imported()) {
        CHECK(rig.context.Stats().shadow_creates == 2);
        CHECK(rig.context.Stats().shadow_flush_segment == 2);
    }
}

namespace {

constexpr u64 TEXTURE_POOL_VA = 0x1000'0000;
constexpr u64 VERTEX_PROGRAM = 102;

VC::ProgramDesc MakeVertexProgram(u64 serial, std::span<const Inst> program) {
    const u32 header = VC::GraphicsHeaderBytes;
    const u32 inst_bytes = header + static_cast<u32>(program.size() * sizeof(Inst));
    const u32 c1_offset = (inst_bytes + 0xff) / 0x100 * 0x100;
    std::vector<u8> control(0x100, 0);
    Put32(control, 0, VC::ControlMagic);
    Put32(control, 4, VC::ControlVersion);
    Put32(control, 0x38, inst_bytes);
    Put32(control, 0x40, c1_offset);
    Put32(control, 0x44, c1_offset);
    control[0x4c] = 12;
    control[0x56] = 0;
    Put32(control, 0x58, 8);
    Put32(control, 0x5c, 4);
    Put32(control, 0x60, 2);
    std::vector<u8> code(c1_offset, 0);
    Put32(code, 0, 1u << 10);
    std::memcpy(code.data() + header, program.data(), program.size_bytes());
    VC::ProgramDesc desc{};
    desc.serial = serial;
    desc.control[0] = std::move(control);
    desc.code[0] = std::move(code);
    desc.stage_mask = 1u << 0;
    return desc;
}

std::array<Inst, 6> StoreProgram(u32 word, u32 value) {
    return {{MovC0(2, 0x110), MovC0(3, 0x114), AddImm(2, 2, word * 4), AddImm(6, 255, value),
             Stg(2, 6), Exit}};
}

}

TEST_CASE("NVN storage shadow: a render pass writing a storage range reaches the guest bytes",
          "[nvn][compute][mkw]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    const bool mkw = GENERATE(false, true);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr,
                                 {.early_submit = false, .try_storage_vram = false});
    context.SetTitleId(mkw ? Settings::MarioKartWorldProgramId : Settings::OcarinaOfTimeProgramId);
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                        .flags = 1 });
    VC::TextureDesc target{};
    target.target = 1;
    target.format = 0x25;
    target.width = 16;
    target.height = 16;
    target.depth = 1;
    target.levels = 1;
    target.serial = 10;
    target.pool_serial = 2;
    target.pool_offset = 0;
    context.CreateTexture(target);
    const auto first = StoreProgram(0, 0x1337);
    const auto second = StoreProgram(1, 0x2468);
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, first));
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM + 1, second));

    std::vector<u64> list;
    const VC::RenderTargetRef color{.texture = {.serial = 10, .level = 0, .layer = 0}};
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
         {reinterpret_cast<const u8*>(&color), sizeof(color)});
    Push(list, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = 1});
    const auto draw = [&](u64 program, u64 address) {
        Push(list, VC::Op::SetDepthClamp, VC::EnablePayload{.enable = 0});
        Push(list, VC::Op::SetSampleMask, VC::U32Payload{.value = 0xFFFFFFFFu});
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = program, .stages = 1u << 0});
        const VC::BufferRange range{address, 4096};
        Push(list, VC::Op::BindStorageBuffers,
             VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&range), sizeof(range)});
        Push(list, VC::Op::Draw, VC::DrawPayload{.mode = 4, .first = 0, .count = 3, .instance_count = 1});
    };
    draw(VERTEX_PROGRAM, POOL_VA + 0x1000);
    draw(VERTEX_PROGRAM + 1, POOL_VA + 0x1000);
    draw(VERTEX_PROGRAM, POOL_VA + 0x4000);
    draw(VERTEX_PROGRAM, POOL_VA + 0x4000);
    PushEnd(list);
    context.Submit(MakeSubmission(1, std::move(list), {VERTEX_PROGRAM, VERTEX_PROGRAM + 1, 10, 1, 2}));
    REQUIRE(context.Wait(1, 60s));

    const Vulkan::Nvn::ContextStats stats = context.Stats();
    REQUIRE(stats.ops_failed == 0);
    REQUIRE(stats.ops_unsupported == 0);
    CHECK(WordAt(data, 0x1000) == 0x1337);
    CHECK(WordAt(data, 0x1004) == 0x2468);
    CHECK(WordAt(data, 0x1008) == 0xCDCDCDCDu);
    CHECK(WordAt(data, 0x4000) == 0x1337);
    CHECK(WordAt(data, 0x4004) == 0xCDCDCDCDu);
    CHECK(stats.driver_bank_uploads == 2u);
    CHECK(stats.pipeline_state_reuses == 1u);
    if (stats.pools_imported != 0) {
        CHECK(stats.shadow_creates == 1);
        CHECK(stats.shadow_redirects == 2);
        CHECK(stats.shadow_skipped_open_pass == 2);
        CHECK(stats.shadow_flush_segment == 1);
    }
}

TEST_CASE("Raw GPU addresses still resolve after a table rebuild", "[nvn][raw-table-rebuild]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsBufferDeviceAddressSupported() ||
        !vulkan->device->IsShaderInt64Supported() ||
        !vulkan->device->IsDescriptorAliasingSupported()) {
        SKIP("raw-global memory is unsupported on this Vulkan device");
    }
    const bool mkw = GENERATE(false, true);
    ShadowRig rig(*vulkan);
    rig.context.SetTitleId(mkw ? Settings::MarioKartWorldProgramId : Settings::OcarinaOfTimeProgramId);
    constexpr u64 source_a = POOL_VA + 128_KiB;
    constexpr u64 source_b = POOL_VA + 256_KiB;
    constexpr u32 first = 0x12345678;
    constexpr u32 second = 0x87654321;
    std::memcpy(rig.memory.Add(source_a, 64_KiB), &first, sizeof(first));
    std::memcpy(rig.memory.Add(source_b, 64_KiB), &second, sizeof(second));
    const auto queue_read = [&](u64 seq, u64 source, u64 destination) {
        std::vector<u64> list;
        BindCompute(list, PROGRAM_RAW_READ, destination, 4096);
        PushRawAddress(list, source);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        PushEnd(list);
        rig.context.Submit(MakeSubmission(seq, std::move(list), {1, PROGRAM_RAW_READ, seq + 1}));
    };
    rig.context.CreatePool({.serial = 2, .guest_address = source_a, .size = 64_KiB,
                            .flags = 1 });
    queue_read(1, source_a, POOL_VA + 4096);
    rig.context.CreatePool({.serial = 3, .guest_address = source_b, .size = 64_KiB,
                            .flags = 1 });
    queue_read(2, source_b, POOL_VA + 8192);
    REQUIRE(rig.context.Wait(2, 60s));
    CHECK(WordAt(rig.data, 4096) == first);
    CHECK(WordAt(rig.data, 8192) == second);
    const auto stats = rig.context.Stats();
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
    CHECK(stats.raw_global_rebuilds >= 2);
    CHECK(stats.raw_global_ranges_dropped == 0);
}

namespace {

constexpr u32 RAW_READS = 16;
constexpr u64 PROGRAM_RAW_SEQUENCE = 120;
constexpr u64 PROGRAM_RAW_STORE_SEQUENCE = 123;
constexpr u64 PROGRAM_RAW_SINGLE = 124;

constexpr Inst LdgWords(u32 rd, u32 ra, u32 words) {
    const u32 size = words == 1 ? 0x0c1e1900 : words == 2 ? 0x0c1e1b00 : 0x0c1e1d00;
    return {{0x00007981 | (rd << 16) | (ra << 24), 0, size, 0x000ea800}};
}
constexpr Inst StgWords(u32 ra, u32 rs, u32 words, u32 offset) {
    const u32 size = words == 1 ? 0x0010a900 : words == 2 ? 0x0010ab00 : 0x0010ad00;
    return {{0x00007386 | (ra << 24), rs | (offset << 8), size, Sched}};
}

std::vector<Inst> RawSequenceProgram(u32 words, bool stores) {
    constexpr u32 table = 0x10 + RAW_READS * sizeof(u64);
    std::vector<Inst> program{MovC0(8, table), MovC0(9, table + 4)};
    const auto address = [&](u32 index) {
        program.push_back(MovC0(2, 0x10 + index * 8));
        program.push_back(MovC0(3, 0x14 + index * 8));
    };
    for (u32 i = 0; stores && i < RAW_READS; ++i) {
        address(i);
        program.push_back(AddImm(4, 255, 0x7000 + i));
        program.push_back(StgWords(2, 4, 1, 0));
    }
    for (u32 i = 0; i < RAW_READS; ++i) {
        address(i);
        program.push_back(LdgWords(4, 2, words));
        program.push_back(StgWords(8, 4, words, i * 16));
    }
    program.push_back(Exit);
    return program;
}

std::vector<Inst> RawSingleProgram(u32 words) {
    return {MovC0(2, 0x10), MovC0(3, 0x14), LdgWords(4, 2, words), MovC0(10, 0x18), MovC0(8, 0x20),
            MovC0(9, 0x24), Add(8, 8, 10), StgWords(8, 4, words, 0), Exit};
}

constexpr u32 RawPattern(u64 address) {
    return static_cast<u32>(address) * 0x9E3779B1u + 0x01234567u;
}

}

TEST_CASE("Raw GPU loads return the same words with a remembered address range",
          "[nvn][compute][raw-last-range]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsBufferDeviceAddressSupported() ||
        !vulkan->device->IsShaderInt64Supported() ||
        !vulkan->device->IsDescriptorAliasingSupported()) {
        SKIP("raw-global memory is unsupported on this Vulkan device");
    }
    constexpr u64 SIZE = 64_KiB;
    constexpr u64 RAW_A = POOL_VA + 128_KiB;
    constexpr u64 RAW_B = RAW_A + SIZE;
    constexpr u64 RAW_C = POOL_VA + 512_KiB;
    constexpr u64 PHYSICAL = POOL_VA + 1_MiB;
    constexpr u64 VIRTUAL = POOL_VA + 16_MiB;
    constexpr u64 SMALL = POOL_VA + 32_MiB;
    constexpr u64 SMALL_STRIDE = 128_KiB;
    constexpr u32 SMALL_COUNT = 20;
    using Addresses = std::array<u64, RAW_READS>;
    struct Expected {
        u64 address;
        u32 words;
    };
    const auto resolve = [&](u64 address) -> Expected {
        const auto within = [&](u64 base) { return address - base < SIZE; };
        const auto words = [&](u64 base) {
            return static_cast<u32>((SIZE - (address - base)) / sizeof(u32));
        };
        for (const u64 base : {RAW_A, RAW_B, RAW_C}) {
            if (within(base)) {
                return {address, words(base)};
            }
        }
        if (within(VIRTUAL)) {
            return {address - VIRTUAL + PHYSICAL + SIZE, words(VIRTUAL)};
        }
        if (within(VIRTUAL + SIZE)) {
            return {address - VIRTUAL - SIZE + PHYSICAL, words(VIRTUAL + SIZE)};
        }
        for (u32 i = 0; i < SMALL_COUNT; ++i) {
            if (within(SMALL + i * SMALL_STRIDE)) {
                return {address, words(SMALL + i * SMALL_STRIDE)};
            }
        }
        return {0, 4};
    };
    const auto sequences = [&](u32 words) {
        const u64 last = SIZE - words * sizeof(u32);
        std::vector<Addresses> out{
            {RAW_A, RAW_A + last, RAW_B, RAW_B + last, RAW_A + last, RAW_C - 16, RAW_C,
             RAW_C + last, RAW_C + SIZE, RAW_C, RAW_A - 16, RAW_A + 0x100, 0, RAW_B + 0x40,
             ~u64{0xF}, RAW_B + 0x80},
            {VIRTUAL, VIRTUAL + last, VIRTUAL + SIZE, VIRTUAL + SIZE + last, VIRTUAL + 2 * SIZE,
             VIRTUAL + SIZE, VIRTUAL + SIZE - 4, VIRTUAL + SIZE - 8, VIRTUAL + SIZE - 12, VIRTUAL,
             VIRTUAL + 2 * SIZE - 4, RAW_A, VIRTUAL + 0x20, RAW_A + 0x20, VIRTUAL + 0x30,
             RAW_A + 0x30},
        };
        Addresses one{};
        Addresses many{};
        for (u32 i = 0; i < RAW_READS; ++i) {
            one[i] = RAW_C + (i * 0x1234u & 0xFFF0u);
            many[i] = SMALL + (i * 7 % SMALL_COUNT) * SMALL_STRIDE + i * 0x10;
        }
        out.push_back(one);
        out.push_back(many);
        out.push_back(Addresses{});
        return out;
    };
    const Addresses stored{RAW_A,           RAW_A + SIZE - 4, RAW_B,           RAW_B + SIZE - 4,
                           RAW_C + SIZE,    RAW_C + SIZE - 4, 0,               VIRTUAL,
                           VIRTUAL + SIZE - 4, VIRTUAL + SIZE, RAW_A + 0x40,   VIRTUAL + 0x40,
                           SMALL,           SMALL + SMALL_STRIDE, SMALL + SIZE, RAW_C};

    constexpr u64 OUTPUT_STRIDE = 0x1000;
    constexpr size_t READ_LISTS = 5;
    constexpr size_t OUTPUT_SIZE = (3 * READ_LISTS + 1) * OUTPUT_STRIDE;
    static_assert(OUTPUT_SIZE == 64_KiB);
    const auto run = [&](bool remembered) {
        FakeMemory memory;
        const u8* const output = memory.Add(POOL_VA, 64_KiB);
        Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
        context.SetTitleId(Settings::OcarinaOfTimeProgramId);
        context.SetGuestMemory(&memory);
        context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                            .flags = POOL_CPU_CACHED});
        std::vector<u64> serials{1};
        const auto pool = [&](u64 address, u64 size) {
            u8* const data = memory.Add(address, size);
            for (u64 offset = 0; offset < size; offset += sizeof(u32)) {
                const u32 value = RawPattern(address + offset);
                std::memcpy(data + offset, &value, sizeof(value));
            }
            serials.push_back(serials.size() + 1);
            context.CreatePool({.serial = serials.back(), .guest_address = address, .size = size,
                                .flags = 1});
            return serials.back();
        };
        pool(RAW_A, SIZE);
        pool(RAW_B, SIZE);
        pool(RAW_C, SIZE);
        const u64 physical = pool(PHYSICAL, 4 * SIZE);
        for (u32 i = 0; i < SMALL_COUNT; ++i) {
            pool(SMALL + i * SMALL_STRIDE, SIZE);
        }
        serials.push_back(serials.size() + 1);
        context.CreatePool({.serial = serials.back(), .guest_address = VIRTUAL, .size = 1_MiB,
                            .flags = 0x200});
        context.MapVirtual(serials.back(),
                           {{0, physical, SIZE, SIZE}, {SIZE, physical, 0, SIZE}});
        u64 program = PROGRAM_RAW_SEQUENCE;
        for (const u32 words : {1u, 2u, 4u}) {
            context.CreateProgram(MakeProgram(program, RawSequenceProgram(words, false),
                                              {.push_words = RAW_READS * 2, .storage = 1}));
            serials.push_back(program++);
        }
        program = PROGRAM_RAW_SINGLE;
        for (const u32 words : {1u, 2u, 4u}) {
            context.CreateProgram(MakeProgram(program, RawSingleProgram(words),
                                              {.push_words = 4, .storage = 1}));
            serials.push_back(program++);
        }
        context.CreateProgram(MakeProgram(PROGRAM_RAW_STORE_SEQUENCE, RawSequenceProgram(1, true),
                                          {.push_words = RAW_READS * 2, .storage = 1}));
        serials.push_back(PROGRAM_RAW_STORE_SEQUENCE);

        std::vector<u64> list;
        u64 destination = POOL_VA;
        const auto dispatch = [&](u64 serial, const Addresses& addresses) {
            BindCompute(list, serial, destination, OUTPUT_STRIDE);
            Push(list, VC::Op::PushConstants,
                 VC::PushConstantsPayload{.compute = 1, .offset = 0, .size = sizeof(addresses)},
                 {reinterpret_cast<const u8*>(addresses.data()), sizeof(addresses)});
            Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
            destination += OUTPUT_STRIDE;
        };
        const auto dispatch_singles = [&](u64 serial, const Addresses& addresses) {
            BindCompute(list, serial, destination, OUTPUT_STRIDE);
            for (u32 i = 0; i < RAW_READS; ++i) {
                const std::array<u64, 2> push{addresses[i], i * 16};
                Push(list, VC::Op::PushConstants,
                     VC::PushConstantsPayload{.compute = 1, .offset = 0, .size = sizeof(push)},
                     {reinterpret_cast<const u8*>(push.data()), sizeof(push)});
                Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
            }
            destination += OUTPUT_STRIDE;
        };
        program = remembered ? PROGRAM_RAW_SEQUENCE : PROGRAM_RAW_SINGLE;
        for (const u32 words : {1u, 2u, 4u}) {
            const auto lists = sequences(words);
            REQUIRE(lists.size() == READ_LISTS);
            for (const Addresses& addresses : lists) {
                if (remembered) {
                    dispatch(program, addresses);
                } else {
                    dispatch_singles(program, addresses);
                }
            }
            ++program;
        }
        PushEnd(list);
        context.Submit(MakeSubmission(1, std::move(list), serials));
        REQUIRE(context.Wait(1, 60s));
        list.clear();
        dispatch(PROGRAM_RAW_STORE_SEQUENCE, stored);
        PushEnd(list);
        context.Submit(MakeSubmission(2, std::move(list), serials));
        REQUIRE(context.Wait(2, 60s));

        const auto stats = context.Stats();
        CHECK(stats.ops_failed == 0);
        CHECK(stats.ops_unsupported == 0);
        CHECK(stats.raw_global_rebuilds != 0);
        CHECK(stats.raw_global_ranges_dropped == 0);
        std::vector<u32> result(OUTPUT_SIZE / sizeof(u32));
        std::memcpy(result.data(), output, OUTPUT_SIZE);
        return result;
    };
    const std::vector<u32> searched = run(false);
    const std::vector<u32> remembered = run(true);
    CHECK(searched == remembered);
    for (const auto* result : {&searched, &remembered}) {
        INFO("remembered range " << (result == &remembered));
        size_t base = 0;
        for (const u32 words : {1u, 2u, 4u}) {
            for (const Addresses& addresses : sequences(words)) {
                for (u32 i = 0; i < RAW_READS; ++i) {
                    const Expected expected = resolve(addresses[i]);
                    INFO(words << " words, read " << i << " at " << std::hex << addresses[i]);
                    for (u32 word = 0; word < (std::min)(words, expected.words); ++word) {
                        const u32 value = expected.address == 0
                                              ? 0
                                              : RawPattern(expected.address + word * sizeof(u32));
                        CHECK((*result)[base + i * 4 + word] == value);
                    }
                }
                base += OUTPUT_STRIDE / sizeof(u32);
            }
        }
        for (u32 i = 0; i < RAW_READS; ++i) {
            INFO("store " << i << " at " << std::hex << stored[i]);
            CHECK((*result)[base + i * 4] == (resolve(stored[i]).address == 0 ? 0 : 0x7000 + i));
        }
    }
}

TEST_CASE("MKW first color attachment load preserves channels outside a masked clear",
          "[nvn][attachment-load]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const bool cpu_visible = GENERATE(false, true);
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    u8* texture = memory.Add(TEXTURE_POOL_VA, 1_MiB);
    std::memset(texture, 0x44, 1_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetTitleId(Settings::MarioKartWorldProgramId);
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                        .flags = cpu_visible ? static_cast<u32>(POOL_CPU_CACHED)
                                             : 1u });
    context.CreateTexture({.target = 1, .format = 0x25, .width = 16, .height = 16,
                           .depth = 1, .levels = 1, .serial = 10, .pool_serial = 2});
    std::vector<u64> list;
    const VC::RenderTargetRef color{.texture = {.serial = 10}};
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
         {reinterpret_cast<const u8*>(&color), sizeof(color)});
    Push(list, VC::Op::ClearColor,
         VC::ClearColorPayload{.index = 0, .mask = 1, .color = {std::bit_cast<u32>(1.0f)}});
    VC::CopyBufferTexturePayload readback{};
    readback.buffer = POOL_VA;
    readback.texture = {.serial = 10};
    readback.region = {0, 0, 0, 16, 16, 1};
    Push(list, VC::Op::CopyTextureToBuffer, readback);
    PushEnd(list);
    context.Submit(MakeSubmission(1, std::move(list), {10, 1, 2}));
    REQUIRE(context.Wait(1, 60s));
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
    const u32 expected = cpu_visible ? 0x444444FFu : 0x000000FFu;
    for (size_t i = 0; i < 16u * 16u; ++i) {
        REQUIRE(WordAt(data, i * sizeof(u32)) == expected);
    }
}

TEST_CASE("NVN rescale: an overlapping texture reads what a scaled target wrote without a "
          "native image",
          "[nvn][compute][rescale][overlap]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const auto saved = Settings::values.resolution_info;
    SCOPE_EXIT {
        Settings::values.resolution_info = saved;
    };
    Settings::TranslateResolutionInfo(Settings::ResolutionSetup::Res2X,
                                      Settings::values.resolution_info);
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 512_KiB);
    std::memset(data, 0, 512_KiB);
    memory.Add(TEXTURE_POOL_VA, 2_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 512_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 2_MiB,
                        .flags = 1 });
    constexpr u32 SIZE = 320;
    constexpr u32 WHITE = std::bit_cast<u32>(1.0f);
    context.CreateTexture({.target = 1, .format = 0x25, .width = SIZE, .height = SIZE,
                           .depth = 1, .levels = 1, .serial = 10, .pool_serial = 2});
    context.CreateTexture({.target = 1, .format = 0x38, .width = SIZE, .height = SIZE,
                           .depth = 1, .levels = 1, .serial = 11, .pool_serial = 2});
    std::vector<u64> list;
    const VC::RenderTargetRef color{.texture = {.serial = 10}};
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
         {reinterpret_cast<const u8*>(&color), sizeof(color)});
    Push(list, VC::Op::ClearColor,
         VC::ClearColorPayload{.index = 0, .mask = 0xF, .color = {WHITE, WHITE, WHITE, WHITE}});
    VC::CopyBufferTexturePayload readback{};
    readback.buffer = POOL_VA;
    readback.texture = {.serial = 11};
    readback.region = {0, 0, 0, SIZE, SIZE, 1};
    Push(list, VC::Op::CopyTextureToBuffer, readback);
    PushEnd(list);
    context.Submit(MakeSubmission(1, std::move(list), {10, 11, 1, 2}));
    REQUIRE(context.Wait(1, 60s));
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
    size_t wrong = 0;
    for (size_t i = 0; i < static_cast<size_t>(SIZE) * SIZE; ++i) {
        if (WordAt(data, i * sizeof(u32)) != 0xFFFFFFFFu) {
            ++wrong;
        }
    }
    REQUIRE(wrong == 0);
}

TEST_CASE("MKW graphics lookahead preserves live attachments across passes and lists",
          "[nvn][pipeline-lookahead]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    auto& disk_cache = Settings::values.use_disk_shader_cache;
    const bool previous = disk_cache.GetValue();
    SCOPE_EXIT { disk_cache.SetValue(previous); };
    disk_cache.SetValue(false);
    VideoCore::ShaderNotify notify;
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr,
                                 {.early_submit = false, .shader_notify = &notify});
    context.SetTitleId(Settings::MarioKartWorldProgramId);
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                        .flags = 1 });
    VC::TextureDesc target{};
    target.target = 1;
    target.format = 0x25;
    target.width = 16;
    target.height = 16;
    target.depth = 1;
    target.levels = 1;
    target.serial = 10;
    target.pool_serial = 2;
    context.CreateTexture(target);
    target.format = 0x0B;
    target.serial = 11;
    target.pool_offset = 64_KiB;
    context.CreateTexture(target);
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, StoreProgram(0, 0x1337)));

    const auto bind_target = [](std::vector<u64>& list, u64 serial) {
        const VC::RenderTargetRef color{.texture = {.serial = serial}};
        Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
             {reinterpret_cast<const u8*>(&color), sizeof(color)});
    };
    const auto draw = [](std::vector<u64>& list) {
        Push(list, VC::Op::Draw, VC::DrawPayload{.mode = 4, .count = 3, .instance_count = 1});
    };
    std::vector<u64> first;
    bind_target(first, 10);
    Push(first, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = 1});
    Push(first, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1});
    const VC::BufferRange range{POOL_VA + 0x1000, 4096};
    Push(first, VC::Op::BindStorageBuffers,
         VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&range), sizeof(range)});
    draw(first);
    PushEnd(first);
    auto submission = MakeSubmission(1, std::move(first), {VERTEX_PROGRAM, 10, 11, 1, 2});

    auto& next = submission.lists.emplace_back();
    const u32 update = 0x4567;
    Push(next, VC::Op::UpdateUniformBuffer, VC::UpdateUniformBufferPayload{POOL_VA + 0x3000, 4},
         {reinterpret_cast<const u8*>(&update), sizeof(update)});
    Push(next, VC::Op::SetTexturePool, VC::SetPoolPayload{.base = 48});
    Push(next, VC::Op::SetSamplerPool, VC::SetPoolPayload{.base = 16});
    bind_target(next, 11);
    Push(next, VC::Op::ClearColor,
         VC::ClearColorPayload{.index = 0, .mask = 0xF, .is_integer = 1, .color = {0x1234}});
    draw(next);
    bind_target(next, 10);
    draw(next);
    VC::CopyBufferTexturePayload readback{};
    readback.buffer = POOL_VA + 0x2000;
    readback.texture = {.serial = 11};
    readback.region = {0, 0, 0, 1, 1, 1};
    Push(next, VC::Op::CopyTextureToBuffer, readback);
    PushEnd(next);
    context.Submit(std::move(submission));
    REQUIRE(context.Wait(1, 60s));
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
    CHECK(notify.NumComplete() == 2);
    CHECK(WordAt(data, 0x1000) == 0x1337);
    CHECK(WordAt(data, 0x2000) == 0x1234);
}

TEST_CASE("NVN draw: vertex programs read the draw's base instance from c0[0x644]",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    constexpr u64 INDICES = 0x8000;
    std::memset(data + INDICES, 0, 12);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                        .flags = 1 });
    VC::TextureDesc target{};
    target.target = 1;
    target.format = 0x25;
    target.width = 16;
    target.height = 16;
    target.depth = 1;
    target.levels = 1;
    target.serial = 10;
    target.pool_serial = 2;
    target.pool_offset = 0;
    context.CreateTexture(target);
    constexpr Inst MovBaseInstance{{0x00067a02, 0x00019100, 0x00000f00, Sched}};
    constexpr Inst AldInstanceId{{0xff077321, 0x0002f8ff, 0x00000000, 0x000e2800}};
    const std::array<Inst, 9> program{{MovC0(2, 0x110), MovC0(3, 0x114), MovBaseInstance,
                                       AldInstanceId, Add(7, 7, 6), MulImm(5, 7, 4),
                                       Add(2, 2, 5), Stg(2, 7), Exit}};
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, program));

    std::vector<u64> list;
    const VC::RenderTargetRef color{.texture = {.serial = 10, .level = 0, .layer = 0}};
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
         {reinterpret_cast<const u8*>(&color), sizeof(color)});
    Push(list, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = 1});
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
    const VC::BufferRange range{POOL_VA + 0x1000, 4096};
    Push(list, VC::Op::BindStorageBuffers,
         VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&range), sizeof(range)});
    Push(list, VC::Op::Draw, VC::DrawPayload{.mode = 4, .first = 0, .count = 3, .instance_count = 1});
    Push(list, VC::Op::Draw,
         VC::DrawPayload{.mode = 4, .first = 0, .count = 3, .instance_count = 2, .base_instance = 5});
    Push(list, VC::Op::DrawIndexed,
         VC::DrawIndexedPayload{.mode = 4, .index_type = 2, .count = 3, .base_vertex = 0,
                                .base_instance = 9, .instance_count = 2,
                                .index_address = POOL_VA + INDICES});
    PushEnd(list);
    context.Submit(MakeSubmission(1, std::move(list), {VERTEX_PROGRAM, 10, 1, 2}));
    REQUIRE(context.Wait(1, 60s));

    const Vulkan::Nvn::ContextStats stats = context.Stats();
    REQUIRE(stats.ops_failed == 0);
    REQUIRE(stats.ops_unsupported == 0);
    constexpr u32 UNTOUCHED = 0xCDCDCDCDu;
    const std::array<u32, 12> expected{0,         UNTOUCHED, UNTOUCHED, UNTOUCHED,
                                       UNTOUCHED, 5,         6,         UNTOUCHED,
                                       UNTOUCHED, 9,         10,        UNTOUCHED};
    for (u32 i = 0; i < expected.size(); ++i) {
        INFO("word " << i);
        CHECK(WordAt(data, 0x1000 + i * 4) == expected[i]);
    }
}



TEST_CASE("NVN storage VRAM raw aliases preserve CPU and GPU visibility", "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsBufferDeviceAddressSupported() ||
        !vulkan->device->IsShaderInt64Supported() ||
        !vulkan->device->IsDescriptorAliasingSupported()) {
        SKIP("raw-global memory is unsupported on this Vulkan device");
    }

    ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{});
    constexpr u64 SOURCE = POOL_VA + 0x1000;
    constexpr u64 DESTINATION = POOL_VA + 0x3000;
    constexpr u64 TARGET = POOL_VA + 0x4000;

    std::vector<u64> seed;
    Dispatch(seed, PROGRAM, SOURCE, 4096, 1);
    rig.Run(1, std::move(seed));
    if (!rig.Imported()) {
        SKIP("raw-global storage mirroring requires host-imported guest pools");
    }
    REQUIRE(rig.context.Stats().vram_mirrors == 1);
    std::vector<u64> warm_read;
    BindCompute(warm_read, PROGRAM_RAW_READ, DESTINATION, 4096);
    PushRawAddress(warm_read, SOURCE);
    Push(warm_read, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
    rig.Run(2, std::move(warm_read));
    const u64 copy_in_before_cpu_write = rig.context.Stats().vram_copy_in_bytes;

    const u32 cpu_value = 0x12345678;
    rig.memory.CpuWrite(SOURCE, &cpu_value, sizeof(cpu_value));
    std::vector<u64> read;
    BindCompute(read, PROGRAM_RAW_READ, DESTINATION, 4096);
    PushRawAddress(read, SOURCE);
    Push(read, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
    rig.Run(3, std::move(read));
    REQUIRE(WordAt(rig.data, 0x3000) == cpu_value);
    CHECK(rig.context.Stats().vram_copy_in_bytes - copy_in_before_cpu_write == 4_KiB);

    std::vector<u64> write;
    BindCompute(write, PROGRAM_RAW_WRITE, TARGET, 4096);
    PushRawAddress(write, TARGET);
    Push(write, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
    rig.Run(4, std::move(write));
    REQUIRE(WordAt(rig.data, 0x4000) == 0x1234);
    const u64 copy_in_after_write = rig.context.Stats().vram_copy_in_bytes;

    std::vector<u64> reread;
    BindCompute(reread, PROGRAM_RAW_READ, DESTINATION, 4096);
    PushRawAddress(reread, TARGET);
    Push(reread, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
    rig.Run(5, std::move(reread));
    REQUIRE(WordAt(rig.data, 0x3000) == 0x1234);
    CHECK(rig.context.Stats().vram_copy_in_bytes == copy_in_after_write);
    REQUIRE(WordAt(rig.data, 0x4000) == 0x1234);

    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    REQUIRE(stats.ops_unsupported == 0);
    REQUIRE(stats.raw_global_draws >= 2);
    if (rig.Imported()) {
        CHECK(stats.vram_copy_in_bytes >= 64_KiB);
        CHECK(stats.vram_write_backs_plain == 0);
    }
}

TEST_CASE("NVN pool mirror: raw-global draws keep the mirror entries live (TRY_RAW_KEEP_ENTRIES)",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsBufferDeviceAddressSupported() ||
        !vulkan->device->IsShaderInt64Supported() ||
        !vulkan->device->IsDescriptorAliasingSupported()) {
        SKIP("raw-global memory is unsupported on this Vulkan device");
    }
    namespace D = Common::DiagRequest;
    struct SwitchGuard {
        bool initial = D::TrySwitchEnabled("TRY_STORAGE_RAW_WRITE_THROUGH");
        SwitchGuard() {
            REQUIRE(D::SetTrySwitch("TRY_STORAGE_RAW_WRITE_THROUGH", false));
        }
        ~SwitchGuard() {
            static_cast<void>(D::SetTrySwitch("TRY_STORAGE_RAW_WRITE_THROUGH", initial));
        }
    } guard;
    constexpr u64 TARGET = POOL_VA + 0x4000;
    constexpr u64 RAW_A = POOL_VA + 0x8000;
    constexpr u64 RAW_B = POOL_VA + 0x9000;
    const char* const env = std::getenv("EDEN_NX2_TRY_RAW_KEEP_ENTRIES");
    const bool default_on = env == nullptr || *env == '\0' || std::string_view{env} != "0";
    for (const std::optional<bool> option : {std::optional<bool>{false}, std::optional<bool>{true},
                                             std::optional<bool>{}}) {
        const bool keep = option.value_or(default_on);
        INFO("raw_keep_entries " << (option ? static_cast<int>(*option) : -1));
        ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{.pool_mirror = 1u,
                                                           .raw_keep_entries = option});
        std::vector<u64> list;
        Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
        BindCompute(list, PROGRAM_RAW_WRITE, TARGET, 4096);
        PushRawAddress(list, RAW_A);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        Dispatch(list, PROGRAM_2, STORAGE_VA, 4096, 3);
        BindCompute(list, PROGRAM_RAW_WRITE, TARGET + 0x100, 4096);
        PushRawAddress(list, RAW_B);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        rig.Run(1, std::move(list));
        if (!rig.Imported()) {
            SKIP("storage VRAM entries require host-imported guest pools");
        }
        const u32 expected[] = {200, 201, 202, 103, 104, 105};
        for (u32 i = 0; i < 6; ++i) {
            INFO("word " << i);
            REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == expected[i]);
        }
        REQUIRE(WordAt(rig.data, 0x1000 + 6 * 4) == 0xCDCDCDCDu);
        REQUIRE(WordAt(rig.data, 0x4000) == 0x1234);
        REQUIRE(WordAt(rig.data, 0x4100) == 0x1234);
        REQUIRE(WordAt(rig.data, 0x8000) == 0x1234);
        REQUIRE(WordAt(rig.data, 0x9000) == 0x1234);
        REQUIRE(WordAt(rig.data, 0x8004) == 0xCDCDCDCDu);
        REQUIRE(WordAt(rig.data, 0x3000) == 0xCDCDCDCDu);
        const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
        REQUIRE(stats.ops_failed == 0);
        REQUIRE(stats.ops_unsupported == 0);
        if (keep) {
            CHECK(stats.shadow_flush_raw == 0);
            CHECK(stats.shadow_creates == 2);
        } else {
            CHECK(stats.shadow_flush_raw == 2);
            CHECK(stats.shadow_creates == 3);
        }
    }
}

TEST_CASE("NVN storage mirror: raw writes reach guest memory without whole-pool snapshots",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsBufferDeviceAddressSupported() ||
        !vulkan->device->IsShaderInt64Supported() ||
        !vulkan->device->IsDescriptorAliasingSupported()) {
        SKIP("raw-global memory is unsupported on this Vulkan device");
    }
    namespace D = Common::DiagRequest;
    const bool initial = D::TrySwitchEnabled("TRY_STORAGE_RAW_WRITE_THROUGH");
    struct SwitchReset {
        bool initial;
        ~SwitchReset() {
            static_cast<void>(D::SetTrySwitch("TRY_STORAGE_RAW_WRITE_THROUGH", initial));
        }
    } reset{initial};
    for (const bool write_through : {false, true}) {
        REQUIRE(D::SetTrySwitch("TRY_STORAGE_RAW_WRITE_THROUGH", write_through));
        ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{.pool_mirror = 1u,
                                                          .raw_keep_entries = true});
        std::vector<u64> list;
        Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
        BindCompute(list, PROGRAM_RAW_WRITE, POOL_VA + 0x4000, 4096);
        PushRawAddress(list, POOL_VA + 0x8000);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        BindCompute2(list, PROGRAM_COPY, POOL_VA + 0x8000, POOL_VA + 0xA000, 4096);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
        rig.Run(1, std::move(list));
        if (!rig.Imported()) {
            SKIP("storage VRAM write-through requires host-imported guest pools");
        }
        REQUIRE(WordAt(rig.data, 0x4000) == 0x1234);
        REQUIRE(WordAt(rig.data, 0x8000) == 0x1234);
        REQUIRE(WordAt(rig.data, 0xA000) == 0x1235);
        REQUIRE(WordAt(rig.data, 0xA004) == 0xCDCDCDCEu);
        const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
        REQUIRE(stats.ops_failed == 0);
        REQUIRE(stats.ops_unsupported == 0);
        CHECK(stats.shadow_flush_raw == 0);
        if (write_through) {
            CHECK(stats.shadow_bytes_in == 3 * 4096);
        } else {
            CHECK(stats.shadow_bytes_in == 4096 + 64_KiB);
        }
    }
}

TEST_CASE("NVN storage VRAM refuses pools above its configured size limit", "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{
                                .try_storage_vram = true,
                                .try_storage_vram_max_bytes = 32_KiB,
                                .vtxcov = 0u});
    std::vector<u64> list;
    Dispatch(list, PROGRAM, STORAGE_VA, 4096, 1);
    rig.Run(1, std::move(list));
    if (!rig.Imported()) {
        SKIP("storage VRAM pool-size eligibility requires host-imported guest pools");
    }

    REQUIRE(WordAt(rig.data, 0x1000) == 100);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    REQUIRE(stats.ops_unsupported == 0);
    REQUIRE(stats.vram_mirrors == 0);
    REQUIRE(stats.vram_mirror_refused == 1);
}

TEST_CASE("NVN storage VRAM: a written range of a refused pool goes through a copy shadow "
          "(TRY_REFUSED_SHADOW)",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    for (const bool refused_shadow : {false, true}) {
        INFO("refused_shadow " << refused_shadow);
        ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{
                                    .try_storage_vram = true,
                                    .try_storage_vram_max_bytes = 32_KiB,
                                    .vtxcov = 0u,
                                    .refused_shadow = refused_shadow});
        constexpr u64 ARGS = POOL_VA + 0x2000;
        constexpr u64 TARGET = POOL_VA + 0x3000;
        std::vector<u64> list;
        Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
        Dispatch(list, PROGRAM_2, STORAGE_VA, 4096, 3);
        Dispatch(list, PROGRAM_ARGS, ARGS, 4096, 3);
        BindCompute(list, PROGRAM_2, TARGET, 4096);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.indirect = ARGS});
        rig.Run(1, std::move(list));
        if (!rig.Imported()) {
            SKIP("storage VRAM pool-size eligibility requires host-imported guest pools");
        }

        const u32 expected[] = {200, 201, 202, 103, 104, 105};
        for (u32 i = 0; i < 6; ++i) {
            INFO("word " << i);
            REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == expected[i]);
        }
        REQUIRE(WordAt(rig.data, 0x1000 + 6 * 4) == 0xCDCDCDCDu);
        REQUIRE(WordAt(rig.data, 0x0FFC) == 0xCDCDCDCDu);
        REQUIRE(WordAt(rig.data, 0x2000) == 1);
        REQUIRE(WordAt(rig.data, 0x2004) == 2);
        REQUIRE(WordAt(rig.data, 0x2008) == 3);
        REQUIRE(WordAt(rig.data, 0x3000) == 200);
        REQUIRE(WordAt(rig.data, 0x3004) == 0xCDCDCDCDu);
        const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
        REQUIRE(stats.ops_failed == 0);
        REQUIRE(stats.ops_unsupported == 0);
        REQUIRE(stats.vram_mirrors == 0);
        REQUIRE(stats.vram_mirror_refused == 1);
        if (refused_shadow) {
            CHECK(stats.shadow_creates == 3);
            CHECK(stats.shadow_skipped_no_room == 0);
            CHECK(stats.shadow_flush_conflict == 1);
            CHECK(stats.shadow_flush_segment == 2);
            CHECK(stats.shadow_bytes_out == 3 * 4096);
        } else {
            CHECK(stats.shadow_creates == 0);
            CHECK(stats.shadow_skipped_no_room >= 3);
        }
    }
}

namespace {

void SubmitOn(ShadowRig& rig, u32 queue, u64 seq, std::vector<u64> list) {
    PushEnd(list);
    VC::Submission submission =
        MakeSubmission(seq, std::move(list), {PROGRAM, PROGRAM_2, PROGRAM_COPY, 1});
    submission.queue = queue;
    rig.context.Submit(std::move(submission));
}

void SignalEventAt(std::vector<u64>& list, u64 address, u32 value) {
    Push(list, VC::Op::SignalEvent,
         VC::SignalEventPayload{.event_serial = 0, .event_address = address,
                                .mode = VC::EVENT_SIGNAL_WRITE, .value = value});
}

void WaitEventAt(std::vector<u64>& list, u64 address, u32 value) {
    Push(list, VC::Op::WaitEvent,
         VC::WaitEventPayload{.event_address = address, .mode = VC::EVENT_WAIT_EQUAL,
                              .value = value});
}

}

TEST_CASE("NVN storage shadow: two queues that write one range in turn see each other's results",
          "[nvn][compute]") {
    const bool imported = GENERATE(false, true);
    INFO("imported " << imported);
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = imported});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 EVENT = POOL_VA + 0x8000;
    constexpr u64 EVENT_BACK = POOL_VA + 0x8010;
    constexpr u64 COPY = POOL_VA + 0x4000;
    for (const u32 pool_mirror : {0u, 1u}) {
        INFO("pool mirror mode " << pool_mirror);
        ShadowRig rig(*vulkan, pool_mirror);
        std::vector<u64> first;
        Dispatch(first, PROGRAM, STORAGE_VA, 4096, 6);
        SignalEventAt(first, EVENT, 7);
        WaitEventAt(first, EVENT_BACK, 9);
        BindCompute2(first, PROGRAM_COPY, STORAGE_VA, COPY, 4096);
        Push(first, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
        WaitEventAt(first, EVENT_BACK, 9);
        Dispatch(first, PROGRAM, STORAGE_VA, 4096, 1);
        SubmitOn(rig, 0, 1, std::move(first));

        std::vector<u64> second;
        WaitEventAt(second, EVENT, 7);
        Dispatch(second, PROGRAM_2, STORAGE_VA, 4096, 3);
        SignalEventAt(second, EVENT_BACK, 9);
        SubmitOn(rig, 1, 2, std::move(second));
        REQUIRE(rig.context.Wait(2, 60s));

        const u32 copied[] = {201, 202, 203, 104, 105, 106};
        const u32 expected[] = {100, 201, 202, 103, 104, 105};
        for (u32 i = 0; i < 6; ++i) {
            INFO("word " << i);
            CHECK(WordAt(rig.data, 0x4000 + i * 4) == copied[i]);
            CHECK(WordAt(rig.data, 0x1000 + i * 4) == expected[i]);
        }
        const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
        CHECK(stats.ops_failed == 0);
        CHECK(stats.waits_unsatisfied == 0);
    }
}

TEST_CASE("NVN storage shadow: a pool split over host runs shadows ranges inside one run",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const bool storage_vram = GENERATE(false, true);
    const bool enabled = GENERATE(false, true);
    INFO("storage_vram " << storage_vram << " enabled " << enabled);
    constexpr u64 RUN = 64_KiB;
    constexpr u64 COPY = POOL_VA + RUN + 0x3000;
    FakeMemory memory;
    u8* first = memory.Add(POOL_VA, RUN);
    u8* second = memory.Add(POOL_VA + RUN, RUN);
    std::memset(first, 0xCD, RUN);
    std::memset(second, 0xCD, RUN);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr,
                                 {.early_submit = false,
                                  .try_storage_vram = storage_vram,
                                  .refused_shadow = enabled});
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 2 * RUN, .flags = POOL_CPU_CACHED});
    context.CreateProgram(
        MakeProgram(PROGRAM, FillProgramBase(0x20, 100), {.uniform = 1, .storage = 1}));
    context.CreateProgram(
        MakeProgram(PROGRAM_2, FillProgramBase(0x20, 200), {.uniform = 1, .storage = 1}));
    context.CreateProgram(
        MakeProgram(PROGRAM_COPY, CopyPlusOneProgram(), {.uniform = 1, .storage = 2}));
    u64 seq = 0;
    const auto run = [&](std::vector<u64> list) {
        PushEnd(list);
        context.Submit(
            MakeSubmission(++seq, std::move(list), {1, PROGRAM, PROGRAM_2, PROGRAM_COPY}));
        REQUIRE(context.Wait(seq, 20s));
    };
    const u64 target = POOL_VA + RUN + 0x1000;
    std::vector<u64> list;
    Dispatch(list, PROGRAM, target, 4096, 6);
    Dispatch(list, PROGRAM_2, target, 4096, 3);
    Push(list, VC::Op::CopyBufferToBuffer,
         VC::CopyBufferToBufferPayload{.src = target, .dst = COPY, .size = 32});
    run(std::move(list));
    if (context.Stats().pools_split_imported == 0) {
        SKIP("device could not import split runs");
    }
    const u32 expected[] = {200, 201, 202, 103, 104, 105, 0xCDCDCDCDu};
    for (u32 i = 0; i < 7; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(second, 0x1000 + i * 4) == expected[i]);
        REQUIRE(WordAt(second, 0x3000 + i * 4) == expected[i]);
    }
    REQUIRE(WordAt(second, 0x0FFC) == 0xCDCDCDCDu);
    REQUIRE(WordAt(second, 0x2000) == 0xCDCDCDCDu);
    REQUIRE(WordAt(first, 0x1000) == 0xCDCDCDCDu);
    CHECK(context.Stats().shadow_creates == (enabled ? 1 : 0));

    const u32 guest_word = 0x12345678;
    memory.CpuWrite(target + 4 * 4, &guest_word, sizeof(guest_word));
    list.clear();
    Dispatch(list, PROGRAM, target, 4096, 2);
    Dispatch(list, PROGRAM_2, target + 16 * 4, 4096, 3);
    run(std::move(list));
    REQUIRE(WordAt(second, 0x1000) == 100);
    REQUIRE(WordAt(second, 0x1008) == 202);
    REQUIRE(WordAt(second, 0x1010) == guest_word);
    REQUIRE(WordAt(second, 0x1040) == 200);
    CHECK(context.Stats().shadow_creates == (enabled ? 3 : 0));

    list.clear();
    Dispatch(list, PROGRAM, target, 4096, 3);
    BindCompute2(list, PROGRAM_COPY, target, POOL_VA + 0x4000, 4096);
    Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 3, .y = 1, .z = 1});
    run(std::move(list));
    for (u32 i = 0; i < 3; ++i) {
        INFO("copied word " << i);
        REQUIRE(WordAt(second, 0x1000 + i * 4) == 100 + i);
        REQUIRE(WordAt(first, 0x4000 + i * 4) == 101 + i);
    }

    const u64 creates = context.Stats().shadow_creates;
    list.clear();
    Dispatch(list, PROGRAM, POOL_VA + RUN - 256, 4096, 66);
    run(std::move(list));
    REQUIRE(WordAt(first, RUN - 256) == 100);
    REQUIRE(WordAt(first, RUN - 4) == 163);
    REQUIRE(WordAt(second, 0) == 164);
    REQUIRE(WordAt(second, 4) == 165);
    CHECK(context.Stats().shadow_creates == creates);
    REQUIRE(context.Stats().ops_failed == 0);
    REQUIRE(context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN storage shadow: the write-back keeps words another view of the memory wrote",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const bool storage_vram = GENERATE(false, true);
    INFO("storage_vram " << storage_vram);
    constexpr u64 RUN = 64_KiB;
    constexpr u64 ALIAS_VA = POOL_VA + 0x1000'0000;
    constexpr u64 TARGET = RUN + 0x1000;
    FakeMemory memory;
    u8* first = memory.Add(POOL_VA, RUN, 64_KiB);
    u8* second = memory.Add(POOL_VA + RUN, RUN, 64_KiB);
    std::memset(first, 0xCD, RUN);
    std::memset(second, 0xCD, RUN);
    memory.Alias(ALIAS_VA, second, RUN);
    const u32 fresh = 0x12345678;
    std::memcpy(second + 0x8000, &fresh, sizeof(fresh));
    Vulkan::Nvn::Context context(
        *vulkan->device, vulkan->submit_mutex, nullptr,
        {.early_submit = false, .try_storage_vram = storage_vram, .refused_shadow = true});
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 2 * RUN, .flags = POOL_CPU_CACHED});
    context.CreatePool(
        {.serial = 2, .guest_address = ALIAS_VA, .size = RUN, .flags = POOL_CPU_CACHED});
    context.CreateProgram(
        MakeProgram(PROGRAM, FillProgramBase(0x20, 100), {.uniform = 1, .storage = 1}));
    std::vector<u64> list;
    Dispatch(list, PROGRAM, POOL_VA + TARGET, 4096, 6);
    Push(list, VC::Op::CopyBufferToBuffer,
         VC::CopyBufferToBufferPayload{
             .src = ALIAS_VA + 0x8000, .dst = ALIAS_VA + 0x1000 + 20 * 4, .size = 4});
    PushEnd(list);
    context.Submit(MakeSubmission(1, std::move(list), {1, 2, PROGRAM}));
    REQUIRE(context.Wait(1, 20s));
    const Vulkan::Nvn::ContextStats stats = context.Stats();
    if (stats.pools_split_imported == 0 || stats.pools_imported == 0) {
        SKIP("device could not import both views");
    }
    REQUIRE(stats.ops_failed == 0);
    REQUIRE(stats.ops_unsupported == 0);
    REQUIRE(stats.shadow_creates == 1);
    for (u32 i = 0; i < 6; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(second, 0x1000 + i * 4) == 100 + i);
    }
    REQUIRE(WordAt(second, 0x1000 + 6 * 4) == 0xCDCDCDCDu);
    REQUIRE(WordAt(second, 0x1000 + 20 * 4) == fresh);
}

TEST_CASE("NVN pool mirror: a written range stays in VRAM across submissions",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan, 1);
    std::vector<u64> first;
    Dispatch(first, PROGRAM, STORAGE_VA, 4096, 6);
    rig.Run(1, std::move(first));
    for (u32 i = 0; i < 6; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == 100 + i);
    }
    REQUIRE(WordAt(rig.data, 0x1000 + 6 * 4) == 0xCDCDCDCDu);
    REQUIRE(WordAt(rig.data, 0x0FFC) == 0xCDCDCDCDu);
    std::vector<u64> second;
    Dispatch(second, PROGRAM_2, STORAGE_VA, 4096, 3);
    rig.Run(2, std::move(second));

    const u32 expected[] = {200, 201, 202, 103, 104, 105};
    for (u32 i = 0; i < 6; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == expected[i]);
    }
    REQUIRE(WordAt(rig.data, 0x1000 + 6 * 4) == 0xCDCDCDCDu);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    REQUIRE(stats.ops_unsupported == 0);
    if (rig.Imported()) {
        CHECK(stats.vram_mirrors == 1);
        CHECK(stats.vram_write_ranges == 2);
        CHECK(stats.vram_copy_in_bytes == 4096);
        CHECK(stats.shadow_flush_segment == 2);
        CHECK(stats.vram_write_backs_plain == 0);
    }
}

TEST_CASE("NVN pool mirror: a page the guest CPU wrote is copied in again before a read",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan, 1);
    constexpr u64 SOURCE = POOL_VA + 0x1000;
    constexpr u64 TARGET = POOL_VA + 0x3000;
    std::vector<u64> first;
    Dispatch(first, PROGRAM, SOURCE, 4096, 6);
    rig.Run(1, std::move(first));
    const u32 guest_word = 0x12345678;
    rig.memory.CpuWrite(SOURCE + 2 * 4, &guest_word, sizeof(guest_word));
    std::vector<u64> second;
    BindCompute2(second, PROGRAM_COPY, SOURCE, TARGET, 4096);
    Push(second, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
    rig.Run(2, std::move(second));

    const u32 expected[] = {101, 102, guest_word + 1, 104, 105, 106};
    for (u32 i = 0; i < 6; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(rig.data, 0x3000 + i * 4) == expected[i]);
    }
    REQUIRE(WordAt(rig.data, 0x3000 + 6 * 4) == 0xCDCDCDCDu);
    REQUIRE(WordAt(rig.data, 0x1000 + 2 * 4) == guest_word);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    REQUIRE(stats.ops_unsupported == 0);
    if (rig.Imported()) {
        CHECK(stats.vram_copy_in_bytes == 3 * 4096);
        CHECK(stats.vram_bindings >= 3);
    }
}

TEST_CASE("NVN pool mirror: a guest flush only copies in the pages the guest wrote",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 SOURCE = POOL_VA + 0x1000;
    constexpr u64 TARGET = POOL_VA + 0x3000;
    enum class After { Nothing, GuestWrite, HostWrite };
    struct Case {
        std::optional<bool> flush_tracked;
        After after;
    };
    const char* const env = std::getenv("EDEN_NX2_TRY_FLUSH_TRACKED");
    const bool default_on = env == nullptr || *env == '\0' || std::string_view{env} != "0";
    for (const Case test : {Case{false, After::Nothing}, Case{true, After::Nothing},
                            Case{true, After::GuestWrite}, Case{true, After::HostWrite},
                            Case{std::nullopt, After::Nothing},
                            Case{std::nullopt, After::GuestWrite}}) {
        const bool tracked = test.flush_tracked.value_or(default_on);
        INFO("flush_tracked " << (test.flush_tracked ? static_cast<int>(*test.flush_tracked) : -1)
                              << " after " << static_cast<int>(test.after));
        ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{.pool_mirror = 1u,
                                                           .flush_tracked = test.flush_tracked});
        std::vector<u64> first;
        Dispatch(first, PROGRAM, SOURCE, 4096, 6);
        rig.Run(1, std::move(first));
        const u32 word = 0x12345678;
        u32 expected[] = {101, 102, 103, 104, 105, 106};
        switch (test.after) {
        case After::Nothing:
            rig.context.NotifyCpuWrite(SOURCE, 4096);
            break;
        case After::GuestWrite:
            rig.memory.CpuWrite(SOURCE + 2 * 4, &word, sizeof(word));
            rig.context.NotifyCpuWrite(SOURCE, 4096);
            expected[2] = word + 1;
            break;
        case After::HostWrite:
            REQUIRE(rig.memory.Write(SOURCE + 2 * 4, &word, sizeof(word)));
            rig.context.NotifyHostWrite(SOURCE + 2 * 4, 4);
            expected[2] = word + 1;
            break;
        }
        std::vector<u64> second;
        BindCompute2(second, PROGRAM_COPY, SOURCE, TARGET, 4096);
        Push(second, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
        rig.Run(2, std::move(second));
        for (u32 i = 0; i < 6; ++i) {
            INFO("word " << i);
            REQUIRE(WordAt(rig.data, 0x3000 + i * 4) == expected[i]);
        }
        const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
        REQUIRE(stats.ops_failed == 0);
        if (rig.Imported()) {
            const bool copied_again = !tracked || test.after != After::Nothing;
            CHECK(stats.vram_copy_in_bytes == (copied_again ? 3u : 2u) * 4096);
            if (tracked && test.after == After::Nothing) {
                CHECK(stats.vram_flush_pages_kept == 1);
                CHECK(stats.vram_flush_pages_taken == 0);
            }
        }
    }
}

TEST_CASE("NVN pool mirror: a replay write through the pool's buffer is copied in again",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan, 1);
    constexpr u64 SOURCE = POOL_VA + 0x1000;
    constexpr u64 TARGET = POOL_VA + 0x3000;
    std::vector<u64> list;
    BindCompute2(list, PROGRAM_COPY, SOURCE, TARGET, 4096);
    Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 4, .y = 1, .z = 1});
    Push(list, VC::Op::ClearBuffer, VC::ClearBufferPayload{.address = SOURCE, .size = 16, .value = 7});
    BindCompute2(list, PROGRAM_COPY, SOURCE, TARGET + 0x100, 4096 - 0x100);
    Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 4, .y = 1, .z = 1});
    rig.Run(1, std::move(list));

    for (u32 i = 0; i < 4; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(rig.data, 0x3000 + i * 4) == 0xCDCDCDCEu);
        REQUIRE(WordAt(rig.data, 0x3100 + i * 4) == 8);
        REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == 7);
    }
    REQUIRE(rig.context.Stats().ops_failed == 0);
}

TEST_CASE("NVN pool mirror: indirect group counts a dispatch wrote are read from the mirror",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan, 1);
    constexpr u64 ARGS = POOL_VA + 0x2000;
    constexpr u64 TARGET = POOL_VA + 0x3000;
    std::vector<u64> list;
    Dispatch(list, PROGRAM_ARGS, ARGS, 4096, 3);
    BindCompute(list, PROGRAM_2, TARGET, 4096);
    Push(list, VC::Op::Dispatch, VC::DispatchPayload{.indirect = ARGS});
    rig.Run(1, std::move(list));

    REQUIRE(WordAt(rig.data, 0x2000) == 1);
    REQUIRE(WordAt(rig.data, 0x2004) == 2);
    REQUIRE(WordAt(rig.data, 0x2008) == 3);
    REQUIRE(WordAt(rig.data, 0x3000) == 200);
    REQUIRE(WordAt(rig.data, 0x3004) == 0xCDCDCDCDu);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    if (rig.Imported()) {
        CHECK(stats.shadow_flush_conflict == 0);
        CHECK(stats.vram_bindings >= 3);
    }
}

TEST_CASE("NVN pool mirror: a copy in the same submission reads what the dispatch wrote",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan, 1);
    std::vector<u64> list;
    Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
    Push(list, VC::Op::CopyBufferToBuffer,
         VC::CopyBufferToBufferPayload{.src = STORAGE_VA, .dst = POOL_VA + 0x3000, .size = 32});
    Dispatch(list, PROGRAM_2, STORAGE_VA, 4096, 2);
    rig.Run(1, std::move(list));

    for (u32 i = 0; i < 6; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(rig.data, 0x3000 + i * 4) == 100 + i);
        REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == (i < 2 ? 200 + i : 100 + i));
    }
    REQUIRE(WordAt(rig.data, 0x3000 + 6 * 4) == 0xCDCDCDCDu);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    if (rig.Imported()) {
        CHECK(stats.shadow_flush_conflict == 1);
        CHECK(stats.shadow_flush_segment == 1);
        CHECK(stats.vram_copy_in_bytes == 4096);
    }
}

TEST_CASE("NVN pool mirror: without CPU write tracking pools stay in guest memory",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan, 1);
    rig.memory.tracking = false;
    std::vector<u64> list;
    Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
    rig.Run(1, std::move(list));
    for (u32 i = 0; i < 6; ++i) {
        REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == 100 + i);
    }
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    CHECK(stats.vram_mirrors == 0);
    if (rig.Imported()) {
        CHECK(stats.vram_mirror_refused == 1);
    }
}


TEST_CASE("NVN compute: an R32UI image view of an RGB9E5 texture takes the shader's stores",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    u8* texels = memory.Add(TEXTURE_POOL_VA, 1_MiB);
    constexpr u32 INITIAL_WORD = 0x80402010;
    const bool partial = GENERATE(false, true);
    if (partial) {
        std::memcpy(texels + 3 * sizeof(u32), &INITIAL_WORD, sizeof(INITIAL_WORD));
    }
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                        .flags = partial ? static_cast<u32>(POOL_CPU_CACHED)
                                         : 1u });
    constexpr s32 NVN_FORMAT_RGB9E5F = 0x40;
    constexpr u16 NVN_FORMAT_R32UI = 0x0B;
    constexpr u32 WIDTH = 4;
    VC::TextureDesc texture{};
    texture.target = 1;
    texture.format = NVN_FORMAT_RGB9E5F;
    texture.width = WIDTH;
    texture.height = 1;
    texture.depth = 1;
    texture.levels = 1;
    texture.serial = 10;
    texture.pool_serial = 2;
    texture.pool_offset = 0;
    context.CreateTexture(texture);
    VC::TextureDesc view = texture;
    view.serial = 11;
    view.view_of = 10;
    view.view.set_format = 1;
    view.view.format = NVN_FORMAT_R32UI;
    context.CreateTexture(view);

    constexpr Inst SustP2D{{0x00007b9b, 0x60000402, 0x00100f00, 0x000fe200}};
    const std::array<Inst, 5> program{
        {S2R(0, SR_CTAID_X), AddImm(1, 255, 0), AddImm(2, 0, 0x88000000), SustP2D, Exit}};
    context.CreateProgram(MakeProgram(PROGRAM, program, {.images = 1}));

    constexpr u32 IMAGE_ID = 5;
    std::vector<u64> list;
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = PROGRAM, .stages = 1u << 5});
    const u64 handle = IMAGE_ID;
    Push(list, VC::Op::BindImages, VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
    const u32 written = partial ? WIDTH - 1 : WIDTH;
    Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = written, .y = 1, .z = 1});
    VC::CopyBufferTexturePayload copy{};
    copy.buffer = POOL_VA + 0x1000;
    copy.texture = {.serial = 10, .level = 0, .layer = 0};
    copy.region = {0, 0, 0, static_cast<s32>(WIDTH), 1, 1};
    Push(list, VC::Op::CopyTextureToBuffer, copy);
    PushEnd(list);
    VC::Submission submission = MakeSubmission(1, std::move(list), {PROGRAM, 10, 11, 1, 2});
    std::vector<u64> ids(IMAGE_ID + 1, 0);
    ids[IMAGE_ID] = 11;
    submission.texture_pool_snapshot =
        VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::move(ids))};
    context.Submit(std::move(submission));
    REQUIRE(context.Wait(1, 60s));

    const Vulkan::Nvn::ContextStats stats = context.Stats();
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
    for (u32 x = 0; x < WIDTH; ++x) {
        INFO("texel " << x);
        CHECK(WordAt(data, 0x1000 + x * 4) == (x < written ? 0x88000000u + x : INITIAL_WORD));
    }
}

namespace {

std::array<Inst, 12> SampleTextureRedProgram() {
    const std::array<Inst, 12> reader{{
        S2R(0, SR_CTAID_X),
        {{0x00027245, 0x00000000, 0x00201000, 0x000fe400}},
        {{0x02047421, 0x3f000000, 0x00010000, Sched}},
        {{0x04047820, 0x3e800000, 0x00410000, Sched}},
        AddImm(3, 255, 0x3f000000),
        {{0x04047b60, 0x30000803, 0x049e01ff, 0x000f4800}},
        MovC0(6, 0x10),
        MovC0(7, 0x14),
        MulImm(5, 0, 4),
        Add(6, 6, 5),
        Stg(6, 4),
        Exit,
    }};
    return reader;
}

}

TEST_CASE("NVN compute: a typed copy of a storage image is made again after stores that keep its layout",
          "[nvn][compute][feedback-contents]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                        .flags = 1 });
    constexpr s32 NVN_FORMAT_R32F = 0x0A;
    constexpr u32 WIDTH = 4;
    VC::TextureDesc texture{};
    texture.target = 1;
    texture.format = NVN_FORMAT_R32F;
    texture.width = WIDTH;
    texture.height = 1;
    texture.depth = 1;
    texture.levels = 1;
    texture.serial = 10;
    texture.pool_serial = 2;
    texture.pool_offset = 0;
    context.CreateTexture(texture);
    VC::SamplerDesc sampler{};
    sampler.min_filter = 0;
    sampler.mag_filter = 0;
    sampler.wrap_s = 7;
    sampler.wrap_t = 7;
    sampler.wrap_r = 7;
    sampler.serial = 20;
    context.CreateSampler(sampler);

    constexpr u32 LOW = 0x3e800000;
    constexpr u32 HIGH = 0x3f400000;
    constexpr Inst SustP2D{{0x00007b9b, 0x60000402, 0x00100f00, 0x000fe200}};
    constexpr u64 WRITE_LOW = 301;
    constexpr u64 WRITE_HIGH = 302;
    constexpr u64 READ = 303;
    for (const auto& [serial, base] : {std::pair{WRITE_LOW, LOW}, std::pair{WRITE_HIGH, HIGH}}) {
        const std::array<Inst, 5> writer{
            {S2R(0, SR_CTAID_X), AddImm(1, 255, 0), AddImm(2, 0, base), SustP2D, Exit}};
        context.CreateProgram(MakeProgram(serial, writer, {.images = 1}));
    }
    const std::array<Inst, 13> reader{{
        S2R(0, SR_CTAID_X),
        {{0x00027245, 0x00000000, 0x00201000, 0x000fe400}},
        {{0x02047421, 0x3f000000, 0x00010000, Sched}},
        {{0x04047820, 0x3e800000, 0x00410000, Sched}},
        AddImm(3, 255, 0x3f000000),
        AddImm(6, 255, 0x3f000000),
        {{0x04047b60, 0x50800803, 0x049e01ff, 0x000f4800}},
        MovC0(6, 0x10),
        MovC0(7, 0x14),
        MulImm(5, 0, 4),
        Add(6, 6, 5),
        Stg(6, 4),
        Exit,
    }};
    context.CreateProgram(
        MakeProgram(READ, reader, {.storage = 1, .textures = 1}));

    constexpr u32 IMAGE_ID = 5;
    constexpr u32 TEXTURE_ID = 6;
    constexpr u32 SAMPLER_ID = 1;
    const auto write = [&](std::vector<u64>& list, u64 program) {
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = program, .stages = 1u << 5});
        const u64 handle = IMAGE_ID;
        Push(list, VC::Op::BindImages, VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = WIDTH, .y = 1, .z = 1});
    };
    const auto read = [&](std::vector<u64>& list, u64 output) {
        BindCompute(list, READ, output, WIDTH * 4);
        const u64 handle = TEXTURE_ID | u64{SAMPLER_ID} << 20;
        Push(list, VC::Op::BindTextures, VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = WIDTH, .y = 1, .z = 1});
    };
    const auto barrier = [](std::vector<u64>& list) {
        Push(list, VC::Op::Barrier, VC::BarrierPayload{.bits = 0x11});
    };
    const auto submit = [&](u64 seq, std::vector<u64> list) {
        PushEnd(list);
        VC::Submission submission =
            MakeSubmission(seq, std::move(list), {WRITE_LOW, WRITE_HIGH, READ, 10, 20, 1, 2});
        std::vector<u64> textures(TEXTURE_ID + 1, 0);
        textures[IMAGE_ID] = 10;
        textures[TEXTURE_ID] = 10;
        submission.texture_pool_snapshot =
            VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::move(textures))};
        submission.sampler_pool_snapshot = VC::IdSnapshot{
            std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
        context.Submit(std::move(submission));
        REQUIRE(context.Wait(seq, 60s));
    };
    const auto row = [&](std::string_view reason) {
        std::vector<VC::SinkStat> rows;
        context.CollectStats(rows);
        for (const VC::SinkStat& stat : rows) {
            if (stat.reason == reason) {
                return stat.count;
            }
        }
        FAIL("no stat row " << reason);
        return u64{0};
    };
    constexpr std::string_view TRANSITIONS = "image layout transitions (one barrier entry each)";
    constexpr std::string_view COPIES =
        "placeholder 1x1x1 2D sampled as 3D/cube (typed copy bound)";

    u64 seq = 0;
    const auto store = [&](u64 program) {
        std::vector<u64> list;
        write(list, program);
        barrier(list);
        submit(++seq, std::move(list));
    };
    const auto check = [&](u32 base) {
        const u64 offset = 0x1000 + seq * 0x100;
        std::vector<u64> list;
        read(list, POOL_VA + offset);
        barrier(list);
        submit(++seq, std::move(list));
        for (u32 x = 0; x < WIDTH; ++x) {
            CAPTURE(seq, x);
            CHECK(WordAt(data, offset + x * 4) == base + x);
        }
    };
    store(WRITE_LOW);
    check(LOW);
    CHECK(row(COPIES) == 1);
    check(LOW);
    CHECK(row(COPIES) == 1);

    store(WRITE_LOW);
    const u64 transitions = row(TRANSITIONS);
    store(WRITE_HIGH);
    CHECK(row(TRANSITIONS) == transitions);
    check(HIGH);
    CHECK(row(COPIES) == 2);
    check(HIGH);
    CHECK(row(COPIES) == 2);
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN compute: an image written as a storage image is sampled in GENERAL, ordered by the "
          "game's barrier",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                        .flags = 1 });
    constexpr s32 NVN_FORMAT_R32F = 0x0A;
    constexpr u32 WIDTH = 4;
    VC::TextureDesc texture{};
    texture.target = 1;
    texture.format = NVN_FORMAT_R32F;
    texture.width = WIDTH;
    texture.height = 1;
    texture.depth = 1;
    texture.levels = 1;
    texture.serial = 10;
    texture.pool_serial = 2;
    texture.pool_offset = 0;
    context.CreateTexture(texture);
    VC::SamplerDesc sampler{};
    sampler.min_filter = 0;
    sampler.mag_filter = 0;
    sampler.wrap_s = 7;
    sampler.wrap_t = 7;
    sampler.wrap_r = 7;
    sampler.serial = 20;
    context.CreateSampler(sampler);

    constexpr u32 LOW = 0x3e800000;
    constexpr u32 HIGH = 0x3f400000;
    constexpr Inst SustP2D{{0x00007b9b, 0x60000402, 0x00100f00, 0x000fe200}};
    constexpr u64 WRITE_LOW = 301;
    constexpr u64 WRITE_HIGH = 302;
    constexpr u64 READ = 303;
    for (const auto& [serial, base] : {std::pair{WRITE_LOW, LOW}, std::pair{WRITE_HIGH, HIGH}}) {
        const std::array<Inst, 5> writer{
            {S2R(0, SR_CTAID_X), AddImm(1, 255, 0), AddImm(2, 0, base), SustP2D, Exit}};
        context.CreateProgram(MakeProgram(serial, writer, {.images = 1}));
    }
    context.CreateProgram(
        MakeProgram(READ, SampleTextureRedProgram(), {.storage = 1, .textures = 1}));

    constexpr u32 IMAGE_ID = 5;
    constexpr u32 TEXTURE_ID = 6;
    constexpr u32 SAMPLER_ID = 1;
    const auto write = [&](std::vector<u64>& list, u64 program) {
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = program, .stages = 1u << 5});
        const u64 handle = IMAGE_ID;
        Push(list, VC::Op::BindImages, VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = WIDTH, .y = 1, .z = 1});
    };
    const auto read = [&](std::vector<u64>& list, u64 output) {
        BindCompute(list, READ, output, WIDTH * 4);
        const u64 handle = TEXTURE_ID | u64{SAMPLER_ID} << 20;
        Push(list, VC::Op::BindTextures, VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = WIDTH, .y = 1, .z = 1});
    };
    const auto barrier = [](std::vector<u64>& list) {
        Push(list, VC::Op::Barrier, VC::BarrierPayload{.bits = 0x11});
    };
    const auto submit = [&](u64 seq, std::vector<u64> list) {
        PushEnd(list);
        VC::Submission submission =
            MakeSubmission(seq, std::move(list), {WRITE_LOW, WRITE_HIGH, READ, 10, 20, 1, 2});
        std::vector<u64> textures(TEXTURE_ID + 1, 0);
        textures[IMAGE_ID] = 10;
        textures[TEXTURE_ID] = 10;
        submission.texture_pool_snapshot =
            VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::move(textures))};
        submission.sampler_pool_snapshot = VC::IdSnapshot{
            std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
        context.Submit(std::move(submission));
        REQUIRE(context.Wait(seq, 60s));
    };
    const auto row = [&](std::string_view reason) {
        std::vector<VC::SinkStat> rows;
        context.CollectStats(rows);
        for (const VC::SinkStat& stat : rows) {
            if (stat.reason == reason) {
                return stat.count;
            }
        }
        FAIL("no stat row " << reason);
        return u64{0};
    };
    constexpr std::string_view TRANSITIONS = "image layout transitions (one barrier entry each)";
    constexpr std::string_view IN_GENERAL = "sampled bindings left in GENERAL (no layout transition)";

    std::vector<u64> first;
    write(first, WRITE_LOW);
    submit(1, std::move(first));
    const u64 transitions = row(TRANSITIONS);
    CHECK(transitions >= 1);

    constexpr u64 OUT_LOW = POOL_VA + 0x1000;
    constexpr u64 OUT_HIGH = POOL_VA + 0x2000;
    std::vector<u64> chain;
    barrier(chain);
    read(chain, OUT_LOW);
    write(chain, WRITE_HIGH);
    barrier(chain);
    read(chain, OUT_HIGH);
    submit(2, std::move(chain));

    const Vulkan::Nvn::ContextStats stats = context.Stats();
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
    CHECK(row("descriptors_unsupported") == 0);
    CHECK(row(TRANSITIONS) == transitions);
    CHECK(row(IN_GENERAL) == 2);
    for (u32 x = 0; x < WIDTH; ++x) {
        INFO("texel " << x);
        CHECK(WordAt(data, 0x1000 + x * 4) == LOW + x);
        CHECK(WordAt(data, 0x2000 + x * 4) == HIGH + x);
    }
}

TEST_CASE("NVN smart BC: the first sample uses the recompressed image view", "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan || vulkan->device->IsOptimalAstcSupported() ||
        !Vulkan::Nvn::BcGpuEncoder::Supported(*vulkan->device) ||
        !Vulkan::Nvn::BcGpuEncoder::SupportsBc45(*vulkan->device)) {
        SKIP("requires ASTC recompression with smart BC formats");
    }
    FakeMemory memory;
    u8* output = memory.Add(POOL_VA, 64_KiB);
    u8* astc = memory.Add(TEXTURE_POOL_VA, 1_MiB);
    constexpr std::array<u8, 16> block{
        0xfc, 0xfd, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0x00, 0x80, 0x00, 0x80, 0x00, 0x80, 0xff, 0xff,
    };
    std::memcpy(astc, block.data(), block.size());
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
    context.CreatePool(
        {.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB, .flags = POOL_CPU_CACHED});
    VC::TextureDesc texture{};
    texture.target = 1;
    texture.format = 0x79;
    texture.width = 4;
    texture.height = 4;
    texture.depth = 1;
    texture.levels = 1;
    texture.serial = 10;
    texture.pool_serial = 2;
    context.CreateTexture(texture);
    VC::SamplerDesc sampler{};
    sampler.serial = 20;
    sampler.wrap_s = sampler.wrap_t = sampler.wrap_r = 7;
    context.CreateSampler(sampler);

    constexpr u64 SAMPLE_PROGRAM = 303;
    context.CreateProgram(
        MakeProgram(SAMPLE_PROGRAM, SampleTextureRedProgram(), {.storage = 1, .textures = 1}));
    const auto sample = [&](u64 seq, u64 texture_serial, f32 expected) {
        std::vector<u64> list;
        BindCompute(list, SAMPLE_PROGRAM, POOL_VA + seq * 0x1000, 16);
        const u64 handle = 1 | u64{1} << 20;
        Push(list, VC::Op::BindTextures, VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 4, .y = 1, .z = 1});
        PushEnd(list);
        VC::Submission submission =
            MakeSubmission(seq, std::move(list), {SAMPLE_PROGRAM, texture_serial, 20, 1, 2});
        submission.texture_pool_snapshot = VC::IdSnapshot{
            std::make_shared<const std::vector<u64>>(std::vector<u64>{0, texture_serial})};
        submission.sampler_pool_snapshot =
            VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
        context.Submit(std::move(submission));
        REQUIRE(context.Wait(seq, 60s));
        f32 observed{};
        std::memcpy(&observed, output + seq * 0x1000, sizeof(observed));
        CHECK(observed > expected - 0.03f);
        CHECK(observed < expected + 0.03f);
    };
    sample(1, 10, 0.5f);

    VC::TextureDesc srgb = texture;
    srgb.serial = 11;
    srgb.view_of = texture.serial;
    srgb.view.set_format = true;
    srgb.view.format = 0x87;
    context.CreateTexture(srgb);
    sample(2, 11, 0.214f);
}

TEST_CASE("NVN smart BC: a texture in use moves to BC7 in the background and back when it changes",
          "[nvn][compute][standin-upgrade]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan || vulkan->device->IsOptimalAstcSupported() ||
        !Vulkan::Nvn::BcGpuEncoder::Supported(*vulkan->device) ||
        !Vulkan::Nvn::BcGpuEncoder::SupportsBc7(*vulkan->device)) {
        SKIP("requires ASTC recompression with BC7");
    }
    constexpr u32 SIZE = 1024;
    constexpr u32 BLOCKS = SIZE / 8;
    constexpr s32 ASTC_8X8 = 0x80;
    FakeMemory memory;
    u8* output = memory.Add(POOL_VA, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    const auto red = [](u32 column, u32 seed) { return 4 + 8 * ((column / 32 + seed) % 4); };
    const auto fill = [&](u32 seed) {
        const Vulkan::Nvn::TextureLayoutDesc desc{
            .target = 1, .format = ASTC_8X8, .width = SIZE, .height = SIZE, .depth = 1,
            .levels = 1};
        const auto layout = Vulkan::Nvn::ComputeTextureLayout(desc);
        REQUIRE(layout.size <= 1_MiB);
        u32 tile_height = 0;
        u32 tile_depth = 0;
        Vulkan::Nvn::TextureLevelTiles(desc, 0, tile_height, tile_depth);
        std::vector<u8> linear(size_t{BLOCKS} * BLOCKS * 16);
        for (u32 i = 0; i < BLOCKS * BLOCKS; ++i) {
            const u8 value = static_cast<u8>(red(i % BLOCKS, seed));
            const std::array<u8, 16> block{0xfc, 0xfd, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                           value, value, 0x32, 0x32, 0x5a, 0x5a, 0xff, 0xff};
            std::memcpy(&linear[size_t{i} * 16], block.data(), block.size());
        }
        std::vector<u8> tiled(static_cast<size_t>(layout.size));
        Tegra::Texture::SwizzleTexture(tiled, linear, 16, BLOCKS, BLOCKS, 1, tile_height,
                                       tile_depth, 0, true);
        memory.CpuWrite(TEXTURE_POOL_VA, tiled.data(), tiled.size());
    };
    fill(0);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
    context.CreatePool(
        {.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB, .flags = POOL_CPU_CACHED});
    VC::TextureDesc texture{};
    texture.target = 1;
    texture.format = ASTC_8X8;
    texture.width = texture.height = SIZE;
    texture.depth = texture.levels = 1;
    texture.serial = 10;
    texture.pool_serial = 2;
    context.CreateTexture(texture);
    VC::SamplerDesc sampler{};
    sampler.serial = 20;
    sampler.wrap_s = sampler.wrap_t = sampler.wrap_r = 7;
    context.CreateSampler(sampler);
    constexpr u64 SAMPLE_PROGRAM = 303;
    context.CreateProgram(
        MakeProgram(SAMPLE_PROGRAM, SampleTextureRedProgram(), {.storage = 1, .textures = 1}));

    u64 seq = 0;
    const auto error = [&](u32 seed) {
        std::vector<u64> list;
        BindCompute(list, SAMPLE_PROGRAM, POOL_VA + 0x1000, 16);
        const u64 handle = 1 | u64{1} << 20;
        Push(list, VC::Op::BindTextures, VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 4, .y = 1, .z = 1});
        PushEnd(list);
        VC::Submission submission =
            MakeSubmission(++seq, std::move(list), {SAMPLE_PROGRAM, 10, 20, 1, 2});
        submission.texture_pool_snapshot =
            VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 10})};
        submission.sampler_pool_snapshot =
            VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
        context.Submit(std::move(submission));
        REQUIRE(context.Wait(seq, 60s));
        std::array<f32, 4> observed{};
        std::memcpy(observed.data(), output + 0x1000, sizeof(observed));
        f32 worst = 0.0f;
        for (u32 x = 0; x < 4; ++x) {
            const f32 want = static_cast<f32>(red((2 * x + 1) * BLOCKS / 8, seed));
            worst = (std::max)(worst, std::abs(observed[x] * 255.0f - want));
            UNSCOPED_INFO("sample " << x << ": " << observed[x] * 255.0f << ", wanted " << want);
        }
        return worst;
    };
    const auto upgrades = [&] {
        const std::string text = context.DescribeState();
        constexpr std::string_view KEY = "bc7_upgrades(done/dropped/MiB/gpu_ms)=";
        const size_t at = text.find(KEY);
        REQUIRE(at != std::string::npos);
        return std::strtoul(text.c_str() + at + KEY.size(), nullptr, 10);
    };
    const auto present_until = [&](unsigned long done, u32 most, u32 seed) {
        for (u32 i = 0; i < most; ++i) {
            context.Present({.seq = ++seq, .queue = 0});
            if (i % 10 == 9) {
                REQUIRE(error(seed) <= 5.0f);
                if (upgrades() >= done) {
                    return i + 1;
                }
            }
        }
        return most;
    };
    const f32 first = error(0);
    CHECK(first > 2.0f);
    CHECK(present_until(1, 50, 0) == 50);
    CHECK(upgrades() == 0);
    const u32 presents = 50 + present_until(1, 1000, 0);
    const bool enabled = upgrades() != 0;
    const f32 upgraded = error(0);
    CHECK(upgraded <= (enabled ? 1.0f : 5.0f));
    WARN("largest red error of 255: first format " << first << ", BC7 " << upgraded << " after "
                                                     << presents << " presents");

    fill(1);
    f32 changed = error(1);
    u32 noticed = 0;
    while (changed > 5.0f && noticed < 1000) {
        context.Present({.seq = ++seq, .queue = 0});
        ++noticed;
        changed = error(1);
    }
    WARN("the rewritten texture showed after " << noticed << " presents");
    CHECK(changed > 2.0f);
    CHECK(changed <= 5.0f);
    if (!enabled) {
        SKIP("BC7 upgrades are off or have no room: " + context.DescribeState());
    }
    CHECK(present_until(2, 200, 1) == 200);
    CHECK(upgrades() == 1);
    present_until(2, 1000, 1);
    CHECK(upgrades() == 2);
    CHECK(error(1) <= 1.0f);
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN compute: a texture view selects depth or stencil", "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* output = memory.Add(POOL_VA, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB, .flags = 1});
    VC::TextureDesc texture{};
    texture.target = 1;
    texture.format = static_cast<s32>(VC::NVNformat::DEPTH24_STENCIL8);
    texture.width = texture.height = 64;
    texture.depth = texture.levels = 1;
    texture.serial = 10;
    texture.pool_serial = 2;
    context.CreateTexture(texture);
    const auto create_view = [&](u64 serial, VC::NVNtextureDepthStencilMode mode) {
        VC::TextureDesc view = texture;
        view.serial = serial;
        view.view_of = texture.serial;
        view.view.set_dsmode = 1;
        view.view.dsmode = static_cast<u8>(mode);
        context.CreateTexture(view);
    };
    create_view(11, VC::NVNtextureDepthStencilMode::DEPTH);
    create_view(12, VC::NVNtextureDepthStencilMode::STENCIL);
    VC::SamplerDesc sampler{};
    sampler.serial = 20;
    sampler.wrap_s = sampler.wrap_t = sampler.wrap_r = 7;
    context.CreateSampler(sampler);
    constexpr u64 SAMPLE_PROGRAM = 303;
    context.CreateProgram(
        MakeProgram(SAMPLE_PROGRAM, SampleTextureRedProgram(), {.storage = 1, .textures = 1}));

    std::vector<u64> clear;
    const VC::RenderTargetRef depth{.texture = {.serial = 10}};
    Push(clear, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 1},
         {reinterpret_cast<const u8*>(&depth), sizeof(depth)});
    Push(clear, VC::Op::ClearDepthStencil,
         VC::ClearDepthStencilPayload{
             .depth = 0.5f, .depth_mask = 1, .stencil = 37, .stencil_mask = 255});
    PushEnd(clear);
    context.Submit(MakeSubmission(1, std::move(clear), {10, 1, 2}));
    REQUIRE(context.Wait(1, 60s));

    const auto sample = [&](u64 seq, u64 texture_serial) {
        std::vector<u64> list;
        BindCompute(list, SAMPLE_PROGRAM, POOL_VA + seq * 0x1000, 16);
        const u64 handle = 1 | u64{1} << 20;
        Push(list, VC::Op::BindTextures, VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 4, .y = 1, .z = 1});
        PushEnd(list);
        VC::Submission submission =
            MakeSubmission(seq, std::move(list), {SAMPLE_PROGRAM, texture_serial, 10, 20, 1, 2});
        submission.texture_pool_snapshot = VC::IdSnapshot{
            std::make_shared<const std::vector<u64>>(std::vector<u64>{0, texture_serial})};
        submission.sampler_pool_snapshot =
            VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
        context.Submit(std::move(submission));
        REQUIRE(context.Wait(seq, 60s));
        return WordAt(output, seq * 0x1000);
    };
    const auto is_half = [](u32 word) {
        const f32 value = std::bit_cast<f32>(word);
        return value > 0.499f && value < 0.501f;
    };
    CHECK(is_half(sample(2, 10)));
    CHECK(is_half(sample(3, 11)));
    CHECK(sample(4, 12) == 37);
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
}

TEST_CASE("MKW BC3: sparse atlas sampling and streaming copies preserve residency",
          "[nvn][mkw][compute][mkw-vram]") {
    namespace Nvn = Vulkan::Nvn;
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (vulkan->device->IsOptimalAstcSupported() ||
        !Nvn::BcGpuEncoder::Supported(*vulkan->device)) {
        SKIP("requires desktop ASTC recompression");
    }
    struct Shape {
        u32 width;
        u32 layers;
        u32 levels;
    };
    const auto shape = GENERATE(Shape{8192, 68, 14}, Shape{16384, 1, 15}, Shape{8192, 1, 1});
    INFO("atlas " << shape.width << "x" << shape.width << "x" << shape.layers << ", levels "
                  << shape.levels);
    constexpr u64 VIRTUAL_VA = 0x7D00'0000'0000'0000ULL;
    constexpr u64 TILE = 64_KiB;
    FakeMemory memory;
    u8* output = memory.Add(POOL_VA, 64_KiB);
    u8* astc = memory.Add(TEXTURE_POOL_VA, 2_MiB);
    const auto fill = [&](u64 offset, u64 size, u16 red) {
        std::array<u8, 16> block{0xfc, 0xfd, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                 0,    0,    0,    0,    0,    0,    0xff, 0xff};
        std::memcpy(block.data() + 8, &red, sizeof(red));
        for (u64 i = 0; i < size; i += block.size()) {
            std::memcpy(astc + offset + i, block.data(), block.size());
        }
    };
    fill(0, 2_MiB, 0x8000);
    Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.SetTitleId(Settings::MarioKartWorldProgramId);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
    context.CreatePool(
        {.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 2_MiB, .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 3, .guest_address = VIRTUAL_VA, .size = 2_GiB, .flags = 0x200});
    VC::TextureDesc atlas{};
    atlas.target = 4;
    atlas.format = 0x80;
    atlas.flags = 0x20;
    atlas.width = atlas.height = shape.width;
    atlas.depth = shape.layers;
    atlas.levels = shape.levels;
    atlas.serial = 10;
    atlas.pool_serial = 3;
    context.CreateTexture(atlas);
    Nvn::Storage reference;
    reference.desc = {.target = 4,
                      .format = 0x80,
                      .flags = 0x20,
                      .width = shape.width,
                      .height = shape.width,
                      .depth = shape.layers,
                      .levels = shape.levels};
    reference.layout = Nvn::ComputeTextureLayout(reference.desc);
    reference.extent = {shape.width, shape.width, 1};
    reference.type = VK_IMAGE_TYPE_2D;
    reference.samples = VK_SAMPLE_COUNT_1_BIT;
    reference.levels = shape.levels;
    reference.layers = shape.layers;
    const auto layout = Nvn::BuildSparseLayout(reference);
    REQUIRE(layout);
    const u32 sample_x = shape.width / 8;
    const u32 sample_y = shape.width / 2;
    const auto& level = layout->level[0];
    const u32 id = (sample_y / layout->tile_height) * level.tiles_x + sample_x / layout->tile_width;
    const u64 tile_offset = layout->TileOffset(id);
    const u64 last_layer_tile = tile_offset + (shape.layers - 1) * layout->layer_size;
    context.MapVirtual(3, {{tile_offset, 2, 0, TILE}, {last_layer_tile, 2, 0, TILE}});
    const auto view = [&](u64 serial, u32 layer, u32 mip, bool srgb) {
        VC::TextureDesc desc = atlas;
        desc.serial = serial;
        desc.view_of = atlas.serial;
        desc.view.set_layers = true;
        desc.view.min_layer = static_cast<u16>(layer);
        desc.view.nlayers = 1;
        desc.view.set_target = true;
        desc.view.target = 1;
        desc.view.set_levels = true;
        desc.view.base_level = static_cast<u8>(mip);
        desc.view.nlevels = 1;
        desc.view.set_format = true;
        desc.view.format = srgb ? 0x8e : 0x80;
        context.CreateTexture(desc);
    };
    view(11, 0, 0, false);
    view(12, shape.layers - 1, 0, false);
    view(13, 0, 0, true);
    VC::SamplerDesc sampler{};
    sampler.serial = 20;
    sampler.wrap_s = sampler.wrap_t = sampler.wrap_r = 7;
    context.CreateSampler(sampler);
    constexpr u64 SAMPLE_PROGRAM = 304;
    context.CreateProgram(
        MakeProgram(SAMPLE_PROGRAM, SampleTextureRedProgram(), {.storage = 1, .textures = 1}));
    u64 seq = 0;
    const auto run = [&](std::vector<u64> list, u64 texture_serial) {
        BindCompute(list, SAMPLE_PROGRAM, POOL_VA, 16);
        const u64 handle = 1 | u64{1} << 20;
        Push(list, VC::Op::BindTextures, VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 4, .y = 1, .z = 1});
        PushEnd(list);
        auto submission = MakeSubmission(
            ++seq, std::move(list),
            {SAMPLE_PROGRAM, texture_serial, 10, 20, 1, 2, 3, 4, 30, 40, 41, 50, 51, 52, 53});
        submission.texture_pool_snapshot = VC::IdSnapshot{
            std::make_shared<const std::vector<u64>>(std::vector<u64>{0, texture_serial})};
        submission.sampler_pool_snapshot =
            VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
        context.Submit(std::move(submission));
        REQUIRE(context.Wait(seq, 60s));
        REQUIRE(context.Stats().ops_failed == 0);
        REQUIRE(context.Stats().ops_unsupported == 0);
        std::array<f32, 4> samples{};
        std::memcpy(samples.data(), output, sizeof(samples));
        return samples;
    };
    const auto check = [&](u64 texture, f32 expected) {
        const auto samples = run({}, texture);
        CHECK(samples[0] > expected - 0.035f);
        CHECK(samples[0] < expected + 0.035f);
        CHECK(samples[1] == 0.0f);
    };
    fill(3 * TILE, TILE, 0xe000);
    VC::TextureDesc tiny{};
    tiny.target = 1;
    tiny.format = 0x8e;
    tiny.width = tiny.height = 2;
    tiny.depth = tiny.levels = 1;
    tiny.serial = 50;
    tiny.pool_serial = 2;
    tiny.pool_offset = 3 * TILE;
    context.CreateTexture(tiny);
    tiny.format = 0x80;
    tiny.width = tiny.height = 4;
    tiny.serial = 51;
    tiny.pool_offset = 4 * TILE;
    context.CreateTexture(tiny);
    VC::CopyTextureToTexturePayload partial{};
    partial.src = {.serial = 50};
    partial.dst = {.serial = 51};
    partial.src_region = {0, 0, 0, 2, 2, 1};
    partial.dst_region = {1, 1, 0, 2, 2, 1};
    std::vector<u64> partial_list;
    Push(partial_list, VC::Op::CopyTextureToTexture, partial);
    const auto partial_samples = run(std::move(partial_list), 51);
    for (u32 i = 0; i < 4; ++i) {
        const f32 expected = i == 1 || i == 2 ? 0.875f : 0.5f;
        CHECK(partial_samples[i] > expected - 0.06f);
        CHECK(partial_samples[i] < expected + 0.06f);
    }
    if (layout->HasTail()) {
        const u32 coarse_mip = static_cast<u32>(layout->level.size());
        const u32 coarse_size = (std::max)(shape.width >> coarse_mip, 1u);
        view(52, shape.layers - 1, coarse_mip, false);
        const auto empty_coarse = run({}, 52);
        for (f32 value : empty_coarse) {
            CHECK(value == 0.0f);
        }
        partial.dst = {.serial = 10, .level = coarse_mip, .layer = shape.layers - 1};
        partial.dst_region = {
            static_cast<s32>(coarse_size / 8), static_cast<s32>(coarse_size / 2), 0, 2, 2, 1};
        partial_list.clear();
        Push(partial_list, VC::Op::CopyTextureToTexture, partial);
        const auto coarse_samples = run(std::move(partial_list), 52);
        CHECK(coarse_samples[0] > 0.8f);
        CHECK(coarse_samples[1] == 0.0f);
        CHECK(coarse_samples[2] == 0.0f);
        CHECK(coarse_samples[3] == 0.0f);
        CHECK(run({}, 52) == coarse_samples);
        view(53, shape.layers - 1, shape.levels - 1, false);
        partial.dst.level = shape.levels - 1;
        partial.src_region = partial.dst_region = {0, 0, 0, 1, 1, 1};
        partial_list.clear();
        Push(partial_list, VC::Op::CopyTextureToTexture, partial);
        for (f32 value : run(std::move(partial_list), 53)) {
            CHECK(value > 0.8f);
        }
    }

    check(11, 0.5f);
    check(12, 0.5f);
    check(13, 0.214f);
    const u64 tile_binds = shape.layers > 1 ? 4 : 2;
    if (layout->HasTail()) {
        CHECK(context.Stats().virtual_sparse_binds > tile_binds);
    } else {
        CHECK(context.Stats().virtual_sparse_binds == tile_binds);
    }
    fill(TILE, TILE, 0xe000);
    context.MapVirtual(3, {{tile_offset, 2, TILE, TILE}});
    check(11, 0.875f);
    check(12, shape.layers > 1 ? 0.5f : 0.875f);
    fill(TILE, TILE, 0x4000);
    context.NotifyCpuWrite(TEXTURE_POOL_VA + TILE, TILE);
    check(11, 0.25f);

    VC::TextureDesc source{};
    source.target = 1;
    source.format = 0x80;
    source.width = layout->tile_width;
    source.height = layout->tile_height;
    source.depth = source.levels = 1;
    source.serial = 30;
    source.pool_serial = 2;
    source.pool_offset = 2 * TILE;
    fill(2 * TILE, TILE, 0xc000);
    context.CreateTexture(source);
    VC::CopyTextureToTexturePayload copy{};
    copy.src = {.serial = 30};
    copy.dst = {.serial = 13};
    copy.src_region = {
        0, 0, 0, static_cast<s32>(layout->tile_width), static_cast<s32>(layout->tile_height), 1};
    copy.dst_region = {static_cast<s32>((sample_x / layout->tile_width) * layout->tile_width),
                       static_cast<s32>((sample_y / layout->tile_height) * layout->tile_height),
                       0,
                       static_cast<s32>(layout->tile_width),
                       static_cast<s32>(layout->tile_height),
                       1};
    std::vector<u64> list;
    Push(list, VC::Op::CopyTextureToTexture, copy);
    const auto copied = run(std::move(list), 11);
    CHECK(copied[0] > 0.715f);
    CHECK(copied[0] < 0.785f);
    check(13, 0.523f);
    const auto uploads = context.Stats().uploads;
    context.MapVirtual(3, {{tile_offset, 2, TILE, TILE}});
    check(11, 0.75f);
    CHECK(context.Stats().uploads == uploads);
    context.MapVirtual(3, {{tile_offset, 0, 0, TILE}});
    check(11, 0.0f);
    check(12, shape.layers > 1 ? 0.5f : 0.0f);

    context.CreatePool(
        {.serial = 4, .guest_address = VIRTUAL_VA + 4_GiB, .size = 2_GiB, .flags = 0x200});
    VC::TextureDesc srgb_atlas = atlas;
    srgb_atlas.serial = 40;
    srgb_atlas.pool_serial = 4;
    srgb_atlas.format = 0x8e;
    context.CreateTexture(srgb_atlas);
    context.MapVirtual(4, {{tile_offset, 2, 0, TILE}});
    VC::TextureDesc srgb_view = srgb_atlas;
    srgb_view.serial = 41;
    srgb_view.view_of = 40;
    srgb_view.view.set_target = true;
    srgb_view.view.target = 1;
    srgb_view.view.set_layers = true;
    srgb_view.view.nlayers = 1;
    context.CreateTexture(srgb_view);
    copy.dst.serial = 40;
    list.clear();
    Push(list, VC::Op::CopyTextureToTexture, copy);
    const auto srgb_copied = run(std::move(list), 41);
    CHECK(srgb_copied[0] > 0.488f);
    CHECK(srgb_copied[0] < 0.558f);
    context.MapVirtual(3, {{tile_offset, 2, TILE, TILE}});
    copy.src = {.serial = 40};
    copy.src_region = copy.dst_region;
    copy.dst.serial = 10;
    list.clear();
    Push(list, VC::Op::CopyTextureToTexture, copy);
    const auto reverse_copied = run(std::move(list), 11);
    CHECK(reverse_copied[0] > 0.715f);
    CHECK(reverse_copied[0] < 0.785f);

    if (!layout->HasTail()) {
        return;
    }
    const u64 tail = layout->tail_offset;
    REQUIRE(layout->TailSize() <= 1_MiB);
    fill(1_MiB, layout->TailSize(), 0x8000);
    context.MapVirtual(3, {{tail, 2, 1_MiB, layout->TailSize()}});
    view(14, 0, shape.levels - 1, false);
    const auto tail_samples = run({}, 14);
    CHECK(tail_samples[0] > 0.465f);
    CHECK(tail_samples[0] < 0.535f);
}


namespace {

constexpr u32 SAMPLES_PASSED = 1;

u64 StatRow(const Vulkan::Nvn::Context& context, std::string_view reason) {
    std::vector<VC::SinkStat> rows;
    context.CollectStats(rows);
    for (const VC::SinkStat& row : rows) {
        if (row.reason == reason) {
            return row.count;
        }
    }
    return 0;
}

}

TEST_CASE("NVN occlusion: SAMPLES_PASSED reports and resets keep the render pass open",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const bool host_reset = vulkan->device->IsHostQueryResetSupported();
    for (const bool in_pass : {true, false}) {
        for (const bool import : {true, false}) {
            INFO("in-pass queries " << in_pass << ", host import " << import);
            FakeMemory memory;
            u8* data = memory.Add(POOL_VA, 64_KiB);
            std::memset(data, 0xCD, 64_KiB);
            memory.Add(TEXTURE_POOL_VA, 1_MiB);
            Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr,
                                         {.allow_host_import = import,
                                          .in_pass_queries = in_pass,
                                          .early_submit = false});
            context.SetGuestMemory(&memory);
            context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                                .flags = POOL_CPU_CACHED});
            context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                                .flags = 1 });
            VC::TextureDesc target{};
            target.target = 1;
            target.format = 0x25;
            target.width = 16;
            target.height = 16;
            target.depth = 1;
            target.levels = 1;
            target.serial = 10;
            target.pool_serial = 2;
            target.pool_offset = 0;
            context.CreateTexture(target);
            const std::array<Inst, 1> nothing{{Exit}};
            const auto store = StoreProgram(0, 0x1337);
            context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, nothing));
            context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM + 1, store));

            constexpr u64 REPORTS = 0x2000;
            std::vector<u64> list;
            const VC::RenderTargetRef color{.texture = {.serial = 10, .level = 0, .layer = 0}};
            Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
                 {reinterpret_cast<const u8*>(&color), sizeof(color)});
            Push(list, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = 1});
            Push(list, VC::Op::BindProgram,
                 VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
            const auto draw = [&] {
                Push(list, VC::Op::Draw,
                     VC::DrawPayload{.mode = 4, .first = 0, .count = 3, .instance_count = 1});
            };
            const auto report = [&](u64 offset) {
                Push(list, VC::Op::ReportCounter,
                     VC::ReportCounterPayload{.address = POOL_VA + REPORTS + offset,
                                              .counter_type = SAMPLES_PASSED});
            };
            const auto reset = [&] {
                Push(list, VC::Op::ResetCounter,
                     VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
            };
            for (u32 i = 0; i < 2500; ++i) {
                reset();
            }
            constexpr u32 MANY = Vulkan::Nvn::CounterBatch::MAX_EVENTS / 2 + 52;
            static_assert(REPORTS + 0x400 + MANY * 16 <= 64_KiB, "the reports fit in the pool");
            for (u32 i = 0; i < MANY; ++i) {
                draw();
                report(0x400 + i * 16);
            }
            draw();
            report(0);
            draw();
            report(0x100);
            reset();
            draw();
            report(0x200);
            Push(list, VC::Op::BindProgram,
                 VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM + 1, .stages = 1u << 0});
            const VC::BufferRange range{POOL_VA + REPORTS + 0x200, 256};
            Push(list, VC::Op::BindStorageBuffers,
                 VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
                 {reinterpret_cast<const u8*>(&range), sizeof(range)});
            draw();
            PushEnd(list);
            context.Submit(MakeSubmission(
                1, std::move(list), {VERTEX_PROGRAM, VERTEX_PROGRAM + 1, 10, 1, 2}));
            REQUIRE(context.Wait(1, 60s));

            const Vulkan::Nvn::ContextStats stats = context.Stats();
            REQUIRE(stats.ops_failed == 0);
            REQUIRE(stats.ops_unsupported == 0);
            CHECK(stats.counter_reports_samples == MANY + 3);
            CHECK(WordAt(data, REPORTS + 0x400) == 0);
            CHECK(WordAt(data, REPORTS + 0x400 + (MANY - 1) * 16 + 4) == 0);
            CHECK(WordAt(data, REPORTS) == 0);
            CHECK(WordAt(data, REPORTS + 4) == 0);
            CHECK(WordAt(data, REPORTS + 0x100) == 0);
            CHECK(WordAt(data, REPORTS + 0x104) == 0);
            CHECK(WordAt(data, REPORTS + 0x204) == 0);
            CHECK(WordAt(data, REPORTS + 0x200) == 0x1337);
            CHECK(WordAt(data, REPORTS + 0x208) != 0xCDCDCDCDu);
            const u64 report_breaks = StatRow(context, "render_pass_break: ReportCounter");
            const u64 reset_breaks = StatRow(context, "render_pass_break: ResetCounter");
            const u64 read_breaks =
                StatRow(context, "render_pass_break: draw reads a counter report of its pass");
            if (in_pass && host_reset) {
                CHECK(StatRow(context, "render_pass_begins") == 3);
                CHECK(report_breaks == 1);
                CHECK(reset_breaks == 0);
                CHECK(read_breaks == 1);
                CHECK(stats.counter_occlusion_folds == 3);
            } else {
                CHECK(StatRow(context, "render_pass_begins") == MANY + 4);
                CHECK(report_breaks == MANY + 3);
                CHECK(reset_breaks == 0);
                CHECK(read_breaks == 0);
                CHECK(stats.counter_occlusion_folds == MANY + 4);
            }
        }
    }
}

namespace {

std::array<Inst, 7> CopyWordProgram() {
    constexpr Inst load{{0x00007381 | (6u << 16) | (2u << 24), 0, 0x001e8900, Sched}};
    return {{MovC0(2, 0x110), MovC0(3, 0x114), MovC0(4, 0x120), MovC0(5, 0x124), load, Stg(4, 6),
             Exit}};
}

}

TEST_CASE("NVN occlusion: a draw reads a report of its pass only after a game barrier ordered it",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsHostQueryResetSupported()) {
        SKIP("no host query reset: queries span passes and every report ends the pass");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr,
                                 {.in_pass_queries = true, .early_submit = false});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                        .flags = 1 });
    VC::TextureDesc target{};
    target.target = 1;
    target.format = 0x25;
    target.width = 16;
    target.height = 16;
    target.depth = 1;
    target.levels = 1;
    target.serial = 10;
    target.pool_serial = 2;
    target.pool_offset = 0;
    context.CreateTexture(target);
    const std::array<Inst, 1> nothing{{Exit}};
    const auto copy = CopyWordProgram();
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, nothing));
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM + 1, copy));

    constexpr u64 ORDERED_REPORT = 0x200;
    constexpr u64 UNORDERED_REPORT = 0x300;
    constexpr u64 ORDERED_COPY = 0x3000;
    constexpr u64 UNORDERED_COPY = 0x3800;
    std::vector<u64> list;
    const VC::RenderTargetRef color{.texture = {.serial = 10, .level = 0, .layer = 0}};
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
         {reinterpret_cast<const u8*>(&color), sizeof(color)});
    Push(list, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = 1});
    const auto draw = [&] {
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 4, .first = 0, .count = 3, .instance_count = 1});
    };
    const auto report_then_copy = [&](u64 report, u64 copy_to, bool barrier) {
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
        draw();
        Push(list, VC::Op::ReportCounter,
             VC::ReportCounterPayload{.address = POOL_VA + report, .counter_type = SAMPLES_PASSED});
        if (barrier) {
            Push(list, VC::Op::Barrier, VC::BarrierPayload{.bits = 0x2});
        }
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM + 1, .stages = 1u << 0});
        const std::array<VC::BufferRange, 2> ranges{
            {{POOL_VA + report, 16}, {POOL_VA + copy_to, 16}}};
        Push(list, VC::Op::BindStorageBuffers,
             VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 2},
             {reinterpret_cast<const u8*>(ranges.data()), sizeof(ranges)});
        draw();
    };
    report_then_copy(ORDERED_REPORT, ORDERED_COPY, true);
    report_then_copy(UNORDERED_REPORT, UNORDERED_COPY, false);
    PushEnd(list);
    context.Submit(
        MakeSubmission(1, std::move(list), {VERTEX_PROGRAM, VERTEX_PROGRAM + 1, 10, 1, 2}));
    REQUIRE(context.Wait(1, 60s));

    const Vulkan::Nvn::ContextStats stats = context.Stats();
    REQUIRE(stats.ops_failed == 0);
    REQUIRE(stats.ops_unsupported == 0);
    std::vector<VC::SinkStat> rows;
    context.CollectStats(rows);
    std::string causes;
    for (const VC::SinkStat& row : rows) {
        if (row.reason.starts_with("render_pass_break") || row.reason.starts_with("pools_")) {
            causes += std::string(row.reason) + " = " + std::to_string(row.count) + "; ";
        }
    }
    INFO(causes);
    CHECK(StatRow(context, "render_pass_break: draw reads a counter report of its pass") == 1);
    CHECK(StatRow(context, "render_pass_break: Barrier") == 0);
    CHECK(StatRow(context, "render_pass_begins") == 2);
    CHECK(WordAt(data, ORDERED_REPORT) == 0);
    CHECK(WordAt(data, UNORDERED_REPORT) == 0);
    CHECK(WordAt(data, ORDERED_COPY) == 0);
    CHECK(WordAt(data, UNORDERED_COPY) == 0xCDCDCDCDu);
}

TEST_CASE("NVN compute: a dispatch orders after an earlier one only behind a game barrier",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 SOURCE = STORAGE_VA;
    constexpr u64 DESTINATION = STORAGE_VA + 0x4000;
    constexpr u64 COPY_TO = POOL_VA + 0x9000;
    u64 barriers[2]{};
    for (const bool ordered_by_barriers : {false, true}) {
        INFO("dispatch ordering by barriers " << ordered_by_barriers);
        ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{
                                   .early_submit = false,
                                   .dispatch_order_by_barriers = ordered_by_barriers,
                               });
        std::vector<u64> list;
        Dispatch(list, PROGRAM, SOURCE, 4096, 6);
        Push(list, VC::Op::Barrier, VC::BarrierPayload{.bits = 0x21});
        BindCompute2(list, PROGRAM_COPY, SOURCE, DESTINATION, 4096);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
        Push(list, VC::Op::CopyBufferToBuffer,
             VC::CopyBufferToBufferPayload{.src = DESTINATION, .dst = COPY_TO, .size = 24});
        rig.Run(1, std::move(list));

        for (u32 i = 0; i < 6; ++i) {
            INFO("word " << i);
            REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == 100 + i);
            REQUIRE(WordAt(rig.data, 0x5000 + i * 4) == 101 + i);
            REQUIRE(WordAt(rig.data, 0x9000 + i * 4) == 101 + i);
        }
        REQUIRE(WordAt(rig.data, 0x9000 + 6 * 4) == 0xCDCDCDCDu);
        REQUIRE(rig.context.Stats().ops_failed == 0);
        CHECK(StatRow(rig.context, "dispatches after a dispatch with no barrier between (no game "
                                   "barrier, no replay command; EDEN_NX2_TRY_DISPATCH_ORDER)") == 1);
        barriers[ordered_by_barriers ? 1 : 0] =
            StatRow(rig.context, "memory barriers recorded (ALL_COMMANDS, between replayed ops)");
    }
    CHECK(barriers[0] == barriers[1] + 1);
}

TEST_CASE("NVN storage shadow: the shadows of one dispatch are copied in and back behind one "
          "barrier each way",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 FIRST = STORAGE_VA;
    constexpr u64 SECOND = STORAGE_VA + 0x4000;
    u64 barriers[2]{};
    bool imported = true;
    for (const bool two_ranges : {false, true}) {
        INFO("two written ranges " << two_ranges);
        ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{.early_submit = false});
        std::vector<u64> list;
        if (two_ranges) {
            BindCompute2(list, PROGRAM_TWO, FIRST, SECOND, 4096);
            Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
        } else {
            Dispatch(list, PROGRAM, FIRST, 4096, 6);
        }
        rig.Run(1, std::move(list));

        for (u32 i = 0; i < 6; ++i) {
            INFO("word " << i);
            REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == 100 + i);
            REQUIRE(WordAt(rig.data, 0x5000 + i * 4) == (two_ranges ? 200 + i : 0xCDCDCDCDu));
        }
        REQUIRE(WordAt(rig.data, 0x1000 + 6 * 4) == 0xCDCDCDCDu);
        REQUIRE(WordAt(rig.data, 0x5000 + 6 * 4) == 0xCDCDCDCDu);
        const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
        REQUIRE(stats.ops_failed == 0);
        imported = imported && rig.Imported();
        if (rig.Imported()) {
            CHECK(stats.shadow_creates == (two_ranges ? 2u : 1u));
            CHECK(stats.shadow_flush_segment == (two_ranges ? 2u : 1u));
        }
        barriers[two_ranges ? 1 : 0] =
            StatRow(rig.context, "memory barriers recorded (ALL_COMMANDS, between replayed ops)");
    }
    if (imported) {
        CHECK(barriers[1] == barriers[0]);
    }
}

TEST_CASE("NVN context: the on_queue_submit hook runs after the replay's queue submissions",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    std::atomic<int> submissions{0};
    ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{
                               .early_submit = false,
                               .on_queue_submit = [&submissions] { ++submissions; }});
    std::vector<u64> list;
    Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
    rig.Run(1, std::move(list));
    for (int wait = 0; wait < 500 && submissions.load() == 0; ++wait) {
        std::this_thread::sleep_for(10ms);
    }
    CHECK(submissions.load() >= 1);
    REQUIRE(rig.context.Stats().ops_failed == 0);
}

TEST_CASE("NVN storage shadow: a shadow created after a conflict write-back copies in its bytes",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    u64 barriers[2]{};
    bool imported = true;
    for (const bool overlapping : {false, true}) {
        INFO("second range overlaps the first " << overlapping);
        ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{.early_submit = false});
        std::vector<u64> list;
        Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
        Dispatch(list, PROGRAM_2, overlapping ? STORAGE_VA + 16 : STORAGE_VA + 0x4000, 4096, 1);
        rig.Run(1, std::move(list));

        const u32 expected[] = {100, 101, 102, 103, overlapping ? 200u : 104u, 105};
        for (u32 i = 0; i < 6; ++i) {
            INFO("word " << i);
            REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == expected[i]);
        }
        REQUIRE(WordAt(rig.data, 0x1000 + 6 * 4) == 0xCDCDCDCDu);
        REQUIRE(WordAt(rig.data, 0x5000) == (overlapping ? 0xCDCDCDCDu : 200u));
        const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
        REQUIRE(stats.ops_failed == 0);
        imported = imported && rig.Imported();
        if (rig.Imported()) {
            CHECK(stats.shadow_creates == 2);
            CHECK(stats.shadow_flush_conflict == (overlapping ? 1u : 0u));
            CHECK(stats.shadow_flush_segment == (overlapping ? 1u : 2u));
        }
        barriers[overlapping ? 1 : 0] =
            StatRow(rig.context, "memory barriers recorded (ALL_COMMANDS, between replayed ops)");
    }
    if (imported) {
        CHECK(barriers[1] == barriers[0] + 1);
    }
}

namespace {

constexpr const char* BARRIER_MERGE_LEFT_OUT =
    "barrier merge: buffer commands whose barrier was left out (no overlap with the buffer commands "
    "since the last; EDEN_NX2_TRY_BARRIER_MERGE)";
constexpr const char* BARRIER_MERGE_HAZARD =
    "barrier merge: buffer commands that overlapped an earlier one (barrier recorded)";
constexpr const char* MEMORY_BARRIERS_ROW =
    "memory barriers recorded (ALL_COMMANDS, between replayed ops)";

struct MergeRun {
    std::vector<u8> pool;
    u64 barriers{};
    u64 left_out{};
    u64 hazards{};
    u64 flush_conflicts{};
    bool imported{};
};

template <typename Build>
MergeRun RunWithMerge(HeadlessVulkan& vulkan, u32 pool_mirror, u32 merge, Build&& build) {
    ShadowRig rig(vulkan, Vulkan::Nvn::ContextOptions{.early_submit = false,
                                                      .pool_mirror = pool_mirror,
                                                      .barrier_merge = merge});
    std::vector<u64> list;
    build(rig, list);
    rig.Run(1, std::move(list));
    MergeRun out;
    out.pool.assign(rig.data, rig.data + 64_KiB);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    out.imported = rig.Imported();
    out.barriers = StatRow(rig.context, MEMORY_BARRIERS_ROW);
    out.left_out = StatRow(rig.context, BARRIER_MERGE_LEFT_OUT);
    out.hazards = StatRow(rig.context, BARRIER_MERGE_HAZARD);
    out.flush_conflicts = stats.shadow_flush_conflict;
    return out;
}

}

TEST_CASE("NVN barrier merge: write-backs of disjoint entries share one barrier", "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const auto scenario = [](ShadowRig&, std::vector<u64>& list) {
        Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
        Dispatch(list, PROGRAM_2, STORAGE_VA + 0x4000, 4096, 6);
        Dispatch(list, PROGRAM, STORAGE_VA + 0x800, 0x4000, 6);
    };
    for (const u32 pool_mirror : {0u, 1u}) {
        INFO("pool mirror mode " << pool_mirror);
        const MergeRun off = RunWithMerge(*vulkan, pool_mirror, 0, scenario);
        const MergeRun on = RunWithMerge(*vulkan, pool_mirror, 1, scenario);
        for (const MergeRun* run : {&off, &on}) {
            for (u32 i = 0; i < 6; ++i) {
                INFO("word " << i << (run == &on ? " (merge on)" : " (merge off)"));
                REQUIRE(WordAt(run->pool.data(), 0x1000 + i * 4) == 100 + i);
                REQUIRE(WordAt(run->pool.data(), 0x1800 + i * 4) == 100 + i);
                REQUIRE(WordAt(run->pool.data(), 0x5000 + i * 4) == 200 + i);
            }
            REQUIRE(WordAt(run->pool.data(), 0x1000 + 6 * 4) == 0xCDCDCDCDu);
            REQUIRE(WordAt(run->pool.data(), 0x1800 + 6 * 4) == 0xCDCDCDCDu);
            REQUIRE(WordAt(run->pool.data(), 0x5000 + 6 * 4) == 0xCDCDCDCDu);
        }
        CHECK(std::memcmp(off.pool.data(), on.pool.data(), off.pool.size()) == 0);
        CHECK(off.left_out == 0);
        if (!on.imported) {
            continue;
        }
        CHECK(off.flush_conflicts == 2);
        CHECK(on.flush_conflicts == 2);
        if (pool_mirror == 1) {
            CHECK(on.barriers < off.barriers);
        } else {
            CHECK(on.left_out >= 1);
            CHECK(on.barriers <= off.barriers);
        }
    }
}

TEST_CASE("NVN barrier merge: overlapping commands keep their barrier and every result is the same",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 SOURCE = POOL_VA + 0x1000;
    constexpr u64 TARGET = POOL_VA + 0x3000;
    struct Scenario {
        const char* name;
        std::function<void(ShadowRig&, std::vector<u64>&)> build;
    };
    const std::array<Scenario, 4> scenarios{{
        {"copy in, then snapshot of the same pages",
         [](ShadowRig&, std::vector<u64>& list) { Dispatch(list, PROGRAM, SOURCE, 4096, 6); }},
        {"overlapping ranges",
         [](ShadowRig&, std::vector<u64>& list) {
             Dispatch(list, PROGRAM, SOURCE, 4096, 6);
             Dispatch(list, PROGRAM_2, SOURCE + 16, 4096, 3);
         }},
        {"write, copy, write again",
         [](ShadowRig&, std::vector<u64>& list) {
             Dispatch(list, PROGRAM, SOURCE, 4096, 6);
             BindCompute2(list, PROGRAM_COPY, SOURCE, TARGET, 4096);
             Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
             Dispatch(list, PROGRAM_2, SOURCE, 4096, 2);
         }},
        {"clear through the pool's buffer between dispatches",
         [](ShadowRig&, std::vector<u64>& list) {
             BindCompute2(list, PROGRAM_COPY, SOURCE, TARGET, 4096);
             Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 4, .y = 1, .z = 1});
             Push(list, VC::Op::ClearBuffer,
                  VC::ClearBufferPayload{.address = SOURCE, .size = 16, .value = 7});
             BindCompute2(list, PROGRAM_COPY, SOURCE, TARGET + 0x100, 4096 - 0x100);
             Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 4, .y = 1, .z = 1});
         }},
    }};
    for (const Scenario& scenario : scenarios) {
        for (const u32 pool_mirror : {0u, 1u}) {
            INFO(scenario.name << ", pool mirror mode " << pool_mirror);
            const MergeRun off = RunWithMerge(*vulkan, pool_mirror, 0, scenario.build);
            const MergeRun on = RunWithMerge(*vulkan, pool_mirror, 1, scenario.build);
            CHECK(std::memcmp(off.pool.data(), on.pool.data(), off.pool.size()) == 0);
            CHECK(on.barriers <= off.barriers);
            if (std::string_view{scenario.name}.starts_with("copy in") && on.imported &&
                pool_mirror == 1) {
                CHECK(on.hazards >= 1);
            }
        }
    }
}

TEST_CASE("NVN barrier merge: an inline update flush that copies nothing records no barrier",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 TARGET = POOL_VA + 0x3000;
    constexpr const char* NO_COPY_ROW =
        "barrier merge: inline update flushes that recorded no copy (no barrier)";
    const std::array<u8, 16> first{1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0};
    const std::array<u8, 16> second{5, 0, 0, 0, 6, 0, 0, 0, 7, 0, 0, 0, 8, 0, 0, 0};
    for (const bool resolved : {false, true}) {
        INFO("update target in a pool " << resolved);
        const auto scenario = [&](ShadowRig&, std::vector<u64>& list) {
            Dispatch(list, PROGRAM, STORAGE_VA, 4096, 6);
            const u64 address = resolved ? TARGET : 0;
            Push(list, VC::Op::UpdateUniformBuffer, VC::UpdateUniformBufferPayload{address, 16},
                 first);
            Push(list, VC::Op::UpdateUniformBuffer, VC::UpdateUniformBufferPayload{address, 16},
                 second);
        };
        u64 barriers[2]{};
        u64 no_copy[2]{};
        for (const u32 merge : {0u, 3u}) {
            INFO("merge mode " << merge);
            ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{.early_submit = false,
                                                               .pool_mirror = 0u,
                                                               .barrier_merge = merge});
            std::vector<u64> list;
            scenario(rig, list);
            rig.Run(1, std::move(list));
            REQUIRE(rig.context.Stats().ops_failed == 0);
            for (u32 i = 0; i < 6; ++i) {
                REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == 100 + i);
            }
            if (resolved) {
                REQUIRE(WordAt(rig.data, 0x3000) == 5);
                REQUIRE(WordAt(rig.data, 0x3004) == 6);
                REQUIRE(WordAt(rig.data, 0x3008) == 7);
                REQUIRE(WordAt(rig.data, 0x300C) == 8);
            }
            barriers[merge != 0] = StatRow(rig.context, MEMORY_BARRIERS_ROW);
            no_copy[merge != 0] = StatRow(rig.context, NO_COPY_ROW);
        }
        CHECK(no_copy[0] == 0);
        if (resolved) {
            CHECK(no_copy[1] == 0);
            CHECK(barriers[1] <= barriers[0]);
        } else {
            CHECK(no_copy[1] == 1);
            CHECK(barriers[1] < barriers[0]);
        }
    }
}

TEST_CASE("NVN compute: a pixel-only game barrier does not order dispatches",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 SOURCE = STORAGE_VA;
    constexpr u64 DESTINATION = STORAGE_VA + 0x4000;
    constexpr const char* WITHOUT_WAIT =
        "game barriers outside a pass without a wait for earlier work (no "
        "ORDER_PRIMITIVES/ORDER_INDIRECT_DATA; EDEN_NX2_TRY_DISPATCH_ORDER)";
    u64 barriers[2]{};
    for (const bool ordered_by_barriers : {false, true}) {
        INFO("dispatch ordering by barriers " << ordered_by_barriers);
        ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{
                                   .early_submit = false,
                                   .dispatch_order_by_barriers = ordered_by_barriers,
                               });
        std::vector<u64> list;
        Dispatch(list, PROGRAM, SOURCE, 4096, 6);
        Push(list, VC::Op::Barrier, VC::BarrierPayload{.bits = 0x2});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
        Push(list, VC::Op::Barrier, VC::BarrierPayload{.bits = 0x28});
        BindCompute2(list, PROGRAM_COPY, SOURCE, DESTINATION, 4096);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
        rig.Run(1, std::move(list));

        for (u32 i = 0; i < 6; ++i) {
            INFO("word " << i);
            REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == 100 + i);
            REQUIRE(WordAt(rig.data, 0x5000 + i * 4) == 101 + i);
        }
        REQUIRE(rig.context.Stats().ops_failed == 0);
        CHECK(StatRow(rig.context, WITHOUT_WAIT) == (ordered_by_barriers ? 1u : 0u));
        CHECK(StatRow(rig.context, "dispatches after a dispatch with no barrier between (no game "
                                   "barrier, no replay command; EDEN_NX2_TRY_DISPATCH_ORDER)") ==
              (ordered_by_barriers ? 1u : 0u));
        barriers[ordered_by_barriers ? 1 : 0] =
            StatRow(rig.context, "memory barriers recorded (ALL_COMMANDS, between replayed ops)");
    }
    CHECK(barriers[0] == barriers[1] + 1);
}

TEST_CASE("NVN compute: a cache invalidation orders dispatches",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 SOURCE = STORAGE_VA;
    constexpr u64 DESTINATION = STORAGE_VA + 0x4000;
    constexpr const char* WITHOUT_WAIT =
        "game barriers outside a pass without a wait for earlier work (no "
        "ORDER_PRIMITIVES/ORDER_INDIRECT_DATA; EDEN_NX2_TRY_DISPATCH_ORDER)";
    u64 barriers[2]{};
    for (const bool ordered_by_barriers : {false, true}) {
        INFO("dispatch ordering by barriers " << ordered_by_barriers);
        ShadowRig rig(*vulkan, Vulkan::Nvn::ContextOptions{
                                   .early_submit = false,
                                   .dispatch_order_by_barriers = ordered_by_barriers,
                               });
        std::vector<u64> list;
        Dispatch(list, PROGRAM, SOURCE, 4096, 6);
        Push(list, VC::Op::Barrier, VC::BarrierPayload{.bits = 0x20});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
        Push(list, VC::Op::Barrier, VC::BarrierPayload{.bits = 0x28});
        BindCompute2(list, PROGRAM_COPY, SOURCE, DESTINATION, 4096);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 6, .y = 1, .z = 1});
        rig.Run(1, std::move(list));

        for (u32 i = 0; i < 6; ++i) {
            INFO("word " << i);
            REQUIRE(WordAt(rig.data, 0x1000 + i * 4) == 100 + i);
            REQUIRE(WordAt(rig.data, 0x5000 + i * 4) == 101 + i);
        }
        REQUIRE(rig.context.Stats().ops_failed == 0);
        CHECK(StatRow(rig.context, WITHOUT_WAIT) == 0);
        CHECK(StatRow(rig.context, "dispatches after a dispatch with no barrier between (no game "
                                   "barrier, no replay command; EDEN_NX2_TRY_DISPATCH_ORDER)") == 0);
        barriers[ordered_by_barriers ? 1 : 0] =
            StatRow(rig.context, "memory barriers recorded (ALL_COMMANDS, between replayed ops)");
    }
    CHECK(barriers[0] == barriers[1]);
}

TEST_CASE("NVN render conditions: predicates computed ahead keep the pass open and stay exact",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsExtConditionalRendering()) {
        SKIP("VK_EXT_conditional_rendering is not available");
    }
    for (const bool import : {true, false}) {
        INFO("host import " << import);
        FakeMemory memory;
        u8* data = memory.Add(POOL_VA, 64_KiB);
        std::memset(data, 0xCD, 64_KiB);
        memory.Add(TEXTURE_POOL_VA, 1_MiB);
        Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr,
                                     {.allow_host_import = import, .early_submit = false});
        context.SetGuestMemory(&memory);
        context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                            .flags = POOL_CPU_CACHED});
        context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                            .flags = 1 });
        VC::TextureDesc target{};
        target.target = 1;
        target.format = 0x25;
        target.width = 16;
        target.height = 16;
        target.depth = 1;
        target.levels = 1;
        target.serial = 10;
        target.pool_serial = 2;
        target.pool_offset = 0;
        context.CreateTexture(target);
        const auto store = StoreProgram(0, 0x1337);
        context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, store));

        constexpr u64 PAIRS = 0x2000;
        constexpr u64 STORES = 0x4000;
        constexpr u32 IF_EQUAL = 0;
        constexpr u32 IF_NOT_EQUAL = 1;
        const auto pair = [&](u32 index, u64 a, u64 b) {
            std::memcpy(data + PAIRS + index * 0x20, &a, sizeof(a));
            std::memcpy(data + PAIRS + index * 0x20 + 16, &b, sizeof(b));
        };
        pair(0, 1, 0);
        pair(1, 3, 3);
        pair(2, 5, 5);
        pair(3, 7, 9);
        pair(4, 0, 0x1337);

        std::vector<u64> list;
        const VC::RenderTargetRef color{.texture = {.serial = 10, .level = 0, .layer = 0}};
        Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
             {reinterpret_cast<const u8*>(&color), sizeof(color)});
        Push(list, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = 1});
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
        const auto draw = [&](u64 offset) {
            const VC::BufferRange range{POOL_VA + offset, 16};
            Push(list, VC::Op::BindStorageBuffers,
                 VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
                 {reinterpret_cast<const u8*>(&range), sizeof(range)});
            Push(list, VC::Op::Draw,
                 VC::DrawPayload{.mode = 4, .first = 0, .count = 3, .instance_count = 1});
        };
        const auto gated_draw = [&](u32 mode, u32 index, u64 offset) {
            Push(list, VC::Op::SetRenderCondition,
                 VC::SetRenderConditionPayload{
                     .kind = 0, .mode = mode, .address = POOL_VA + PAIRS + index * 0x20});
            draw(offset);
            Push(list, VC::Op::SetRenderCondition, VC::SetRenderConditionPayload{.kind = 1});
        };
        draw(STORES);
        gated_draw(IF_NOT_EQUAL, 0, STORES + 0x100);
        gated_draw(IF_NOT_EQUAL, 1, STORES + 0x200);
        gated_draw(IF_EQUAL, 2, STORES + 0x300);
        gated_draw(IF_EQUAL, 3, STORES + 0x400);
        draw(PAIRS + 4 * 0x20);
        gated_draw(IF_EQUAL, 4, STORES + 0x500);
        PushEnd(list);
        context.Submit(MakeSubmission(1, std::move(list), {VERTEX_PROGRAM, 10, 1, 2}));
        REQUIRE(context.Wait(1, 60s));

        const Vulkan::Nvn::ContextStats stats = context.Stats();
        REQUIRE(stats.ops_failed == 0);
        REQUIRE(stats.ops_unsupported == 0);
        CHECK(WordAt(data, STORES) == 0x1337);
        CHECK(WordAt(data, STORES + 0x100) == 0x1337);
        CHECK(WordAt(data, STORES + 0x200) == 0xCDCDCDCDu);
        CHECK(WordAt(data, STORES + 0x300) == 0x1337);
        CHECK(WordAt(data, STORES + 0x400) == 0xCDCDCDCDu);
        CHECK(WordAt(data, PAIRS + 4 * 0x20) == 0x1337);
        CHECK(WordAt(data, STORES + 0x500) == 0x1337);
        CHECK(stats.render_conditions_cpu == 0);
        const u64 condition_breaks = StatRow(context, "render_pass_break: render condition");
        CHECK(condition_breaks == 2);
        CHECK(stats.render_conditions_gpu == 6);
        CHECK(stats.render_conditions_prefetched == 3);
    }
}

TEST_CASE("NVN render conditions: more conditions than one batch stay exact", "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsExtConditionalRendering()) {
        SKIP("VK_EXT_conditional_rendering is not available");
    }
    constexpr u32 COUNT = 700;
    constexpr u64 POOL_BYTES = 512_KiB;
    constexpr u64 PAIRS = 0x8000;
    constexpr u64 STORES = 0x10000;
    for (const bool import : {true, false}) {
        for (const bool early : {false, true}) {
            INFO("host import " << import << " early submit " << early);
            FakeMemory memory;
            u8* data = memory.Add(POOL_VA, POOL_BYTES);
            std::memset(data, 0xCD, POOL_BYTES);
            memory.Add(TEXTURE_POOL_VA, 1_MiB);
            Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr,
                                         {.allow_host_import = import, .early_submit = early});
            context.SetGuestMemory(&memory);
            context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = POOL_BYTES,
                                .flags = POOL_CPU_CACHED});
            context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                                .flags = 1});
            VC::TextureDesc target{};
            target.target = 1;
            target.format = 0x25;
            target.width = 16;
            target.height = 16;
            target.depth = 1;
            target.levels = 1;
            target.serial = 10;
            target.pool_serial = 2;
            target.pool_offset = 0;
            context.CreateTexture(target);
            const auto store = StoreProgram(0, 0x1337);
            context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, store));

            const auto passes = [](u32 index) { return index % 3 != 0; };
            for (u32 index = 0; index < COUNT; ++index) {
                const u64 report[4]{index, u64{index} << 40, passes(index) ? index + 1 : index,
                                    u64{index} << 41};
                std::memcpy(data + PAIRS + index * 0x20, report, sizeof(report));
            }

            std::vector<u64> list;
            const VC::RenderTargetRef color{.texture = {.serial = 10, .level = 0, .layer = 0}};
            Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
                 {reinterpret_cast<const u8*>(&color), sizeof(color)});
            Push(list, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = 1});
            Push(list, VC::Op::BindProgram,
                 VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
            for (u32 index = 0; index < COUNT; ++index) {
                Push(list, VC::Op::SetRenderCondition,
                     VC::SetRenderConditionPayload{
                         .kind = 0, .mode = 1, .address = POOL_VA + PAIRS + index * 0x20});
                const VC::BufferRange range{POOL_VA + STORES + index * 0x100, 16};
                Push(list, VC::Op::BindStorageBuffers,
                     VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
                     {reinterpret_cast<const u8*>(&range), sizeof(range)});
                Push(list, VC::Op::Draw,
                     VC::DrawPayload{.mode = 4, .first = 0, .count = 3, .instance_count = 1});
                Push(list, VC::Op::SetRenderCondition, VC::SetRenderConditionPayload{.kind = 1});
            }
            PushEnd(list);
            context.Submit(MakeSubmission(1, std::move(list), {VERTEX_PROGRAM, 10, 1, 2}));
            REQUIRE(context.Wait(1, 60s));

            const Vulkan::Nvn::ContextStats stats = context.Stats();
            REQUIRE(stats.ops_failed == 0);
            REQUIRE(stats.ops_unsupported == 0);
            for (u32 index = 0; index < COUNT; ++index) {
                INFO("condition " << index);
                REQUIRE(WordAt(data, STORES + index * 0x100) ==
                        (passes(index) ? 0x1337u : 0xCDCDCDCDu));
            }
            CHECK(stats.draw_records == COUNT);
            CHECK(stats.render_condition_batches >= 3);
            if (!early) {
                CHECK(stats.render_condition_batches == 3);
                CHECK(stats.render_conditions_gpu == COUNT);
                CHECK(stats.render_conditions_unused == 0);
            }
        }
    }
}

TEST_CASE("NVN draw: without render targets a draw rasterizes over NVN's no-target surface clip",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    constexpr Inst AstPosition{{0xff007322, 0x00007000, 0x00000cff, 0x000fe200}};
    constexpr u32 ONE_64TH = 0x3c800000;
    constexpr u32 ONE = 0x3f800000;
    const std::array<Inst, 6> point{{AddImm(0, 255, ONE_64TH), AddImm(1, 255, ONE_64TH),
                                     AddImm(2, 255, 0), AddImm(3, 255, ONE), AstPosition, Exit}};
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, point));

    const u32 limit = (std::min)({32768u, vulkan->device->GetMaxFramebufferWidth(),
                                  vulkan->device->GetMaxFramebufferHeight()});
    const f32 corner = static_cast<f32>(limit - 128);
    constexpr u64 REPORTS = 0x2000;
    std::vector<u64> list;
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 0}, {});
    const VC::ViewportRect viewport{corner, corner, 64.0f, 64.0f};
    Push(list, VC::Op::SetViewports, VC::SetViewportsPayload{.first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&viewport), sizeof(viewport)});
    Push(list, VC::Op::SetPointSize, VC::F32Payload{.value = 1.0f});
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
    Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
    Push(list, VC::Op::Draw, VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
    Push(list, VC::Op::ReportCounter,
         VC::ReportCounterPayload{.address = POOL_VA + REPORTS, .counter_type = SAMPLES_PASSED});
    PushEnd(list);
    context.Submit(MakeSubmission(1, std::move(list), {VERTEX_PROGRAM, 1}));
    REQUIRE(context.Wait(1, 60s));

    const Vulkan::Nvn::ContextStats stats = context.Stats();
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
    CHECK(StatRow(context, "render_pass_begins") == 1);
    CHECK(WordAt(data, REPORTS) == 1);
    CHECK(WordAt(data, REPORTS + 4) == 0);
}

TEST_CASE("NVN draw: alpha test follows the reference value without a new pipeline",
          "[nvn][compute][alpha-test]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                        .flags = 1});
    VC::TextureDesc target{};
    target.target = 1;
    target.format = 0x25;
    target.width = target.height = 16;
    target.depth = target.levels = 1;
    target.serial = 10;
    target.pool_serial = 2;
    context.CreateTexture(target);
    constexpr Inst position{{0xff007322, 0x00007000, 0x00000cff, 0x000fe200}};
    constexpr u32 HALF = 0x3f000000;
    constexpr u32 ONE = 0x3f800000;
    const std::array<Inst, 6> point{{AddImm(0, 255, 0x3d800000), AddImm(1, 255, 0x3d800000),
                                     AddImm(2, 255, 0), AddImm(3, 255, ONE), position, Exit}};
    const std::array<Inst, 5> color{{AddImm(0, 255, ONE), AddImm(1, 255, ONE),
                                     AddImm(2, 255, ONE), AddImm(3, 255, HALF), Exit}};
    VC::ProgramDesc program = MakeVertexProgram(VERTEX_PROGRAM, point);
    VC::ProgramDesc fragment = MakeVertexProgram(VERTEX_PROGRAM, color);
    fragment.control[0][0x56] = 1;
    Put32(fragment.code[0], 0, 5u << 10);
    Put32(fragment.code[0], offsetof(Shader::ProgramHeader, ps.omap.target), 0xf);
    program.control[1] = std::move(fragment.control[0]);
    program.code[1] = std::move(fragment.code[0]);
    program.stage_mask |= 1u << 1;
    context.CreateProgram(std::move(program));

    std::vector<u64> list;
    const VC::RenderTargetRef attachment{.texture = {.serial = 10}};
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
         {reinterpret_cast<const u8*>(&attachment), sizeof(attachment)});
    const VC::ViewportRect viewport{0.0f, 0.0f, 16.0f, 16.0f};
    Push(list, VC::Op::SetViewports, VC::SetViewportsPayload{.first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&viewport), sizeof(viewport)});
    Push(list, VC::Op::SetPointSize, VC::F32Payload{.value = 1.0f});
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 0b11});
    constexpr u32 GREATER = 5;
    const u32 state = VC::ColorState::WithAlphaFunc(VC::ColorState::Defaults(), GREATER);
    Push(list, VC::Op::BindState,
         VC::BindStatePayload{static_cast<u32>(VC::StateKind::Color), sizeof(state)},
         {reinterpret_cast<const u8*>(&state), sizeof(state)});
    const std::array<f32, 5> references{0.25f, 0.75f, 0.4f, 0.5f, 0.0f};
    for (u32 i = 0; i < references.size(); ++i) {
        Push(list, VC::Op::SetAlphaRef, VC::SetAlphaRefPayload{.reference = references[i]});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        Push(list, VC::Op::ReportCounter,
             VC::ReportCounterPayload{.address = POOL_VA + i * 16, .counter_type = SAMPLES_PASSED});
    }
    PushEnd(list);
    context.Submit(MakeSubmission(1, std::move(list), {VERTEX_PROGRAM, 10, 1, 2}));
    REQUIRE(context.Wait(1, 60s));
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
    for (u32 i = 0; i < references.size(); ++i) {
        CAPTURE(references[i]);
        CHECK(WordAt(data, i * 16) == (references[i] < 0.5f ? 1u : 0u));
    }
    CHECK(context.DescribeMemory().find("pipelines graphics 1 ") != std::string::npos);
}

TEST_CASE("NVN draw: a sampled depth target stays readable across clears and writable passes",
          "[nvn][compute][pass_state]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const auto resolution = GENERATE(Settings::ResolutionSetup::Res1X,
                                     Settings::ResolutionSetup::Res2X);
    const auto saved = Settings::values.resolution_info;
    SCOPE_EXIT {
        Settings::values.resolution_info = saved;
    };
    Settings::TranslateResolutionInfo(resolution, Settings::values.resolution_info);
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 2_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 2_MiB,
                        .flags = 1 });
    VC::TextureDesc target{};
    target.target = 1;
    target.format = 0x35;
    target.width = target.height = 320;
    target.depth = target.levels = 1;
    target.serial = 10;
    target.pool_serial = 2;
    context.CreateTexture(target);
    target.format = 0x25;
    target.serial = 11;
    target.pool_offset = 1_MiB;
    context.CreateTexture(target);
    VC::SamplerDesc sampler{};
    sampler.serial = 20;
    sampler.wrap_s = sampler.wrap_t = sampler.wrap_r = 7;
    context.CreateSampler(sampler);

    constexpr Inst position{{0xff007322, 0x00007000, 0x00000cff, 0x000fe200}};
    const std::array<Inst, 9> point{{
        AddImm(4, 255, 0x3f000000), AddImm(3, 255, 0x3f000000),
        {{0x04047b60, 0x30800803, 0x049e01ff, 0x000f4800}},
        AddImm(0, 4, 0), AddImm(1, 255, 0x3c800000),
        AddImm(2, 255, 0), AddImm(3, 255, 0x3f800000), position, Exit,
    }};
    auto vertex = MakeVertexProgram(VERTEX_PROGRAM, point);
    vertex.control[0][0xb3] = 1;
    context.CreateProgram(std::move(vertex));
    std::vector<u64> list;
    const std::array<VC::RenderTargetRef, 2> targets{{
        {.texture = {.serial = 11}}, {.texture = {.serial = 10}},
    }};
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 1},
         {reinterpret_cast<const u8*>(targets.data()), sizeof(targets)});
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
    const u64 handle = 1 | u64{1} << 20;
    Push(list, VC::Op::BindTextures, VC::BindHandlesPayload{.stage = 0, .first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
    Push(list, VC::Op::SetPointSize, VC::F32Payload{.value = 1.0f});
    const VC::ViewportRect viewport{0, 0, 320, 320};
    Push(list, VC::Op::SetViewports, VC::SetViewportsPayload{.first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&viewport), sizeof(viewport)});
    const VC::DepthRange range{0.0f, 0.125f};
    Push(list, VC::Op::SetDepthRanges, VC::SetDepthRangesPayload{.first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&range), sizeof(range)});
    const auto scissor = [&](s32 x, s32 width) {
        const VC::ScissorRect rect{x, 0, width, 320};
        Push(list, VC::Op::SetScissors, VC::SetScissorsPayload{.first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&rect), sizeof(rect)});
    };
    using DS = VC::DepthStencilState;
    constexpr u32 STENCIL_REPLACE = 3;
    for (u32 i = 0; i < 5; ++i) {
        auto state = DS::WithDepthTestEnable(DS::Defaults(), i != 0);
        state = DS::WithDepthWriteEnable(state, i == 0 || i == 2);
        state = DS::WithStencilTestEnable(state, i >= 3);
        if (i == 4) {
            state = DS::WithFrontDepthPassOp(state, STENCIL_REPLACE);
            state = DS::WithBackDepthPassOp(state, STENCIL_REPLACE);
        }
        Push(list, VC::Op::BindState,
             VC::BindStatePayload{static_cast<u32>(VC::StateKind::DepthStencil), sizeof(state)},
             {reinterpret_cast<const u8*>(&state), sizeof(state)});
        scissor(0, 320);
        Push(list, VC::Op::ClearDepthStencil,
             VC::ClearDepthStencilPayload{.depth = i == 1 ? 0.75f : 0.25f, .depth_mask = 1,
                                          .stencil = 37, .stencil_mask = 255});
        scissor(i == 1 ? 278 : 198, 4);
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        Push(list, VC::Op::ReportCounter,
             VC::ReportCounterPayload{.address = POOL_VA + i * 16, .counter_type = SAMPLES_PASSED});
    }
    PushEnd(list);
    auto submission = MakeSubmission(1, std::move(list), {VERTEX_PROGRAM, 10, 11, 20, 1, 2});
    submission.texture_pool_snapshot = VC::IdSnapshot{
        std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 10})};
    submission.sampler_pool_snapshot = VC::IdSnapshot{
        std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
    context.Submit(std::move(submission));
    REQUIRE(context.Wait(1, 60s));
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
    for (u32 i = 0; i < 5; ++i) {
        CAPTURE(i);
        CHECK(WordAt(data, i * 16) == 1);
    }
    std::vector<VC::SinkStat> rows;
    context.CollectStats(rows);
    const auto row = std::ranges::find(rows, "feedback_copy", &VC::SinkStat::reason);
    REQUIRE(row != rows.end());
    CHECK(row->count == (vulkan->device->ApiVersion() >= VK_API_VERSION_1_3 ? 2 : 5));
}

TEST_CASE("NVN draw: a 2D texture sampled as 3D is copied again only after a write",
          "[nvn][compute][pass_state][feedback-contents]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    u8* textures = memory.Add(TEXTURE_POOL_VA, 2_MiB);
    std::memset(textures + 1_MiB, 64, 4_KiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 2_MiB,
                        .flags = POOL_CPU_CACHED});
    VC::TextureDesc desc{};
    desc.target = 1;
    desc.format = 0x25;
    desc.width = desc.height = 320;
    desc.depth = desc.levels = 1;
    desc.serial = 10;
    desc.pool_serial = 2;
    context.CreateTexture(desc);
    desc.width = desc.height = 8;
    desc.serial = 11;
    desc.pool_offset = 1_MiB;
    context.CreateTexture(desc);
    VC::SamplerDesc sampler{};
    sampler.serial = 20;
    sampler.wrap_s = sampler.wrap_t = sampler.wrap_r = 7;
    context.CreateSampler(sampler);

    constexpr Inst position{{0xff007322, 0x00007000, 0x00000cff, 0x000fe200}};
    const std::array<Inst, 10> point{{
        AddImm(4, 255, 0x3f000000), AddImm(5, 255, 0x3f000000), AddImm(3, 255, 0x3f000000),
        {{0x04047b60, 0x50800803, 0x049e01ff, 0x000f4800}},
        AddImm(0, 4, 0), AddImm(1, 255, 0x3c800000),
        AddImm(2, 255, 0), AddImm(3, 255, 0x3f800000), position, Exit,
    }};
    auto vertex = MakeVertexProgram(VERTEX_PROGRAM, point);
    vertex.control[0][0xb3] = 1;
    context.CreateProgram(std::move(vertex));
    std::vector<u64> list;
    const auto bind_target = [&](u64 serial) {
        const VC::RenderTargetRef target{.texture = {.serial = serial}};
        Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
             {reinterpret_cast<const u8*>(&target), sizeof(target)});
    };
    const auto scissor = [&](s32 x, s32 width) {
        const VC::ScissorRect rect{x, 0, width, 320};
        Push(list, VC::Op::SetScissors, VC::SetScissorsPayload{.first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&rect), sizeof(rect)});
    };
    const auto draw = [&](u32 slot, s32 x) {
        scissor(x, 4);
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        Push(list, VC::Op::ReportCounter,
             VC::ReportCounterPayload{.address = POOL_VA + slot * 16,
                                      .counter_type = SAMPLES_PASSED});
        Push(list, VC::Op::Barrier, VC::BarrierPayload{.bits = 0x11});
    };
    bind_target(10);
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
    const u64 handle = 1 | u64{1} << 20;
    Push(list, VC::Op::BindTextures, VC::BindHandlesPayload{.stage = 0, .first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
    Push(list, VC::Op::SetPointSize, VC::F32Payload{.value = 1.0f});
    const VC::ViewportRect viewport{0, 0, 320, 320};
    Push(list, VC::Op::SetViewports, VC::SetViewportsPayload{.first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&viewport), sizeof(viewport)});
    for (u32 i = 0; i < 3; ++i) {
        draw(i, 198);
    }
    bind_target(11);
    scissor(0, 320);
    const u32 level = std::bit_cast<u32>(0.75f);
    Push(list, VC::Op::ClearColor,
         VC::ClearColorPayload{.index = 0, .mask = 15, .color = {level, level, level, level}});
    bind_target(10);
    for (u32 i = 3; i < 6; ++i) {
        draw(i, 278);
    }
    PushEnd(list);
    auto submission = MakeSubmission(1, std::move(list), {VERTEX_PROGRAM, 10, 11, 20, 1, 2});
    submission.texture_pool_snapshot = VC::IdSnapshot{
        std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 11})};
    submission.sampler_pool_snapshot = VC::IdSnapshot{
        std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
    context.Submit(std::move(submission));
    REQUIRE(context.Wait(1, 60s));
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
    for (u32 i = 0; i < 6; ++i) {
        CAPTURE(i);
        CHECK(WordAt(data, i * 16) == 1);
    }
    std::vector<VC::SinkStat> rows;
    context.CollectStats(rows);
    const auto row = std::ranges::find(
        rows, "placeholder 1x1x1 2D sampled as 3D/cube (typed copy bound)", &VC::SinkStat::reason);
    REQUIRE(row != rows.end());
    CHECK(row->count == 2);
}

TEST_CASE("NVN draw: unchanged dynamic state survives a masked clear",
          "[nvn][compute][pass_state][shader-refresh]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    bool refresh = false;
    SECTION("masked clear in the same submission") {}
    SECTION("shader refresh between submissions") {
        refresh = true;
    }
    struct RestoreRefresh {
        bool previous = Settings::values.nvn_shader_refresh.GetValue();
        ~RestoreRefresh() {
            Settings::values.nvn_shader_refresh.SetValue(previous);
        }
    } restore;
    Settings::values.nvn_shader_refresh.SetValue(refresh);
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr,
                                 {.early_submit = false, .shader_refresh_interval = 0s});
    if (refresh) {
        context.SetTitleId(0x1234);
    }
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2,
                        .guest_address = TEXTURE_POOL_VA,
                        .size = 1_MiB,
                        .flags = 1 });
    VC::TextureDesc target{};
    target.target = 1;
    target.format = 0x25;
    target.width = target.height = 64;
    target.depth = target.levels = 1;
    target.serial = 10;
    target.pool_serial = 2;
    context.CreateTexture(target);
    constexpr Inst position{{0xff007322, 0x00007000, 0x00000cff, 0x000fe200}};
    const std::array<Inst, 6> point{{AddImm(0, 255, 0x3c800000), AddImm(1, 255, 0x3c800000),
                                     AddImm(2, 255, 0), AddImm(3, 255, 0x3f800000), position,
                                     Exit}};
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, point));
    std::vector<u64> list;
    const VC::RenderTargetRef color{.texture = {.serial = 10}};
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
         {reinterpret_cast<const u8*>(&color), sizeof(color)});
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
    Push(list, VC::Op::SetPointSize, VC::F32Payload{.value = 1.0f});
    u64 seq = 0;
    for (u32 draw = 0; draw < 2; ++draw) {
        if (draw != 0) {
            VC::ClearColorPayload clear{};
            clear.mask = 1;
            clear.color[0] = 1.0f;
            Push(list, VC::Op::ClearColor, clear);
        }
        const VC::ViewportRect viewport{0.0f, 0.0f, 64.0f, 64.0f};
        Push(list, VC::Op::SetViewports, VC::SetViewportsPayload{.first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&viewport), sizeof(viewport)});
        Push(list, VC::Op::SetLineWidth, VC::F32Payload{.value = 1.0f});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        Push(list, VC::Op::ReportCounter,
             VC::ReportCounterPayload{.address = POOL_VA + draw * 16,
                                      .counter_type = SAMPLES_PASSED});
        if (refresh) {
            PushEnd(list);
            context.Submit(MakeSubmission(++seq, std::move(list), {VERTEX_PROGRAM, 10, 1, 2}));
            list.clear();
            REQUIRE(context.Wait(seq, 60s));
            CHECK(context.DescribeMemory().find("pipelines graphics 1") != std::string::npos);
            for (u32 i = 0; i < 2; ++i) {
                context.Present({.seq = ++seq, .queue = 0});
            }
            context.Submit(MakeSubmission(++seq, {}, {}));
            REQUIRE(context.Wait(seq, 60s));
        }
    }
    if (!refresh) {
        PushEnd(list);
        context.Submit(MakeSubmission(++seq, std::move(list), {VERTEX_PROGRAM, 10, 1, 2}));
        REQUIRE(context.Wait(seq, 60s));
    } else {
        CHECK(context.DescribeMemory().find("shader refreshes 3") != std::string::npos);
    }
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
    CHECK(WordAt(data, 0) == 1);
    CHECK(WordAt(data, 16) == 1);
}

TEST_CASE("Shader refresh retains queued compute pipelines until GPU completion",
          "[nvn][compute][shader-refresh]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    struct RestoreRefresh {
        bool previous = Settings::values.nvn_shader_refresh.GetValue();
        ~RestoreRefresh() {
            Settings::values.nvn_shader_refresh.SetValue(previous);
        }
    } restore;
    Settings::values.nvn_shader_refresh.SetValue(true);
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr,
                                 {.early_submit = false, .shader_refresh_interval = 0s});
    context.SetGuestMemory(&memory);
    context.SetTitleId(0x1234);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
    context.CreateProgram(
        MakeProgram(PROGRAM, FillProgramBase(0x20, 100), {.uniform = 1, .storage = 1}));
    constexpr u32 FLIGHTS = 8;
    constexpr u32 GROUP_COUNT = 16;
    u64 seq = 0;
    for (u32 flight = 0; flight < FLIGHTS; ++flight) {
        std::vector<u64> list;
        BindCompute(list, PROGRAM, POOL_VA + 0x1000 + flight * 0x100, GROUP_COUNT * sizeof(u32));
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = GROUP_COUNT, .y = 1, .z = 1});
        PushEnd(list);
        context.Submit(MakeSubmission(++seq, std::move(list), {PROGRAM, 1}));
        context.Present({.seq = ++seq, .queue = 0});
        context.Present({.seq = ++seq, .queue = 0});
    }
    context.Submit(MakeSubmission(++seq, {}, {}));
    REQUIRE(context.Wait(seq, 60s));
    CHECK(context.DescribeMemory().find("shader refreshes 15") != std::string::npos);
    for (u32 flight = 0; flight < FLIGHTS; ++flight) {
        for (u32 word = 0; word < GROUP_COUNT; ++word) {
            CHECK(WordAt(data, 0x1000 + flight * 0x100 + word * sizeof(u32)) == 100 + word);
        }
    }
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN draw: asynchronous shaders skip only eligible draws on recurring targets",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    struct RestoreSetting {
        bool previous = Settings::values.use_asynchronous_shaders.GetValue();
        ~RestoreSetting() {
            Settings::values.use_asynchronous_shaders.SetValue(previous);
        }
    } restore;
    Settings::values.use_asynchronous_shaders.SetValue(true);

    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB,
                        .flags = 1 });
    constexpr u64 TARGET = 10;
    context.CreateTexture({.target = 1, .format = 0x25, .width = 64, .height = 64, .depth = 1,
                           .levels = 1, .serial = TARGET, .pool_serial = 2});
    constexpr Inst AstPosition{{0xff007322, 0x00007000, 0x00000cff, 0x000fe200}};
    constexpr u32 ONE_64TH = 0x3c800000;
    constexpr u32 ONE = 0x3f800000;
    const auto point = [&](u32 z) {
        return std::array<Inst, 6>{{AddImm(0, 255, ONE_64TH), AddImm(1, 255, ONE_64TH),
                                    AddImm(2, 255, z), AddImm(3, 255, ONE), AstPosition, Exit}};
    };
    const auto small = point(0);
    const auto large = point(0x3e800000);
    const auto cold = point(0x3f000000);
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, small));
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM + 1, large));
    const auto store = StoreProgram(0, 0x1337);
    VC::ProgramDesc storing = MakeVertexProgram(VERTEX_PROGRAM + 2, store);
    storing.code[0][2] |= 0x01;
    context.CreateProgram(storing);
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM + 3, cold));

    const auto row = [&](std::string_view name) {
        std::vector<VC::SinkStat> rows;
        context.CollectStats(rows);
        for (const VC::SinkStat& stat : rows) {
            if (stat.reason == name) {
                return stat.count;
            }
        }
        return u64{~0ull};
    };
    constexpr u64 REPORTS = 0x2000;
    constexpr u64 STORAGE = 0x4000;
    u64 seq = 0;
    const auto draw = [&](u64 program, u32 count, bool discard, bool has_target) {
        ++seq;
        std::vector<u64> list;
        const VC::RenderTargetRef color{.texture = {.serial = TARGET}};
        if (has_target) {
            Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 0},
                 {reinterpret_cast<const u8*>(&color), sizeof(color)});
        } else {
            Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 0}, {});
        }
        const VC::ViewportRect viewport{0.0f, 0.0f, 64.0f, 64.0f};
        Push(list, VC::Op::SetViewports, VC::SetViewportsPayload{.first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&viewport), sizeof(viewport)});
        Push(list, VC::Op::SetPointSize, VC::F32Payload{.value = 1.0f});
        Push(list, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = discard ? 1u : 0u});
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = program, .stages = 1u << 0});
        const VC::BufferRange range{POOL_VA + STORAGE, 4096};
        Push(list, VC::Op::BindStorageBuffers,
             VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&range), sizeof(range)});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = count, .instance_count = 1});
        Push(list, VC::Op::ReportCounter,
             VC::ReportCounterPayload{.address = POOL_VA + REPORTS + 16 * seq,
                                      .counter_type = SAMPLES_PASSED});
        PushEnd(list);
        context.Submit(MakeSubmission(seq, std::move(list), {program, 1, 2, TARGET}));
        REQUIRE(context.Wait(seq, 60s));
        return WordAt(data, REPORTS + 16 * seq);
    };

    CHECK(draw(VERTEX_PROGRAM + 1, 7, false, false) == 7);
    CHECK(draw(VERTEX_PROGRAM + 3, 7, false, true) == 7);
    CHECK(row("draw skipped awaiting async pipeline") == 0);

    for (u32 frame = 0; frame < 8; ++frame) {
        context.Present({.seq = ++seq, .queue = 0});
        REQUIRE(draw(VERTEX_PROGRAM, 1, false, true) == 1);
    }

    CHECK(draw(VERTEX_PROGRAM + 1, 7, false, true) == 0);
    CHECK(row("draw skipped awaiting async pipeline") == 1);

    CHECK(draw(VERTEX_PROGRAM + 1, 1, false, true) == 1);
    CHECK(draw(VERTEX_PROGRAM + 1, 7, false, true) == 7);
    draw(VERTEX_PROGRAM + 2, 7, true, true);
    CHECK(WordAt(data, STORAGE) == 0x1337);
    CHECK(row("draw skipped awaiting async pipeline") == 1);
    const Vulkan::Nvn::ContextStats stats = context.Stats();
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
}


namespace {

constexpr Inst Ldg(u32 rd, u32 ra) {
    return {{0x00007381 | (rd << 16) | (ra << 24), 0, 0x001e8900, Sched}};
}

std::array<Inst, 9> AddProgram() {
    return {{S2R(0, SR_CTAID_X), MovC0(2, 0x20), MovC0(3, 0x24), MulImm(5, 0, 4), Add(2, 2, 5),
             Ldg(6, 2), AddImm(6, 6, 100), Stg(2, 6), Exit}};
}

std::array<Inst, 7> ReadProgram() {
    return {{S2R(0, SR_CTAID_X), MovC0(2, 0x20), MovC0(3, 0x24), MulImm(5, 0, 4), Add(2, 2, 5),
             Ldg(6, 2), Exit}};
}

struct MirrorRig {
    MirrorRig(HeadlessVulkan& vulkan, std::span<const Inst> program)
        : context(*vulkan.device, vulkan.submit_mutex, nullptr, {.allow_host_import = false}) {
        context.SetGuestMemory(&memory);
        this->program = MakeProgram(PROGRAM, program, {.uniform = 1, .storage = 1});
    }
    void Start(u64 pool_size) {
        context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = pool_size,
                            .flags = POOL_CPU_CACHED});
        context.CreateProgram(program);
    }
    void Run(u64 address, u32 groups, u64 size = 4096) {
        std::vector<u64> list;
        BindCompute(list, PROGRAM, address, size);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = groups, .y = 1, .z = 1});
        PushEnd(list);
        ++seq;
        context.Submit(MakeSubmission(seq, std::move(list), {PROGRAM, 1}));
        REQUIRE(context.Wait(seq, 60s));
    }

    FakeMemory memory;
    Vulkan::Nvn::Context context;
    VC::ProgramDesc program;
    u64 seq{0};
};

}

TEST_CASE("NVN mirror pool: only the guest pages that changed are copied again",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    MirrorRig rig(*vulkan, ReadProgram());
    rig.memory.tracking = false;
    u8* data = rig.memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    rig.Start(64_KiB);

    rig.Run(STORAGE_VA, 6);
    Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.pools_mirrored == 1);
    REQUIRE(stats.pools_mirrored_no_import == 1);
    REQUIRE(stats.pools_imported == 0);
    REQUIRE(stats.mirror_upload_bytes == 4096);
    REQUIRE(stats.mirror_upload_runs == 1);

    rig.Run(STORAGE_VA, 6);
    stats = rig.context.Stats();
    REQUIRE(stats.mirror_upload_bytes == 4096);
    REQUIRE(stats.mirror_ranges_clean == 1);

    data[0x1100] = 0x5A;
    rig.Run(STORAGE_VA, 6);
    stats = rig.context.Stats();
    REQUIRE(stats.mirror_upload_bytes == 8192);
    REQUIRE(stats.mirror_upload_runs == 2);

    rig.Run(STORAGE_VA, 6, 8192);
    stats = rig.context.Stats();
    REQUIRE(stats.mirror_upload_bytes == 12288);
    data[0x1200] = 0x5B;
    rig.Run(STORAGE_VA, 6, 8192);
    stats = rig.context.Stats();
    REQUIRE(stats.mirror_upload_bytes == 16384);
    REQUIRE(stats.mirror_upload_runs == 4);
    REQUIRE(stats.mirror_pages_trusted == 0);
    REQUIRE(stats.ops_failed == 0);
}

TEST_CASE("NVN mirror pool: pending GPU pages skip hashes without losing later CPU changes",
          "[nvn][compute][mirror][mirror-owned]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const u64 written_bytes = GENERATE(u64{16}, u64{4096});
    FakeMemory memory;
    memory.tracking = false;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xcd, 64_KiB);
    constexpr u64 OUTPUT_VA = POOL_VA + 1_MiB;
    u8* output = memory.Add(OUTPUT_VA, 4096);
    std::atomic<bool> release{false}, entered{false};
    std::atomic<u32> phase{};
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr,
                                 {.allow_host_import = false,
                                  .early_submit = false,
                                  .mirror_hash_tracked = false,
                                  .on_queue_submit = [&] {
                                      u32 expected = 3;
                                      if (!phase.compare_exchange_strong(expected, 4)) {
                                          expected = 5;
                                          phase.compare_exchange_strong(expected, 6);
                                      }
                                  }});
    struct ReleaseCompletion {
        std::atomic<bool>& release;
        ~ReleaseCompletion() {
            release.store(true);
        }
    } unblock{release};
    const auto await = [](const auto& ready) {
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (!ready()) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
            std::this_thread::sleep_for(1ms);
        }
        return true;
    };
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
    context.CreatePool(
        {.serial = 2, .guest_address = OUTPUT_VA, .size = 4096, .flags = POOL_CPU_CACHED});
    context.CreateProgram(
        MakeProgram(PROGRAM, FillProgramBase(0x20, 100), {.uniform = 1, .storage = 1}));
    const auto copy = [&](u64 seq) {
        std::vector<u64> list;
        Push(list, VC::Op::CopyBufferToBuffer,
             VC::CopyBufferToBufferPayload{.src = STORAGE_VA, .dst = OUTPUT_VA, .size = 4096});
        PushEnd(list);
        context.Submit(MakeSubmission(seq, std::move(list), {1, 2}));
    };
    copy(1);
    REQUIRE(context.Wait(1, 20s));
    context.SetCompletionCallback([&](u64 seq) {
        if (seq == 2) {
            entered.store(true);
            while (!release.load()) {
                std::this_thread::sleep_for(1ms);
            }
        }
    });
    context.Submit(MakeSubmission(2, {}, {}));
    REQUIRE(await([&] { return entered.load(); }));
    std::vector<u64> writes;
    BindCompute(writes, PROGRAM, STORAGE_VA, written_bytes);
    Push(writes, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
    PushEnd(writes);
    phase.store(3);
    context.Submit(MakeSubmission(3, std::move(writes), {PROGRAM, 1}));
    REQUIRE(await([&] { return phase.load() == 4; }));
    const u64 skipped_before = context.Stats().mirror_pages_gpu_owned;
    const u32 pending_word = 0x12345678;
    memory.CpuWrite(STORAGE_VA + 2048, &pending_word, sizeof(pending_word));
    phase.store(5);
    copy(4);
    REQUIRE(await([&] { return phase.load() == 6; }));
    const u64 skipped = context.Stats().mirror_pages_gpu_owned - skipped_before;
    CHECK(skipped == (written_bytes == 4096 ? 1u : 0u));
    release.store(true);
    REQUIRE(context.Wait(4, 20s));
    CHECK(WordAt(output, 0) == 100);
    CHECK(WordAt(output, 2048) == (written_bytes == 4096 ? 0xcdcdcdcdu : pending_word));
    const u32 cpu_word = 0x87654321;
    memory.CpuWrite(STORAGE_VA + 2048, &cpu_word, sizeof(cpu_word));
    copy(5);
    REQUIRE(context.Wait(5, 20s));
    CHECK(WordAt(output, 0) == 100);
    CHECK(WordAt(output, 2048) == cpu_word);
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN mirror pool: with the page tracker only the pages written are hashed again",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    MirrorRig rig(*vulkan, ReadProgram());
    u8* data = rig.memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    rig.Start(64_KiB);

    rig.Run(STORAGE_VA, 6, 8192);
    Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.mirror_upload_bytes == 8192);
    REQUIRE(stats.mirror_pages_trusted == 0);
    u64 hashed = stats.mirror_pages_hashed;
    u64 trusted = stats.mirror_pages_trusted;
    const auto next = [&] {
        stats = rig.context.Stats();
        const u64 delta = stats.mirror_pages_hashed - hashed;
        hashed = stats.mirror_pages_hashed;
        return delta;
    };

    rig.Run(STORAGE_VA, 6, 8192);
    REQUIRE(next() == 0);
    REQUIRE(stats.mirror_upload_bytes == 8192);
    REQUIRE(stats.mirror_pages_trusted >= trusted + 2);

    const u8 stored = 0x5A;
    rig.memory.CpuWrite(STORAGE_VA + 0x1100, &stored, 1);
    trusted = rig.context.Stats().mirror_pages_trusted;
    rig.Run(STORAGE_VA, 6, 8192);
    const u64 store_hashes = next();
    REQUIRE(store_hashes >= 1);
    REQUIRE(store_hashes <= 2);
    REQUIRE(stats.mirror_upload_bytes == 12288);
    REQUIRE(stats.mirror_pages_trusted > trusted);

    rig.Run(STORAGE_VA, 6, 8192);
    REQUIRE(next() == 0);

    data[0x1200] = 0x5B;
    rig.context.NotifyHostWrite(STORAGE_VA + 0x200, 1);
    rig.Run(STORAGE_VA, 6, 8192);
    REQUIRE(next() >= 1);
    REQUIRE(stats.mirror_upload_bytes == 16384);

    rig.context.NotifyCpuWrite(POOL_VA, 64_KiB);
    rig.Run(STORAGE_VA, 6, 8192);
    REQUIRE(next() == 0);
    REQUIRE(stats.mirror_upload_bytes == 16384);
    REQUIRE(stats.ops_failed == 0);
}

TEST_CASE("NVN mirror pool: a page the GPU wrote is hashed again after its write-back",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    MirrorRig rig(*vulkan, AddProgram());
    u8* data = rig.memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0, 64_KiB);
    rig.Start(64_KiB);

    rig.Run(STORAGE_VA, 6);
    REQUIRE(WordAt(data, 0x1000) == 100);
    const u32 zero = 0;
    rig.memory.CpuWrite(STORAGE_VA, &zero, sizeof(zero));
    rig.Run(STORAGE_VA, 6);
    REQUIRE(WordAt(data, 0x1000) == 100);
    REQUIRE(WordAt(data, 0x1004) == 200);
    REQUIRE(rig.context.Stats().ops_failed == 0);
}

TEST_CASE("NVN mirror pool: a guest write between two uses reaches the GPU",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    MirrorRig rig(*vulkan, AddProgram());
    u8* data = rig.memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    for (u32 i = 0; i < 6; ++i) {
        const u32 value = 1000 + i;
        std::memcpy(data + 0x1000 + i * 4, &value, sizeof(value));
    }
    rig.Start(64_KiB);

    rig.Run(STORAGE_VA, 6);
    for (u32 i = 0; i < 6; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(data, 0x1000 + i * 4) == 1100 + i);
    }

    const u32 replaced = 5000;
    rig.memory.CpuWrite(STORAGE_VA + 2 * 4, &replaced, sizeof(replaced));
    rig.Run(STORAGE_VA, 6);
    for (u32 i = 0; i < 6; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(data, 0x1000 + i * 4) == (i == 2 ? 5100u : 1200 + i));
    }
    REQUIRE(rig.context.Stats().ops_failed == 0);
}

TEST_CASE("NVN mirror pool: a pool over two host runs is mirrored and a range across them works",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 RUN = 64_KiB;
    constexpr u64 START = RUN - 0x40;
    constexpr u32 GROUPS = 32;
    MirrorRig rig(*vulkan, AddProgram());
    u8* first = rig.memory.Add(POOL_VA, RUN);
    u8* second = rig.memory.Add(POOL_VA + RUN, RUN);
    const auto word_at = [&](u32 i) { return i < 16 ? first + START + i * 4 : second + (i - 16) * 4; };
    for (u32 i = 0; i < GROUPS; ++i) {
        const u32 value = 70 + i;
        std::memcpy(word_at(i), &value, sizeof(value));
    }
    rig.Start(2 * RUN);
    rig.Run(POOL_VA + START, GROUPS, 4096);

    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.pools_imported == 0);
    REQUIRE(stats.pools_mirrored == 1);
    REQUIRE(stats.pools_mirrored_discontiguous == 1);
    for (u32 i = 0; i < GROUPS; ++i) {
        INFO("word " << i);
        u32 value;
        std::memcpy(&value, word_at(i), sizeof(value));
        REQUIRE(value == 170 + i);
    }
    REQUIRE(stats.ops_failed == 0);
}


namespace {

constexpr u64 VERTEX_POOL_VA = 0x5000'0000;
constexpr u64 PROGRAM_ATTRIBUTE = 120;
constexpr u64 PROGRAM_UNIFORM = 121;
constexpr u64 PROGRAM_RAW_STORE = 122;
constexpr u64 PROGRAM_RAW_ATOMIC = 123;
constexpr u64 PROGRAM_STORAGE_RAW_ATOMIC = 124;
constexpr u64 PROGRAM_UNIFORM_XY = 125;
constexpr u32 ATOMIC_ADD = 0x04200000;
constexpr u32 F32_ONE_64TH = 0x3c800000;
constexpr u32 F32_ONE = 0x3f800000;
constexpr u32 F32_FIVE = 0x40a00000;
constexpr u32 NVN_FORMAT_R32F = 0x0a;

constexpr Inst MovCb(u32 rd, u32 bank, u32 byte_offset) {
    return {{0xff007624 | (rd << 16), (bank << 22) | (byte_offset << 6), 0x078e00ff, Sched}};
}
constexpr Inst AldAttribute(u32 rd, u32 address) {
    return {{0xff007321 | (rd << 16), (address << 8) | 0xff, 0x00000000, 0x000e2800}};
}
constexpr Inst AstPositionWord{{0xff007322, 0x00007000, 0x00000cff, 0x000fe200}};
constexpr Inst AtomgAdd(u32 rd, u32 ra, u32 rb) {
    return {{0x000073a8 | (rd << 16) | (ra << 24), rb, 0x001ee100, 0x001ea800}};
}

struct VertexMirrorRig {
    VertexMirrorRig(HeadlessVulkan& vulkan, bool vtx_mirror, bool ubo_mirror, u32 vtxcov = 0,
                    std::optional<u64> storage_vram_max_bytes = std::nullopt,
                    u32 vertex_pool_flags = static_cast<u32>(POOL_CPU_CACHED),
                    bool early_submit = true, bool vtxcov_diag = true,
                    bool split_vertex_pool = false)
        : context(*vulkan.device, vulkan.submit_mutex, nullptr,
                  {.early_submit = early_submit,
                   .pool_mirror = 1,
                   .try_storage_vram_max_bytes = storage_vram_max_bytes,
                   .vtx_mirror = vtx_mirror,
                   .ubo_mirror = ubo_mirror,
                   .vtxcov = vtxcov,
                   .vtxcov_diag = vtxcov_diag}) {
        report = memory.Add(POOL_VA, 64_KiB);
        std::memset(report, 0xCD, 64_KiB);
        vertex = memory.Add(VERTEX_POOL_VA, 64_KiB);
        std::memset(vertex, 0, 64_KiB);
        if (split_vertex_pool) {
            std::memset(memory.Add(VERTEX_POOL_VA + 64_KiB, 64_KiB), 0, 64_KiB);
        }
        context.SetGuestMemory(&memory);
        context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                            .flags = POOL_CPU_CACHED});
        context.CreatePool({.serial = 2, .guest_address = VERTEX_POOL_VA,
                            .size = split_vertex_pool ? 128_KiB : 64_KiB,
                            .flags = vertex_pool_flags});
        const std::array<Inst, 6> attribute{{AldAttribute(0, 0x80), AddImm(1, 255, 0),
                                              AddImm(2, 255, 0), AddImm(3, 255, F32_ONE),
                                              AstPositionWord, Exit}};
        const std::array<Inst, 6> uniform{{MovCb(0, 3, 0), AddImm(1, 255, 0), AddImm(2, 255, 0),
                                           AddImm(3, 255, F32_ONE), AstPositionWord, Exit}};
        const std::array<Inst, 6> uniform_xy{{MovCb(0, 3, 0x00), MovCb(1, 3, 0x10),
                                              AddImm(2, 255, 0), AddImm(3, 255, F32_ONE),
                                              AstPositionWord, Exit}};
        context.CreateProgram(MakeVertexProgram(PROGRAM_ATTRIBUTE, attribute));
        context.CreateProgram(MakeVertexProgram(PROGRAM_UNIFORM, uniform));
        context.CreateProgram(MakeVertexProgram(PROGRAM_UNIFORM_XY, uniform_xy));
        const std::array<Inst, 5> raw_store{{MovC0(2, 0x10), MovC0(3, 0x14),
                                             AddImm(6, 255, F32_FIVE), Stg(2, 6), Exit}};
        context.CreateProgram(MakeProgram(PROGRAM_RAW_STORE, raw_store,
                                          {.push_words = 2, .storage = 1}));
        const std::array<Inst, 5> raw_atomic{{MovC0(2, 0x10), MovC0(3, 0x14),
                                              AddImm(6, 255, ATOMIC_ADD), AtomgAdd(7, 2, 6), Exit}};
        context.CreateProgram(MakeProgram(PROGRAM_RAW_ATOMIC, raw_atomic,
                                          {.push_words = 2, .storage = 1}));
        const std::array<Inst, 8> raw_atomic_storage{
            {MovC0(2, 0x10), MovC0(3, 0x14), AddImm(6, 255, ATOMIC_ADD),
             AtomgAdd(7, 2, 6), MovC0(8, 0x20), MovC0(9, 0x24), Stg(8, 7), Exit}};
        context.CreateProgram(MakeProgram(PROGRAM_STORAGE_RAW_ATOMIC, raw_atomic_storage,
                                          {.push_words = 2, .storage = 1}));
    }

    void SetVertex(u32 index, u32 bits) {
        std::memcpy(vertex + index * 4, &bits, sizeof(bits));
    }
    void CpuSetVertex(u64 offset, u32 bits) {
        memory.CpuWrite(VERTEX_POOL_VA + offset, &bits, sizeof(bits));
    }
    static void BindVertices(std::vector<u64>& list, u32 offset = 0, u32 stride = 4) {
        const u32 attribute = NVN_FORMAT_R32F | (offset << 8);
        Push(list, VC::Op::BindVertexAttribs, VC::BindVertexAttribsPayload{.first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&attribute), sizeof(attribute)});
        const VC::VertexStreamState stream{.stride = stride, .divisor = 0};
        Push(list, VC::Op::BindVertexStreams, VC::BindVertexStreamsPayload{.first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&stream), sizeof(stream)});
        BindVertexBuffer(list, 0);
    }
    static void BindVertexBuffer(std::vector<u64>& list, u64 offset) {
        const VC::BufferRange range{VERTEX_POOL_VA + offset, 4096};
        Push(list, VC::Op::BindVertexBuffers, VC::BindVertexBuffersPayload{.first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&range), sizeof(range)});
    }
    static void BindUniform(std::vector<u64>& list, u64 offset, u64 size) {
        const VC::BufferRange range{VERTEX_POOL_VA + offset, size};
        Push(list, VC::Op::BindUniformBuffers,
             VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&range), sizeof(range)});
    }
    u32 Draw(u64 program, u32 count, u32 draws, const std::function<void(std::vector<u64>&)>& binds,
             const std::function<void(std::vector<u64>&)>& before = {}) {
        ++seq;
        std::vector<u64> list;
        if (before) {
            before(list);
        }
        Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 0}, {});
        const VC::ViewportRect viewport{0.0f, 0.0f, 64.0f, 64.0f};
        Push(list, VC::Op::SetViewports, VC::SetViewportsPayload{.first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&viewport), sizeof(viewport)});
        Push(list, VC::Op::SetPointSize, VC::F32Payload{.value = 1.0f});
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = program, .stages = 1u << 0});
        binds(list);
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        for (u32 i = 0; i < draws; ++i) {
            Push(list, VC::Op::Draw,
                 VC::DrawPayload{.mode = 0, .first = 0, .count = count, .instance_count = 1});
        }
        const u64 report_offset = 0x2000 + 16 * seq;
        Push(list, VC::Op::ReportCounter,
             VC::ReportCounterPayload{.address = POOL_VA + report_offset,
                                      .counter_type = SAMPLES_PASSED});
        PushEnd(list);
        context.Submit(MakeSubmission(seq, std::move(list),
                                      {program, PROGRAM_RAW_STORE, PROGRAM, 1, 2}));
        REQUIRE(context.Wait(seq, 60s));
        return WordAt(report, report_offset);
    }
    u32 SubmitAndCount(std::vector<u64>& list,
                       std::initializer_list<u64> keep = {PROGRAM_UNIFORM_XY, PROGRAM_ATTRIBUTE,
                                                          PROGRAM_UNIFORM, 1, 2},
                       std::shared_ptr<VC::UniformSnapshot> snapshot = {}) {
        ++seq;
        const u64 report_offset = 0x2000 + 16 * seq;
        Push(list, VC::Op::ReportCounter,
             VC::ReportCounterPayload{.address = POOL_VA + report_offset,
                                      .counter_type = SAMPLES_PASSED});
        PushEnd(list);
        std::vector<u64> ids(keep);
        auto submission = MakeSubmission(seq, std::move(list), std::move(ids));
        submission.uniform_snapshot = std::move(snapshot);
        context.Submit(std::move(submission));
        REQUIRE(context.Wait(seq, 60s));
        return WordAt(report, report_offset);
    }
    static void PushTargetSetup(std::vector<u64>& list, u64 program, u64 ubo_offset, u64 ubo_size) {
        Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 0}, {});
        const VC::ViewportRect viewport{0.0f, 0.0f, 64.0f, 64.0f};
        Push(list, VC::Op::SetViewports, VC::SetViewportsPayload{.first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&viewport), sizeof(viewport)});
        Push(list, VC::Op::SetPointSize, VC::F32Payload{.value = 1.0f});
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = program, .stages = 1u << 0});
        BindUniform(list, ubo_offset, ubo_size);
    }
    static void PushInlineU32(std::vector<u64>& list, u64 address, u32 value) {
        std::array<u8, sizeof(u32)> bytes{};
        std::memcpy(bytes.data(), &value, sizeof(value));
        Push(list, VC::Op::UpdateUniformBuffer,
             VC::UpdateUniformBufferPayload{address, sizeof(u32)}, bytes);
    }
    void RawStore(u64 address) {
        ++seq;
        std::vector<u64> list;
        BindCompute(list, PROGRAM_RAW_STORE, POOL_VA + 0x3000, 4096);
        PushRawAddress(list, address);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        PushEnd(list);
        context.Submit(MakeSubmission(seq, std::move(list),
                                      {PROGRAM_RAW_STORE, 1, 2}));
        REQUIRE(context.Wait(seq, 60s));
    }
    void RawAtomicAdd(u64 address) {
        ++seq;
        std::vector<u64> list;
        BindCompute(list, PROGRAM_RAW_ATOMIC, POOL_VA + 0x3000, 4096);
        PushRawAddress(list, address);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        PushEnd(list);
        context.Submit(MakeSubmission(seq, std::move(list), {PROGRAM_RAW_ATOMIC, 1, 2}));
        REQUIRE(context.Wait(seq, 60s));
    }
    void RawAtomicAddStorage(u64 address) {
        ++seq;
        std::vector<u64> list;
        BindCompute(list, PROGRAM_STORAGE_RAW_ATOMIC, VERTEX_POOL_VA + 0x3000, 4096);
        PushRawAddress(list, address);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        PushEnd(list);
        context.Submit(MakeSubmission(seq, std::move(list), {PROGRAM_STORAGE_RAW_ATOMIC, 1, 2}));
        REQUIRE(context.Wait(seq, 60s));
    }
    bool WarmUp(u64 program, u32 count, u32 draws, u32 expected,
                const std::function<void(std::vector<u64>&)>& binds) {
        for (u32 attempt = 0; attempt < 4; ++attempt) {
            REQUIRE(Draw(program, count, draws, binds) == expected);
            if (context.Stats().vram_mirrors_read_only != 0) {
                return true;
            }
        }
        return false;
    }

    FakeMemory memory;
    u8* report{};
    u8* vertex{};
    Vulkan::Nvn::Context context;
    u64 seq{0};
};

}

TEST_CASE("NVN draw: pipeline reuse preserves changed vertex offsets", "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    VertexMirrorRig rig(*vulkan, false, false);
    for (u32 i = 0; i < 3; ++i) {
        rig.SetVertex(2 * i, F32_ONE_64TH);
        rig.SetVertex(2 * i + 1, i == 0 ? F32_ONE_64TH : F32_FIVE);
    }

    const auto draw_column = [&](u32 offset) {
        return rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, [&](std::vector<u64>& list) {
            VertexMirrorRig::BindVertices(list, offset, 8);
        });
    };
    REQUIRE(draw_column(0) == 3);
    REQUIRE(draw_column(4) == 1);
    REQUIRE(draw_column(0) == 3);
    REQUIRE(rig.context.Stats().ops_failed == 0);
}

TEST_CASE("NVN draw: a draw keeps the descriptors of the one before it only while they are current",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 PROGRAM_ATTRIBUTE_UNIFORM = 129;
    constexpr u64 NEAR_VERTICES = 0;
    constexpr u64 FAR_VERTICES = 0x1000;
    constexpr u64 NEAR_UNIFORM = 0x4000;
    constexpr u64 FAR_UNIFORM = 0x4100;
    const std::array<Inst, 6> program{{AldAttribute(0, 0x80), MovCb(1, 3, 0), AddImm(2, 255, 0),
                                       AddImm(3, 255, F32_ONE), AstPositionWord, Exit}};
    const bool mirrors = GENERATE(false, true);
    INFO("mirrors " << mirrors);
    VertexMirrorRig rig(*vulkan, mirrors, mirrors);
    rig.context.CreateProgram(MakeVertexProgram(PROGRAM_ATTRIBUTE_UNIFORM, program));
    for (u32 i = 0; i < 1024; ++i) {
        rig.SetVertex(i, F32_ONE_64TH);
        rig.SetVertex(static_cast<u32>(FAR_VERTICES / 4) + i, F32_FIVE);
    }
    rig.SetVertex(NEAR_UNIFORM / 4, F32_ONE_64TH);
    rig.SetVertex(FAR_UNIFORM / 4, F32_FIVE);
    for (u32 submission = 0; submission < 3; ++submission) {
        INFO("submission " << submission);
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_ATTRIBUTE_UNIFORM, NEAR_UNIFORM, 256);
        VertexMirrorRig::BindVertices(list);
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        u32 samples = 1;
        u32 expected = 0;
        const auto draw = [&](bool visible) {
            Push(list, VC::Op::Draw,
                 VC::DrawPayload{.mode = 0, .first = 0, .count = samples, .instance_count = 1});
            expected += visible ? samples : 0;
            samples *= 2;
        };
        draw(true);
        draw(true);
        VertexMirrorRig::BindVertexBuffer(list, FAR_VERTICES);
        draw(false);
        VertexMirrorRig::BindVertexBuffer(list, NEAR_VERTICES);
        draw(true);
        VertexMirrorRig::BindUniform(list, FAR_UNIFORM, 256);
        draw(false);
        VertexMirrorRig::BindUniform(list, NEAR_UNIFORM, 256);
        draw(true);
        VertexMirrorRig::PushInlineU32(list, VERTEX_POOL_VA + NEAR_UNIFORM, F32_FIVE);
        draw(false);
        draw(false);
        VertexMirrorRig::PushInlineU32(list, VERTEX_POOL_VA + NEAR_UNIFORM, F32_ONE_64TH);
        draw(true);
        draw(true);
        const u64 repeated = rig.context.Stats().repeated_descriptors;
        CHECK(rig.SubmitAndCount(list, {PROGRAM_ATTRIBUTE_UNIFORM, 1, 2}) == expected);
        if (submission != 0) {
            CHECK(rig.context.Stats().repeated_descriptors >= repeated + 3);
        }
    }
    CHECK(rig.context.Stats().ops_failed == 0);
    CHECK(rig.context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN draw: only a viewport swizzle that changes something is reported",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    VertexMirrorRig rig(*vulkan, false, false);
    const auto submit = [&](std::array<u8, 8> swizzles) {
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_UNIFORM, 0x4000, 256);
        Push(list, VC::Op::SetViewportSwizzles,
             VC::SetViewportSwizzlesPayload{.first = 0, .count = 2}, swizzles);
        rig.SubmitAndCount(list, {PROGRAM_UNIFORM, 1, 2});
        return rig.context.Stats().ops_unsupported;
    };
    CHECK(submit({0, 2, 4, 6, 0, 2, 4, 6}) == 0);
    CHECK(submit({0, 2, 4, 6, 0, 3, 4, 6}) == 0);
    CHECK(submit({0, 2, 4, 6, 1, 2, 4, 6}) == 1);
}

TEST_CASE("NVN draw: a viewport swizzle that negates Y mirrors the picture",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool({.serial = 1, .guest_address = POOL_VA, .size = 64_KiB,
                        .flags = POOL_CPU_CACHED});
    constexpr Inst position{{0xff007322, 0x00007000, 0x00000cff, 0x000fe200}};
    constexpr u32 HALF = 0x3f000000;
    const std::array<Inst, 6> point{{AddImm(0, 255, 0x3c800000), AddImm(1, 255, HALF),
                                     AddImm(2, 255, 0), AddImm(3, 255, 0x3f800000), position,
                                     Exit}};
    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, point));
    std::vector<u64> list;
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 0}, {});
    const VC::ViewportRect viewport{0.0f, 0.0f, 64.0f, 64.0f};
    Push(list, VC::Op::SetViewports, VC::SetViewportsPayload{.first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&viewport), sizeof(viewport)});
    Push(list, VC::Op::SetPointSize, VC::F32Payload{.value = 1.0f});
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
    constexpr std::array<std::array<u8, 4>, 3> swizzles{{{0, 2, 4, 6}, {0, 3, 4, 6}, {0, 2, 4, 6}}};
    u64 address = POOL_VA;
    for (const auto& swizzle : swizzles) {
        Push(list, VC::Op::SetViewportSwizzles,
             VC::SetViewportSwizzlesPayload{.first = 0, .count = 1}, swizzle);
        for (const s32 top : {0, 32}) {
            const VC::ScissorRect half{0, top, 64, 32};
            Push(list, VC::Op::SetScissors, VC::SetScissorsPayload{.first = 0, .count = 1},
                 {reinterpret_cast<const u8*>(&half), sizeof(half)});
            Push(list, VC::Op::ResetCounter,
                 VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
            Push(list, VC::Op::Draw,
                 VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
            Push(list, VC::Op::ReportCounter,
                 VC::ReportCounterPayload{.address = address, .counter_type = SAMPLES_PASSED});
            address += 16;
        }
    }
    PushEnd(list);
    context.Submit(MakeSubmission(1, std::move(list), {VERTEX_PROGRAM, 1}));
    REQUIRE(context.Wait(1, 60s));
    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
    const std::array<u32, 2> upright{WordAt(data, 0), WordAt(data, 16)};
    CHECK(upright[0] + upright[1] == 1);
    CHECK(WordAt(data, 32) == upright[1]);
    CHECK(WordAt(data, 48) == upright[0]);
    CHECK(WordAt(data, 64) == upright[0]);
    CHECK(WordAt(data, 80) == upright[1]);
}

TEST_CASE("NVN draw: an input the game does not supply reads zero and one", "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true, .nvn_pipeline_library = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 PROGRAM_MISSING = 127;
    constexpr u32 F32_HALF = 0x3f000000;
    constexpr u32 F32_THREE = 0x40400000;
    constexpr std::array<u32, 3> FOUR_WORDS{0x2e, 0x2f, 0x30};
    const std::array<Inst, 6> program{{AldAttribute(0, 0x80), AldAttribute(1, 0x90),
                                       AldAttribute(2, 0x98), AldAttribute(3, 0x9c),
                                       AstPositionWord, Exit}};
    for (const u32 format : FOUR_WORDS) {
        for (const bool supplied_first : {true, false}) {
            VertexMirrorRig rig(*vulkan, false, false);
            rig.context.CreateProgram(MakeVertexProgram(PROGRAM_MISSING, program));
            for (u32 vertex = 0; vertex < 2; ++vertex) {
                rig.SetVertex(vertex * 5, vertex == 0 ? F32_HALF : F32_THREE);
                rig.SetVertex(vertex * 5 + 4, F32_FIVE);
            }
            const auto draw = [&](bool supplied) {
                return rig.Draw(PROGRAM_MISSING, 2, 1, [&](std::vector<u64>& list) {
                    const std::array<u32, 2> attributes{NVN_FORMAT_R32F,
                                                        supplied ? format | (4u << 8) : 0u};
                    Push(list, VC::Op::BindVertexAttribs,
                         VC::BindVertexAttribsPayload{.first = 0, .count = 2},
                         {reinterpret_cast<const u8*>(attributes.data()), sizeof(attributes)});
                    const VC::VertexStreamState stream{.stride = 20, .divisor = 0};
                    Push(list, VC::Op::BindVertexStreams,
                         VC::BindVertexStreamsPayload{.first = 0, .count = 1},
                         {reinterpret_cast<const u8*>(&stream), sizeof(stream)});
                    VertexMirrorRig::BindVertexBuffer(list, 0);
                });
            };
            INFO("format " << format << " supplied first " << supplied_first);
            for (const bool supplied : {supplied_first, !supplied_first, supplied_first}) {
                CHECK(draw(supplied) == (supplied ? 2 : 1));
            }
            CHECK(rig.context.Stats().ops_failed == 0);
        }
    }
}

TEST_CASE("NVN draw: a vertex attribute read through a computed address", "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 PROGRAM_INDEXED = 128;
    constexpr Inst address{{0x01027920, 0x00008000, 0x00000000, 0x000e2200}};
    constexpr Inst load{{0x02007321, 0x000000ff, 0x00002000, 0x000e2800}};
    for (const u32 index : {0u, 1u}) {
        VertexMirrorRig rig(*vulkan, false, false);
        const std::array<Inst, 8> program{{AddImm(1, 255, index * 0x10), address, load,
                                           AddImm(1, 255, 0), AddImm(2, 255, 0),
                                           AddImm(3, 255, F32_ONE), AstPositionWord, Exit}};
        VC::ProgramDesc desc = MakeVertexProgram(PROGRAM_INDEXED, program);
        desc.code[0][24] = 0x11;
        rig.context.CreateProgram(std::move(desc));
        for (u32 vertex = 0; vertex < 3; ++vertex) {
            rig.SetVertex(vertex * 2, vertex == 0 ? F32_ONE_64TH : F32_FIVE);
            rig.SetVertex(vertex * 2 + 1, vertex == 2 ? F32_FIVE : F32_ONE_64TH);
        }
        const u32 visible = rig.Draw(PROGRAM_INDEXED, 3, 1, [&](std::vector<u64>& list) {
            const std::array<u32, 2> attributes{NVN_FORMAT_R32F, NVN_FORMAT_R32F | (4u << 8)};
            Push(list, VC::Op::BindVertexAttribs,
                 VC::BindVertexAttribsPayload{.first = 0, .count = 2},
                 {reinterpret_cast<const u8*>(attributes.data()), sizeof(attributes)});
            const VC::VertexStreamState stream{.stride = 8, .divisor = 0};
            Push(list, VC::Op::BindVertexStreams,
                 VC::BindVertexStreamsPayload{.first = 0, .count = 1},
                 {reinterpret_cast<const u8*>(&stream), sizeof(stream)});
            VertexMirrorRig::BindVertexBuffer(list, 0);
        });
        INFO("index " << index);
        CHECK(visible == index + 1);
        CHECK(rig.context.Stats().ops_failed == 0);
    }
}

TEST_CASE("NVN draw: back-face culling keeps the same triangles for both window origins",
          "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 PROGRAM_XY = 126;
    constexpr u32 F32_MINUS_ONE = 0xbf800000;
    VertexMirrorRig rig(*vulkan, false, false);
    const std::array<Inst, 6> attribute_xy{{AldAttribute(0, 0x80), AldAttribute(1, 0x90),
                                            AddImm(2, 255, 0), AddImm(3, 255, F32_ONE),
                                            AstPositionWord, Exit}};
    rig.context.CreateProgram(MakeVertexProgram(PROGRAM_XY, attribute_xy));
    const std::array<u32, 12> triangles{
        F32_MINUS_ONE, F32_MINUS_ONE, F32_ONE,       F32_MINUS_ONE, F32_MINUS_ONE, F32_ONE,
        F32_MINUS_ONE, F32_MINUS_ONE, F32_MINUS_ONE, F32_ONE,       F32_ONE,       F32_MINUS_ONE};
    for (u32 i = 0; i < triangles.size(); ++i) {
        rig.SetVertex(i, triangles[i]);
    }
    const auto samples = [&](u32 first, u32 cull_face) {
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_XY, 0x8000, 256);
        const std::array<u32, 2> attributes{NVN_FORMAT_R32F, NVN_FORMAT_R32F | (4u << 8)};
        Push(list, VC::Op::BindVertexAttribs, VC::BindVertexAttribsPayload{.first = 0, .count = 2},
             {reinterpret_cast<const u8*>(attributes.data()), sizeof(attributes)});
        const VC::VertexStreamState stream{.stride = 8, .divisor = 0};
        Push(list, VC::Op::BindVertexStreams, VC::BindVertexStreamsPayload{.first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&stream), sizeof(stream)});
        VertexMirrorRig::BindVertexBuffer(list, 0);
        const u32 polygon =
            VC::PolygonState::WithCullFace(VC::PolygonState::Defaults(), cull_face);
        Push(list, VC::Op::BindState,
             VC::BindStatePayload{.kind = static_cast<u32>(VC::StateKind::Polygon),
                                  .size = sizeof(polygon)},
             {reinterpret_cast<const u8*>(&polygon), sizeof(polygon)});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 4, .first = static_cast<s32>(first), .count = 3, .instance_count = 1});
        return rig.SubmitAndCount(list, {PROGRAM_XY, 1, 2});
    };
    for (const u32 window_origin : {1u, 0u, 1u}) {
        INFO("window origin " << window_origin);
        rig.context.SetDeviceModes(window_origin, 1);
        CHECK(samples(0, VC::STATE_FACE_NONE) > 0);
        CHECK(samples(3, VC::STATE_FACE_NONE) > 0);
        CHECK(samples(0, VC::STATE_FACE_BACK) > 0);
        CHECK(samples(3, VC::STATE_FACE_BACK) == 0);
        CHECK(samples(0, VC::STATE_FACE_FRONT) == 0);
        CHECK(samples(3, VC::STATE_FACE_FRONT) > 0);
    }
    REQUIRE(rig.context.Stats().ops_failed == 0);
    REQUIRE(rig.context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN vertex mirror: a vertex range comes from a read-only mirror that sees guest writes",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    for (const bool mirror : {false, true}) {
        INFO("vtx_mirror " << mirror);
        VertexMirrorRig rig(*vulkan, mirror, false);
        for (u32 i = 0; i < 3; ++i) {
            rig.SetVertex(i, F32_ONE_64TH);
        }
        const auto binds = [&](std::vector<u64>& list) { VertexMirrorRig::BindVertices(list); };
        Vulkan::Nvn::ContextStats stats;
        if (mirror) {
            if (!rig.WarmUp(PROGRAM_ATTRIBUTE, 3, 1, 3, binds)) {
                SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
            }
            stats = rig.context.Stats();
            CHECK(stats.vram_mirrors == 1);
            CHECK(stats.vram_mirrors_read_only == 1);
            CHECK(stats.vram_copy_in_bytes == 4096);
        } else {
            REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 3);
            stats = rig.context.Stats();
            CHECK(stats.vram_mirrors == 0);
        }
        REQUIRE(stats.ops_failed == 0);
        REQUIRE(stats.ops_unsupported == 0);
        const u64 ranges = stats.vram_vertex_ranges;

        const u64 disarmed = rig.memory.disarmed_pages;
        rig.CpuSetVertex(4, F32_FIVE);
        REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 2);
        stats = rig.context.Stats();
        if (mirror) {
            CHECK(stats.vram_copy_in_bytes == 2 * 4096);
            CHECK(stats.vram_vertex_ranges == ranges + 1);
        }
        REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 2);
        stats = rig.context.Stats();
        if (mirror) {
            CHECK(stats.vram_copy_in_bytes == 2 * 4096);
            CHECK(stats.vram_vertex_ranges == ranges + 2);
        }
        rig.CpuSetVertex(4, F32_ONE_64TH);
        REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 3);
        if (mirror) {
            CHECK(rig.memory.disarmed_pages == disarmed + 2);
            CHECK(rig.context.Stats().vram_copy_in_bytes == 3 * 4096);
        }
        REQUIRE(rig.context.Stats().ops_failed == 0);
    }
}

TEST_CASE("NVN vertex mirror: a write after staging keeps the draw on imported memory",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    VertexMirrorRig rig(*vulkan, true, false, Vulkan::Nvn::VTXCOV_INPASS);
    constexpr u64 other_page = 0x2000;
    for (u32 i = 0; i < 3; ++i) {
        rig.SetVertex(i, F32_ONE_64TH);
        rig.SetVertex(other_page / 4 + i, F32_ONE_64TH);
    }
    const auto bind_vertices = [](std::vector<u64>& list) { VertexMirrorRig::BindVertices(list); };
    if (!rig.WarmUp(PROGRAM_ATTRIBUTE, 3, 1, 3, bind_vertices)) {
        SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
    }
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, [](std::vector<u64>& list) {
        VertexMirrorRig::BindVertices(list);
        VertexMirrorRig::BindVertexBuffer(list, other_page);
    }) == 3);
    const auto before = rig.context.Stats();

    rig.CpuSetVertex(other_page + 4, F32_FIVE);
    rig.memory.after_disarm_written = [&rig] { rig.CpuSetVertex(4, F32_FIVE); };
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, bind_vertices) == 2);
    const auto after = rig.context.Stats();
    const size_t stale = static_cast<size_t>(Vulkan::Nvn::VtxCov::MirrorStale);
    CHECK_FALSE(rig.memory.after_disarm_written);
    CHECK(after.vtxcov_binds[stale] == before.vtxcov_binds[stale] + 1);
    CHECK(after.vram_copy_in_bytes == before.vram_copy_in_bytes);

    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, bind_vertices) == 2);
    CHECK(rig.context.Stats().vram_copy_in_bytes == before.vram_copy_in_bytes + 4096);
    CHECK(rig.context.Stats().ops_failed == 0);
}

TEST_CASE("NVN vertex mirror: draws that read the mirror directly see every kind of write",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    VertexMirrorRig rig(*vulkan, true, false, 0, std::nullopt, static_cast<u32>(POOL_CPU_CACHED),
                        true, false);
    for (u32 i = 0; i < 3; ++i) {
        rig.SetVertex(i, F32_ONE_64TH);
    }
    const auto binds = [](std::vector<u64>& list) { VertexMirrorRig::BindVertices(list); };
    if (!rig.WarmUp(PROGRAM_ATTRIBUTE, 3, 1, 3, binds)) {
        SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
    }
    const u64 ranges = rig.context.Stats().vram_vertex_ranges;
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 4, binds) == 12);
    CHECK(rig.context.Stats().vram_vertex_ranges > ranges);

    rig.CpuSetVertex(4, F32_FIVE);
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 2);
    rig.CpuSetVertex(4, F32_ONE_64TH);
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 3);

    const auto draw_clear_draw = [&](u32 first, u32 second) {
        REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, [&](std::vector<u64>& list) {
            VertexMirrorRig::BindVertices(list);
            Push(list, VC::Op::Draw,
                 VC::DrawPayload{.mode = 0, .first = 0, .count = 3, .instance_count = 1});
            Push(list, VC::Op::ClearBuffer,
                 VC::ClearBufferPayload{.address = VERTEX_POOL_VA + 4, .size = 4, .value = first});
            Push(list, VC::Op::Draw,
                 VC::DrawPayload{.mode = 0, .first = 0, .count = 3, .instance_count = 1});
            Push(list, VC::Op::ClearBuffer,
                 VC::ClearBufferPayload{.address = VERTEX_POOL_VA + 4, .size = 4, .value = second});
        }) == (second == F32_FIVE ? 2 : 3));
        CHECK(WordAt(rig.vertex, 4) == second);
    };
    draw_clear_draw(F32_ONE_64TH, F32_FIVE);
    draw_clear_draw(F32_FIVE, F32_ONE_64TH);

    if (vulkan->device->IsBufferDeviceAddressSupported() &&
        vulkan->device->IsShaderInt64Supported() &&
        vulkan->device->IsDescriptorAliasingSupported()) {
        rig.RawStore(VERTEX_POOL_VA + 4);
        REQUIRE(WordAt(rig.vertex, 4) == F32_FIVE);
        REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 2);
    }
    CHECK(rig.context.Stats().ops_failed == 0);
}

TEST_CASE("NVN split vertex mirror: vertices of a pool in several host runs come from its buffer",
          "[nvn][compute][mirror][split-vertex]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    namespace D = Common::DiagRequest;
    struct SwitchGuard {
        bool initial = D::TrySwitchEnabled("TRY_RO_MIRROR_EXACT");
        ~SwitchGuard() {
            static_cast<void>(D::SetTrySwitch("TRY_RO_MIRROR_EXACT", initial));
        }
    } guard;
    const bool lazy_raw = GENERATE(false, true);
    const bool written_through = GENERATE(true, false);
    INFO("lazy raw stores " << lazy_raw << ", written through " << written_through);
    REQUIRE(D::SetTrySwitch("TRY_RO_MIRROR_EXACT", written_through));
    constexpr u64 EDGE = VERTEX_POOL_VA + 64_KiB - 256;
    VertexMirrorRig rig(*vulkan, true, false, 0, std::nullopt, static_cast<u32>(POOL_CPU_CACHED),
                        false, true, true);
    if (lazy_raw) {
        rig.context.SetTitleId(Settings::MarioKartWorldProgramId);
    }
    rig.context.CreateProgram(
        MakeProgram(PROGRAM, FillProgramBase(0x20, 0), {.uniform = 1, .storage = 1}));
    const auto stats = [&] { return rig.context.Stats(); };
    const auto set_all = [&](u32 bits) {
        for (u32 i = 0; i < 3; ++i) {
            rig.CpuSetVertex(i * 4, bits);
        }
    };
    const auto binds = [](std::vector<u64>& list) { VertexMirrorRig::BindVertices(list); };
    const auto clear = [](std::vector<u64>& list, u32 bits) {
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = VERTEX_POOL_VA, .size = 12, .value = bits});
    };
    const auto draw = [](std::vector<u64>& list) {
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 3, .instance_count = 1});
    };
    for (u32 i = 0; i < 3; ++i) {
        rig.SetVertex(i, F32_ONE_64TH);
    }
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 3);
    if (stats().pools_split_imported == 0) {
        SKIP("device could not import split runs");
    }
    CHECK(stats().vram_vertex_ranges == 0);
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds, [&](std::vector<u64>& list) {
        Dispatch(list, PROGRAM, EDGE, 4096, 66);
    }) == 3);

    u64 ranges = 0;
    const auto settle = [&](u32 expected) {
        for (u32 i = 0; i < 4; ++i) {
            INFO("draw " << i);
            ranges = stats().vram_vertex_ranges;
            REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == expected);
        }
        REQUIRE(stats().vram_vertex_ranges > ranges);
    };
    settle(3);

    SECTION("CPU writes") {
        set_all(F32_FIVE);
        settle(0);
        set_all(F32_ONE_64TH);
        settle(3);
    }
    SECTION("a page rewritten while the draw before it has not completed") {
        for (u32 round = 0; round < 8; ++round) {
            INFO("round " << round);
            std::atomic<bool> entered{false};
            std::atomic<bool> release{false};
            const u64 first = rig.seq + 1;
            rig.context.SetCompletionCallback([&, first](u64 done) {
                if (done == first) {
                    entered.store(true);
                    while (!release.load()) {
                        std::this_thread::sleep_for(1ms);
                    }
                }
            });
            const auto submit = [&] {
                ++rig.seq;
                std::vector<u64> list;
                VertexMirrorRig::PushTargetSetup(list, PROGRAM_ATTRIBUTE, 0x4000, 256);
                VertexMirrorRig::BindVertices(list);
                Push(list, VC::Op::ResetCounter,
                     VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
                draw(list);
                Push(list, VC::Op::ReportCounter,
                     VC::ReportCounterPayload{.address = POOL_VA + 0x2000 + 16 * rig.seq,
                                              .counter_type = SAMPLES_PASSED});
                PushEnd(list);
                rig.context.Submit(
                    MakeSubmission(rig.seq, std::move(list), {PROGRAM_ATTRIBUTE, 1, 2}));
            };
            submit();
            const auto deadline = std::chrono::steady_clock::now() + 20s;
            while (!entered.load() && std::chrono::steady_clock::now() < deadline) {
                std::this_thread::sleep_for(1ms);
            }
            const bool held = entered.load();
            set_all(F32_FIVE);
            submit();
            submit();
            release.store(true);
            const bool finished = rig.context.Wait(rig.seq, 60s);
            rig.context.SetCompletionCallback({});
            REQUIRE(held);
            REQUIRE(finished);
            CHECK(WordAt(rig.report, 0x2000 + 16 * first) == 3);
            CHECK(WordAt(rig.report, 0x2000 + 16 * (first + 1)) == 0);
            CHECK(WordAt(rig.report, 0x2000 + 16 * (first + 2)) == 0);
            set_all(F32_ONE_64TH);
            settle(3);
        }
    }
    SECTION("GPU writes between draws and submissions that are in flight together") {
        const u64 first = rig.seq + 1;
        for (u32 i = 0; i < 24; ++i) {
            ++rig.seq;
            std::vector<u64> list;
            VertexMirrorRig::PushTargetSetup(list, PROGRAM_ATTRIBUTE, 0x4000, 256);
            VertexMirrorRig::BindVertices(list);
            Push(list, VC::Op::ResetCounter,
                 VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
            draw(list);
            draw(list);
            Push(list, VC::Op::ReportCounter,
                 VC::ReportCounterPayload{.address = POOL_VA + 0x2000 + 16 * rig.seq,
                                          .counter_type = SAMPLES_PASSED});
            if (i % 3 == 2) {
                clear(list, (i / 3) % 2 == 0 ? F32_FIVE : F32_ONE_64TH);
            }
            PushEnd(list);
            rig.context.Submit(MakeSubmission(rig.seq, std::move(list), {PROGRAM_ATTRIBUTE, 1, 2}));
        }
        REQUIRE(rig.context.Wait(rig.seq, 60s));
        for (u32 i = 0; i < 24; ++i) {
            INFO("submission " << i);
            CHECK(WordAt(rig.report, 0x2000 + 16 * (first + i)) == ((i / 3) % 2 == 0 ? 6u : 0u));
        }
    }
    SECTION("compute writes") {
        set_all(F32_FIVE);
        settle(0);
        REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds, [](std::vector<u64>& list) {
            Dispatch(list, PROGRAM, VERTEX_POOL_VA, 4096, 3);
        }) == 3);
        settle(3);
        set_all(F32_FIVE);
        settle(0);
    }
    SECTION("a CPU write that brings back the bytes from before a GPU write") {
        rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds,
                 [&](std::vector<u64>& list) { clear(list, F32_FIVE); });
        settle(0);
        set_all(F32_ONE_64TH);
        settle(3);
    }
    SECTION("raw global stores") {
        if (!vulkan->device->IsBufferDeviceAddressSupported() ||
            !vulkan->device->IsShaderInt64Supported() ||
            !vulkan->device->IsDescriptorAliasingSupported()) {
            SKIP("raw-global memory is unsupported on this Vulkan device");
        }
        rig.RawStore(VERTEX_POOL_VA + 4);
        settle(2);
        rig.CpuSetVertex(4, F32_ONE_64TH);
        settle(3);
    }
    CHECK(stats().ops_failed == 0);
    CHECK(stats().ops_unsupported == 0);
}

TEST_CASE("NVN vertex mirror: a raw global store makes the read-only mirror stale",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsBufferDeviceAddressSupported() ||
        !vulkan->device->IsShaderInt64Supported() ||
        !vulkan->device->IsDescriptorAliasingSupported()) {
        SKIP("raw-global memory is unsupported on this Vulkan device");
    }
    namespace D = Common::DiagRequest;
    struct SwitchGuard {
        bool initial = D::TrySwitchEnabled("TRY_RO_MIRROR_EXACT");
        SwitchGuard() {
            REQUIRE(D::SetTrySwitch("TRY_RO_MIRROR_EXACT", false));
        }
        ~SwitchGuard() {
            static_cast<void>(D::SetTrySwitch("TRY_RO_MIRROR_EXACT", initial));
        }
    } guard;
    VertexMirrorRig rig(*vulkan, true, false);
    for (u32 i = 0; i < 3; ++i) {
        rig.SetVertex(i, F32_ONE_64TH);
    }
    const auto binds = [&](std::vector<u64>& list) { VertexMirrorRig::BindVertices(list); };
    if (!rig.WarmUp(PROGRAM_ATTRIBUTE, 3, 1, 3, binds)) {
        SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
    }
    const u64 copied = rig.context.Stats().vram_copy_in_bytes;

    rig.RawStore(VERTEX_POOL_VA + 4);
    REQUIRE(WordAt(rig.vertex, 4) == F32_FIVE);
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 2);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    CHECK(stats.vram_invalidate_read_only >= 1);
    CHECK(stats.vram_copy_in_bytes == copied + 4096);
    CHECK(stats.ops_failed == 0);
}

TEST_CASE("NVN vertex mirror: a written-through raw store keeps the read-only mirror current "
          "(TRY_RO_MIRROR_EXACT)",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsBufferDeviceAddressSupported() ||
        !vulkan->device->IsShaderInt64Supported() ||
        !vulkan->device->IsDescriptorAliasingSupported()) {
        SKIP("raw-global memory is unsupported on this Vulkan device");
    }
    namespace D = Common::DiagRequest;
    struct SwitchGuard {
        bool initial = D::TrySwitchEnabled("TRY_RO_MIRROR_EXACT");
        SwitchGuard() {
            REQUIRE(D::SetTrySwitch("TRY_RO_MIRROR_EXACT", true));
        }
        ~SwitchGuard() {
            static_cast<void>(D::SetTrySwitch("TRY_RO_MIRROR_EXACT", initial));
        }
    } guard;
    VertexMirrorRig rig(*vulkan, true, false);
    for (u32 i = 0; i < 3; ++i) {
        rig.SetVertex(i, F32_ONE_64TH);
    }
    const auto binds = [&](std::vector<u64>& list) { VertexMirrorRig::BindVertices(list); };
    if (!rig.WarmUp(PROGRAM_ATTRIBUTE, 3, 1, 3, binds)) {
        SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
    }
    const u64 copied = rig.context.Stats().vram_copy_in_bytes;

    rig.RawStore(VERTEX_POOL_VA + 4);
    REQUIRE(WordAt(rig.vertex, 4) == F32_FIVE);
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 2);
    Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    CHECK(stats.vram_ro_written_through == 1);
    CHECK(stats.vram_raw_alias_rebuilds >= 1);
    CHECK(stats.vram_invalidate_read_only == 0);
    CHECK(stats.vram_copy_in_bytes == copied);
    CHECK(stats.vram_vertex_ranges >= 2);

    rig.RawStore(POOL_VA + 0x100);
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 2);
    CHECK(rig.context.Stats().vram_copy_in_bytes == copied);

    rig.CpuSetVertex(8, F32_FIVE);
    rig.RawStore(VERTEX_POOL_VA + 0);
    REQUIRE(WordAt(rig.vertex, 0) == F32_FIVE);
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 0);
    stats = rig.context.Stats();
    CHECK(stats.vram_copy_in_bytes == copied + 4096);
    CHECK(stats.vram_invalidate_read_only == 0);
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
}

TEST_CASE("NVN vertex mirror: a raw atomic is written through to the read-only mirror too "
          "(TRY_RO_MIRROR_EXACT)",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsBufferDeviceAddressSupported() ||
        !vulkan->device->IsShaderInt64Supported() ||
        !vulkan->device->IsDescriptorAliasingSupported()) {
        SKIP("raw-global memory is unsupported on this Vulkan device");
    }
    namespace D = Common::DiagRequest;
    struct SwitchGuard {
        bool initial = D::TrySwitchEnabled("TRY_RO_MIRROR_EXACT");
        SwitchGuard() {
            REQUIRE(D::SetTrySwitch("TRY_RO_MIRROR_EXACT", true));
        }
        ~SwitchGuard() {
            static_cast<void>(D::SetTrySwitch("TRY_RO_MIRROR_EXACT", initial));
        }
    } guard;
    VertexMirrorRig rig(*vulkan, true, false);
    for (u32 i = 0; i < 3; ++i) {
        rig.SetVertex(i, F32_ONE_64TH);
    }
    const auto binds = [&](std::vector<u64>& list) { VertexMirrorRig::BindVertices(list); };
    if (!rig.WarmUp(PROGRAM_ATTRIBUTE, 3, 1, 3, binds)) {
        SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
    }
    const u64 copied = rig.context.Stats().vram_copy_in_bytes;

    rig.RawAtomicAdd(VERTEX_POOL_VA + 4);
    REQUIRE(WordAt(rig.vertex, 4) == F32_FIVE);
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 2);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    CHECK(stats.vram_ro_written_through == 1);
    CHECK(stats.vram_invalidate_read_only == 0);
    CHECK(stats.vram_copy_in_bytes == copied);
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
}

TEST_CASE("NVN storage mirror: a raw atomic writes through to imported guest memory",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    if (!vulkan->device->IsBufferDeviceAddressSupported() ||
        !vulkan->device->IsShaderInt64Supported() ||
        !vulkan->device->IsDescriptorAliasingSupported()) {
        SKIP("raw-global memory is unsupported on this Vulkan device");
    }
    namespace D = Common::DiagRequest;
    const bool initial = D::TrySwitchEnabled("TRY_STORAGE_RAW_WRITE_THROUGH");
    struct SwitchReset {
        bool initial;
        ~SwitchReset() {
            static_cast<void>(
                Common::DiagRequest::SetTrySwitch("TRY_STORAGE_RAW_WRITE_THROUGH", initial));
        }
    } reset{initial};
    REQUIRE(D::SetTrySwitch("TRY_STORAGE_RAW_WRITE_THROUGH", true));
    VertexMirrorRig rig(*vulkan, true, false);
    for (u32 i = 0; i < 3; ++i) {
        rig.SetVertex(i, F32_ONE_64TH);
    }
    const auto binds = [&](std::vector<u64>& list) { VertexMirrorRig::BindVertices(list); };
    if (!rig.WarmUp(PROGRAM_ATTRIBUTE, 3, 1, 3, binds)) {
        SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
    }

    rig.RawAtomicAddStorage(VERTEX_POOL_VA + 4);
    REQUIRE(WordAt(rig.vertex, 4) == F32_FIVE);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    CHECK(stats.shadow_bytes_in == 4096);
    CHECK(stats.vram_write_bytes == 4096);
    CHECK(stats.vram_raw_alias_rebuilds >= 1);
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
    CHECK(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 2);
}

TEST_CASE("NVN vertex mirror: a written storage range promotes the mirror and both writers keep "
          "their bytes",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    VertexMirrorRig rig(*vulkan, true, false);
    rig.context.CreateProgram(MakeProgram(PROGRAM, FillProgramBase(0x20, 100), {.uniform = 1, .storage = 1}));
    for (u32 i = 0; i < 3; ++i) {
        rig.SetVertex(i, F32_ONE_64TH);
    }
    const auto binds = [&](std::vector<u64>& list) { VertexMirrorRig::BindVertices(list); };
    if (!rig.WarmUp(PROGRAM_ATTRIBUTE, 3, 1, 3, binds)) {
        SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
    }

    rig.CpuSetVertex(4, F32_FIVE);
    const auto fill = [&](std::vector<u64>& list) {
        Dispatch(list, PROGRAM, VERTEX_POOL_VA + 0x800, 256, 6);
    };
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds, fill) == 2);
    for (u32 i = 0; i < 6; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(rig.vertex, 0x800 + i * 4) == 100 + i);
    }
    REQUIRE(WordAt(rig.vertex, 4) == F32_FIVE);
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    CHECK(stats.vram_mirrors_promoted == 1);
    CHECK(stats.ops_failed == 0);
    rig.CpuSetVertex(4, F32_ONE_64TH);
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 3);
    REQUIRE(WordAt(rig.vertex, 0x800 + 5 * 4) == 105);
}


namespace {

using Vulkan::Nvn::VtxCov;

u64 CovBinds(const Vulkan::Nvn::ContextStats& stats, VtxCov reason) {
    return stats.vtxcov_binds[static_cast<size_t>(reason)];
}

u32 DrawInPass(VertexMirrorRig& rig) {
    ++rig.seq;
    std::vector<u64> list;
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 0}, {});
    const VC::ViewportRect viewport{0.0f, 0.0f, 64.0f, 64.0f};
    Push(list, VC::Op::SetViewports, VC::SetViewportsPayload{.first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&viewport), sizeof(viewport)});
    Push(list, VC::Op::SetPointSize, VC::F32Payload{.value = 1.0f});
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = PROGRAM_ATTRIBUTE, .stages = 1u << 0});
    VertexMirrorRig::BindVertices(list);
    VertexMirrorRig::BindVertexBuffer(list, 0x2000);
    Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
    Push(list, VC::Op::Draw, VC::DrawPayload{.mode = 0, .first = 0, .count = 3, .instance_count = 1});
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 0}, {});
    Push(list, VC::Op::Barrier, VC::BarrierPayload{.bits = 0x2});
    VertexMirrorRig::BindVertexBuffer(list, 0);
    Push(list, VC::Op::Draw, VC::DrawPayload{.mode = 0, .first = 0, .count = 3, .instance_count = 1});
    const u64 report_offset = 0x2000 + 16 * rig.seq;
    Push(list, VC::Op::ReportCounter,
         VC::ReportCounterPayload{.address = POOL_VA + report_offset, .counter_type = SAMPLES_PASSED});
    PushEnd(list);
    rig.context.Submit(MakeSubmission(rig.seq, std::move(list), {PROGRAM_ATTRIBUTE, 1, 2}));
    REQUIRE(rig.context.Wait(rig.seq, 60s));
    return WordAt(rig.report, report_offset);
}

}

TEST_CASE("NVN vertex coverage: a stream bound inside an open pass is counted, and served from the "
          "mirror from the next pass on with TRY_VTXCOV_INPASS",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const VtxCov unscanned = Vulkan::Nvn::Debug::Get().try_stage_span ? VtxCov::NotScanned
                                                                    : VtxCov::NotScannedTargets;
    {
        VertexMirrorRig rig(*vulkan, false, false);
        for (u32 i = 0; i < 3; ++i) {
            rig.SetVertex(i, F32_ONE_64TH);
            rig.SetVertex(0x2000 / 4 + i, F32_FIVE);
        }
        REQUIRE(DrawInPass(rig) == 3);
        REQUIRE(DrawInPass(rig) == 3);
        const Vulkan::Nvn::ContextStats before = rig.context.Stats();
        REQUIRE(DrawInPass(rig) == 3);
        const Vulkan::Nvn::ContextStats after = rig.context.Stats();
        const auto delta = [&](VtxCov reason) {
            return CovBinds(after, reason) - CovBinds(before, reason);
        };
        if (after.pools_imported == 0) {
            CHECK(delta(VtxCov::Device) == 2);
        } else {
            CHECK(delta(VtxCov::FewDraws) == 1);
            CHECK(delta(unscanned) == 1);
        }
        CHECK(delta(VtxCov::MirrorBind) == 0);
        CHECK(after.ops_failed == 0);
    }
    for (const bool inpass : {false, true}) {
        INFO("inpass " << inpass);
        VertexMirrorRig rig(*vulkan, true, false, inpass ? Vulkan::Nvn::VTXCOV_INPASS : 0u);
        for (u32 i = 0; i < 3; ++i) {
            rig.SetVertex(i, F32_ONE_64TH);
            rig.SetVertex(0x2000 / 4 + i, F32_FIVE);
        }
        bool mirrored = false;
        for (u32 attempt = 0; attempt < 4 && !mirrored; ++attempt) {
            REQUIRE(DrawInPass(rig) == 3);
            mirrored = rig.context.Stats().vram_mirrors_read_only != 0;
        }
        if (!mirrored) {
            SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
        }
        REQUIRE(DrawInPass(rig) == 3);
        Vulkan::Nvn::ContextStats before = rig.context.Stats();
        REQUIRE(DrawInPass(rig) == 3);
        Vulkan::Nvn::ContextStats after = rig.context.Stats();
        const auto delta = [&](VtxCov reason) {
            return CovBinds(after, reason) - CovBinds(before, reason);
        };
        CHECK(delta(VtxCov::Mirror) == 1);
        CHECK(delta(unscanned) == (inpass ? 0u : 1u));
        CHECK(delta(VtxCov::MirrorBind) == (inpass ? 1u : 0u));
        CHECK(after.ops_failed == 0);

        rig.CpuSetVertex(4, F32_FIVE);
        before = rig.context.Stats();
        REQUIRE(DrawInPass(rig) == 2);
        after = rig.context.Stats();
        CHECK(delta(VtxCov::MirrorBind) == (inpass ? 1u : 0u));
        rig.CpuSetVertex(4, F32_ONE_64TH);
        REQUIRE(DrawInPass(rig) == 3);
        REQUIRE(rig.context.Stats().ops_failed == 0);
    }
}

TEST_CASE("NVN vertex coverage: TRY_VTXCOV_BIGPOOL mirrors a pool over the storage size limit "
          "read-only and never promotes it",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const auto binds = [&](std::vector<u64>& list) { VertexMirrorRig::BindVertices(list); };
    {
        VertexMirrorRig rig(*vulkan, true, false, 0, 32_KiB);
        for (u32 i = 0; i < 3; ++i) {
            rig.SetVertex(i, F32_ONE_64TH);
        }
        for (u32 i = 0; i < 4; ++i) {
            REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 3);
        }
        const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
        CHECK(stats.vram_mirrors_read_only == 0);
        CHECK(CovBinds(stats, VtxCov::Mirror) == 0);
    }
    VertexMirrorRig rig(*vulkan, true, false, Vulkan::Nvn::VTXCOV_BIGPOOL, 32_KiB);
    rig.context.CreateProgram(
        MakeProgram(PROGRAM, FillProgramBase(0x20, 100), {.uniform = 1, .storage = 1}));
    for (u32 i = 0; i < 3; ++i) {
        rig.SetVertex(i, F32_ONE_64TH);
    }
    if (!rig.WarmUp(PROGRAM_ATTRIBUTE, 3, 1, 3, binds)) {
        SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
    }
    CHECK(CovBinds(rig.context.Stats(), VtxCov::Mirror) >= 1);
    rig.CpuSetVertex(4, F32_FIVE);
    const auto fill = [&](std::vector<u64>& list) {
        Dispatch(list, PROGRAM, VERTEX_POOL_VA + 0x800, 256, 6);
    };
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds, fill) == 2);
    for (u32 i = 0; i < 6; ++i) {
        INFO("word " << i);
        REQUIRE(WordAt(rig.vertex, 0x800 + i * 4) == 100 + i);
    }
    const char* const storage_vram_env = std::getenv("EDEN_NX2_TRY_STORAGE_VRAM");
    const bool storage_vram = vulkan->device->IsBufferDeviceAddressSupported() &&
                              vulkan->device->IsShaderInt64Supported() &&
                              vulkan->device->IsDescriptorAliasingSupported() &&
                              (storage_vram_env == nullptr || std::string_view{storage_vram_env} != "0");
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    if (storage_vram) {
        CHECK(stats.vram_mirrors_promoted == 0);
        CHECK(stats.vram_mirrors == 1);
    }
    CHECK(stats.ops_failed == 0);
    rig.CpuSetVertex(4, F32_ONE_64TH);
    REQUIRE(rig.Draw(PROGRAM_ATTRIBUTE, 3, 1, binds) == 3);
    REQUIRE(rig.context.Stats().ops_failed == 0);
}

TEST_CASE("NVN storage VRAM: indirect arguments in a copy shadow are not read from the pool's "
          "read-only mirror",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    VertexMirrorRig rig(*vulkan, true, false, Vulkan::Nvn::VTXCOV_BIGPOOL, 32_KiB);
    rig.context.CreateProgram(
        MakeProgram(PROGRAM, FillProgramBase(0x20, 100), {.uniform = 1, .storage = 1}));
    rig.context.CreateProgram(
        MakeProgram(PROGRAM_ARGS, FillProgramBase(0x20, 1), {.uniform = 1, .storage = 1}));
    for (u32 i = 0; i < 3; ++i) {
        rig.SetVertex(i, F32_ONE_64TH);
    }
    if (!rig.WarmUp(PROGRAM_ATTRIBUTE, 3, 1, 3,
                    [](std::vector<u64>& list) { VertexMirrorRig::BindVertices(list); })) {
        SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
    }
    constexpr u64 ARGS = 0x1000;
    constexpr u64 TARGET = 0x2000;
    std::vector<u64> list;
    Dispatch(list, PROGRAM_ARGS, VERTEX_POOL_VA + ARGS, 4096, 3);
    BindCompute(list, PROGRAM, VERTEX_POOL_VA + TARGET, 4096);
    Push(list, VC::Op::Dispatch, VC::DispatchPayload{.indirect = VERTEX_POOL_VA + ARGS});
    PushEnd(list);
    ++rig.seq;
    rig.context.Submit(MakeSubmission(rig.seq, std::move(list), {PROGRAM, PROGRAM_ARGS, 1, 2}));
    REQUIRE(rig.context.Wait(rig.seq, 60s));
    for (u32 i = 0; i < 3; ++i) {
        INFO("argument " << i);
        REQUIRE(WordAt(rig.vertex, ARGS + i * 4) == 1 + i);
    }
    REQUIRE(WordAt(rig.vertex, TARGET) == 100);
    REQUIRE(WordAt(rig.vertex, TARGET + 4) == 0);
    REQUIRE(rig.context.Stats().ops_failed == 0);
}

TEST_CASE("NVN draws advance through one snapshot and observe subsequent inline writes",
          "[nvn][uniform-snapshot][draw]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    VertexMirrorRig rig{*vulkan, false, false};
    constexpr u64 begin = 0x5000;
    const auto draw = [](auto& list) {
        Push(list, VC::Op::Draw, VC::DrawPayload{.mode = 0, .count = 1, .instance_count = 1});
    };
    rig.SetVertex(begin / 4, F32_FIVE);
    rig.SetVertex((begin + 256) / 4, F32_FIVE);
    for (const bool update : {false, true}) {
        auto snapshot = std::make_shared<VC::UniformSnapshot>();
        snapshot->ranges.push_back({VERTEX_POOL_VA + begin, VERTEX_POOL_VA + begin + 512, 0});
        snapshot->bytes.resize(512);
        const u32 visible = F32_ONE_64TH;
        std::memcpy(snapshot->bytes.data(), &visible, sizeof(visible));
        std::memcpy(snapshot->bytes.data() + 256, &visible, sizeof(visible));
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_UNIFORM, begin, 256);
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        draw(list);
        VertexMirrorRig::BindUniform(list, begin + 256, 256);
        draw(list);
        if (update) {
            VertexMirrorRig::PushInlineU32(list, VERTEX_POOL_VA + begin + 256, F32_FIVE);
        }
        draw(list);
        CHECK(rig.SubmitAndCount(list, {PROGRAM_UNIFORM, 1, 2}, std::move(snapshot)) ==
              (update ? 2 : 3));
    }
    CHECK(rig.context.Stats().ops_failed == 0);
    CHECK(rig.context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN uniform mirror: the first copy is the pages the bindings use, not the pool",
          "[nvn][compute][mirror]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    VertexMirrorRig rig(*vulkan, false, true);
    constexpr u64 UNIFORM = 0x5000;
    const u32 on_screen = F32_ONE_64TH;
    std::memcpy(rig.vertex + UNIFORM, &on_screen, sizeof(on_screen));
    const auto binds = [&](std::vector<u64>& list) {
        VertexMirrorRig::BindUniform(list, UNIFORM, 256);
    };
    if (!rig.WarmUp(PROGRAM_UNIFORM, 1, 2, 2, binds)) {
        SKIP("pool mirrors are unavailable on this device (no host import / write tracking)");
    }
    const Vulkan::Nvn::ContextStats stats = rig.context.Stats();
    REQUIRE(stats.ops_failed == 0);
    CHECK(stats.vram_mirrors == 1);
    CHECK(stats.vram_copy_in_bytes == 4096);

    const u32 elsewhere = 0x12345678;
    rig.memory.CpuWrite(VERTEX_POOL_VA + 0x9000, &elsewhere, sizeof(elsewhere));
    REQUIRE(rig.Draw(PROGRAM_UNIFORM, 1, 2, binds) == 2);
    CHECK(rig.context.Stats().vram_copy_in_bytes == 4096);

    rig.CpuSetVertex(UNIFORM, F32_FIVE);
    REQUIRE(rig.Draw(PROGRAM_UNIFORM, 1, 2, binds) == 0);
    CHECK(rig.context.Stats().vram_copy_in_bytes == 2 * 4096);
    rig.CpuSetVertex(UNIFORM, F32_ONE_64TH);
    REQUIRE(rig.Draw(PROGRAM_UNIFORM, 1, 2, binds) == 2);
    CHECK(rig.context.Stats().vram_copy_in_bytes == 3 * 4096);
    CHECK(rig.context.Stats().ops_failed == 0);
}

TEST_CASE("MKW split mirrors observe raw GPU stores before later descriptor reads",
          "[nvn][compute][mirror][mkw]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan || !vulkan->device->IsBufferDeviceAddressSupported() ||
        !vulkan->device->IsShaderInt64Supported() ||
        !vulkan->device->IsExtExternalMemoryHostSupported()) {
        SKIP("split raw imports unavailable");
    }
    const bool mkw = GENERATE(false, true);
    FakeMemory memory;
    constexpr u64 RUN = 64_KiB;
    u8* first = memory.Add(POOL_VA, RUN);
    memory.Add(POOL_VA + RUN, RUN);
    constexpr u64 OUTPUT = POOL_VA + 4 * RUN;
    u8* output = memory.Add(OUTPUT, RUN);
    Vulkan::Nvn::Context context(
        *vulkan->device, vulkan->submit_mutex, nullptr,
        {.early_submit = false, .try_storage_vram = false, .mirror_hash_tracked = true});
    context.SetGuestMemory(&memory);
    context.SetTitleId(mkw ? Settings::MarioKartWorldProgramId : Settings::OcarinaOfTimeProgramId);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 2 * RUN, .flags = POOL_CPU_CACHED});
    context.CreatePool(
        {.serial = 2, .guest_address = OUTPUT, .size = RUN, .flags = POOL_CPU_CACHED});
    const std::array<Inst, 5> raw_store{MovC0(2, 0x10), MovC0(3, 0x14), AddImm(6, 255, 0x1234),
                                        Stg(2, 6), Exit};
    context.CreateProgram(MakeProgram(PROGRAM_RAW_WRITE, raw_store, {.push_words = 2}));
    u64 seq = 0;
    const auto run = [&](std::vector<u64> list) {
        PushEnd(list);
        context.Submit(MakeSubmission(++seq, std::move(list), {1, 2, PROGRAM_RAW_WRITE}));
        REQUIRE(context.Wait(seq, 20s));
    };
    const auto copy = [&](u64 source) {
        std::vector<u64> list;
        Push(list, VC::Op::CopyBufferToBuffer,
             VC::CopyBufferToBufferPayload{.src = source, .dst = OUTPUT, .size = 4});
        run(std::move(list));
    };
    copy(POOL_VA + 0x1000);
    if (context.Stats().pools_split_imported == 0) {
        SKIP("device could not import split runs");
    }
    REQUIRE(WordAt(output, 0) == 0);
    const u64 hashed = context.Stats().mirror_pages_hashed;
    copy(POOL_VA + 0x1000);
    REQUIRE(context.Stats().mirror_pages_hashed == hashed);
    for (const u64 offset : {0x1000u, 0x2000u, 0x1000u}) {
        std::vector<u64> list;
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = PROGRAM_RAW_WRITE, .stages = 1u << 5});
        PushRawAddress(list, POOL_VA + offset);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        run(std::move(list));
        REQUIRE(WordAt(first, offset) == 0x1234);
        copy(POOL_VA + offset);
        REQUIRE(WordAt(output, 0) == 0x1234);
        const u32 cpu = 0x4567;
        memory.CpuWrite(POOL_VA + offset, &cpu, sizeof(cpu));
        copy(POOL_VA + offset);
        REQUIRE(WordAt(output, 0) == cpu);
    }
    REQUIRE(context.Stats().ops_failed == 0);
    REQUIRE(context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN inline uniform: flushed inline update plus later partial update stays coherent",
          "[nvn][compute][inline]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 UBO_OFFSET = 0x5000;
    constexpr u64 UBO_VA = VERTEX_POOL_VA + UBO_OFFSET;
    const bool ubo_mirror = GENERATE(false, true);
    INFO("ubo_mirror " << ubo_mirror);
    VertexMirrorRig rig(*vulkan, false, ubo_mirror, 0, std::nullopt, POOL_CPU_CACHED, false);

    auto reset_ubo = [&]() {
        rig.CpuSetVertex(UBO_OFFSET + 0x00, F32_FIVE);
        rig.CpuSetVertex(UBO_OFFSET + 0x10, F32_FIVE);
    };

    reset_ubo();
    {
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_UNIFORM_XY, UBO_OFFSET, 256);
        VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x00, F32_ONE_64TH);
        Push(list, VC::Op::CopyBufferToBuffer,
             VC::CopyBufferToBufferPayload{.src = POOL_VA + 0x1000,
                                           .dst = POOL_VA + 0x1100,
                                           .size = 16});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x10, F32_ONE_64TH);
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        CHECK(rig.SubmitAndCount(list) == 1);
    }

    reset_ubo();
    {
        const auto break_count = [&]() {
            std::vector<VC::SinkStat> rows;
            rig.context.CollectStats(rows);
            const auto it = std::ranges::find(
                rows, std::string_view{"render_pass_break: inline uniform update flush"},
                &VC::SinkStat::reason);
            return it == rows.end() ? u64{0} : it->count;
        };
        const u64 inline_breaks_before = break_count();
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_UNIFORM_XY, UBO_OFFSET, 256);
        VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x00, F32_ONE_64TH);
        Push(list, VC::Op::CopyBufferToBuffer,
             VC::CopyBufferToBufferPayload{.src = POOL_VA + 0x1000,
                                           .dst = POOL_VA + 0x1100,
                                           .size = 16});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x10, F32_ONE_64TH);
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        CHECK(rig.SubmitAndCount(list) == 1);
        CHECK(break_count() == inline_breaks_before);
    }

    reset_ubo();
    {
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_UNIFORM_XY, UBO_OFFSET, 256);
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = UBO_VA + 0x00, .size = 4, .value = F32_ONE_64TH});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x10, F32_ONE_64TH);
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        CHECK(rig.SubmitAndCount(list) == 1);
    }
    reset_ubo();
    {
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_UNIFORM_XY, UBO_OFFSET, 256);
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = UBO_VA + 0x00, .size = 4, .value = F32_ONE_64TH});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x10, F32_ONE_64TH);
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        CHECK(rig.SubmitAndCount(list) == 1);
    }

    CHECK(rig.context.Stats().ops_failed == 0);
    CHECK(rig.context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN inline uniform: DeviceLocal UBO pool sees prior GPU write plus inline update",
          "[nvn][compute][inline]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 UBO_OFFSET = 0x5000;
    constexpr u64 UBO_VA = VERTEX_POOL_VA + UBO_OFFSET;
    VertexMirrorRig rig(*vulkan, false, false, 0, std::nullopt, 1 , false);

    {
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_UNIFORM_XY, UBO_OFFSET, 256);
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = UBO_VA + 0x00, .size = 256, .value = F32_FIVE});
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = UBO_VA + 0x00, .size = 4, .value = F32_ONE_64TH});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x10, F32_ONE_64TH);
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        CHECK(rig.SubmitAndCount(list) == 1);
    }

    {
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_UNIFORM_XY, UBO_OFFSET, 256);
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = UBO_VA + 0x00, .size = 256, .value = F32_FIVE});
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = UBO_VA + 0x00, .size = 4, .value = F32_ONE_64TH});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x10, F32_ONE_64TH);
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        CHECK(rig.SubmitAndCount(list) == 1);
    }

    CHECK(rig.context.Stats().ops_failed == 0);
    CHECK(rig.context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN inline uniform: early submit does not split pending updates outside an open pass",
          "[nvn][compute][inline]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 UBO_OFFSET = 0x5000;
    constexpr u64 UBO_VA = VERTEX_POOL_VA + UBO_OFFSET;
    VertexMirrorRig rig(*vulkan, false, false, 0, std::nullopt, POOL_CPU_CACHED, true);
    rig.CpuSetVertex(UBO_OFFSET + 0x00, F32_FIVE);
    rig.CpuSetVertex(UBO_OFFSET + 0x10, F32_FIVE);

    std::vector<u64> list;
    VertexMirrorRig::PushTargetSetup(list, PROGRAM_ATTRIBUTE, UBO_OFFSET, 256);
    VertexMirrorRig::BindVertices(list);
    Push(list, VC::Op::Draw,
         VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
    Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
    Push(list, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = PROGRAM_UNIFORM_XY, .stages = 1u << 0});
    VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x00, F32_ONE_64TH);
    for (int i = 0; i < 40; ++i) {
        Push(list, VC::Op::SetPointSize, VC::F32Payload{.value = 1.0f});
    }
    VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x10, F32_ONE_64TH);
    Push(list, VC::Op::Draw,
         VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
    CHECK(rig.SubmitAndCount(list) == 1);
    CHECK(rig.context.Stats().ops_failed == 0);
    CHECK(rig.context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN inline uniform: misaligned DeviceLocal UBO preserves GPU writes plus inline update",
          "[nvn][compute][inline]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u64 UBO_OFFSET = 0x5040;
    constexpr u64 UBO_VA = VERTEX_POOL_VA + UBO_OFFSET;
    VertexMirrorRig rig(*vulkan, false, false, 0, std::nullopt, 1 , false);

    {
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_UNIFORM_XY, UBO_OFFSET, 256);
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = UBO_VA + 0x00, .size = 256, .value = F32_FIVE});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x10, F32_ONE_64TH);
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        CHECK(rig.SubmitAndCount(list) == 0);
    }

    {
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_UNIFORM_XY, UBO_OFFSET, 256);
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = UBO_VA + 0x00, .size = 256, .value = F32_FIVE});
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = UBO_VA + 0x00, .size = 4, .value = F32_ONE_64TH});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x10, F32_ONE_64TH);
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        CHECK(rig.SubmitAndCount(list) == 1);
    }

    {
        std::vector<u64> list;
        VertexMirrorRig::PushTargetSetup(list, PROGRAM_UNIFORM_XY, UBO_OFFSET, 256);
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = UBO_VA + 0x00, .size = 256, .value = F32_FIVE});
        Push(list, VC::Op::ClearBuffer,
             VC::ClearBufferPayload{.address = UBO_VA + 0x00, .size = 4, .value = F32_ONE_64TH});
        Push(list, VC::Op::ResetCounter, VC::ResetCounterPayload{.counter_type = SAMPLES_PASSED});
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        VertexMirrorRig::PushInlineU32(list, UBO_VA + 0x10, F32_ONE_64TH);
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
        CHECK(rig.SubmitAndCount(list) == 1);
    }

    CHECK(rig.context.Stats().ops_failed == 0);
    CHECK(rig.context.Stats().ops_unsupported == 0);
}

TEST_CASE("NVN compute: lazy storage upgrade and write-only GPU-only overwrite",
          "[nvn][compute][alias]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr Inst SustP2D{{0x00007b9b, 0x60000402, 0x00100f00, 0x000fe200}};
    const std::array<Inst, 5> writer_program{
        {S2R(0, SR_CTAID_X), AddImm(1, 255, 0), AddImm(2, 0, 0x88000000), SustP2D, Exit}};
    constexpr u32 NVN_FORMAT_RGBA8 = 0x25;
    constexpr u16 NVN_FORMAT_R32UI = 0x0B;
    constexpr u32 IMAGE_ID = 5;

    SECTION("lazy STORAGE_BIT and format-list upgrade preserves existing pixels") {
        FakeMemory memory;
        u8* data = memory.Add(POOL_VA, 64_KiB);
        std::memset(data, 0xCD, 64_KiB);
        memory.Add(TEXTURE_POOL_VA, 1_MiB);

        Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
        context.SetGuestMemory(&memory);
        context.CreatePool(
            {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
        context.CreatePool({.serial = 2,
                            .guest_address = TEXTURE_POOL_VA,
                            .size = 1_MiB,
                            .flags = 1u });

        VC::TextureDesc texture{};
        texture.target = 1;
        texture.format = NVN_FORMAT_RGBA8;
        texture.flags = Vulkan::Nvn::TexFlag::Compressible;
        texture.width = 4;
        texture.height = 1;
        texture.depth = 1;
        texture.levels = 1;
        texture.serial = 10;
        texture.pool_serial = 2;
        texture.pool_offset = 0;
        context.CreateTexture(texture);
        context.CreateProgram(MakeProgram(PROGRAM, writer_program, {.images = 1}));

        {
            std::vector<u64> list;
            VC::ClearTexturePayload clear{};
            clear.texture = {.serial = 10, .level = 0, .layer = 0};
            clear.region = {0, 0, 0, 4, 1, 1};
            clear.layer_count = 1;
            const f32 red[4]{1.0f, 0.0f, 0.0f, 1.0f};
            std::memcpy(clear.color, red, sizeof(red));
            Push(list, VC::Op::ClearTexture, clear, {}, 0xF);
            PushEnd(list);
            context.Submit(MakeSubmission(1, std::move(list), {10, 2}));
            REQUIRE(context.Wait(1, 60s));
        }

        VC::TextureDesc view = texture;
        view.serial = 11;
        view.view_of = 10;
        view.view.set_format = 1;
        view.view.format = NVN_FORMAT_R32UI;
        context.CreateTexture(view);

        {
            std::vector<u64> list;
            Push(list, VC::Op::BindProgram,
                 VC::BindProgramPayload{.program_serial = PROGRAM, .stages = 1u << 5});
            const u64 handle = IMAGE_ID;
            Push(list, VC::Op::BindImages,
                 VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
                 {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
            Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 3, .y = 1, .z = 1});
            VC::CopyBufferTexturePayload copy{};
            copy.buffer = POOL_VA + 0x1000;
            copy.texture = {.serial = 10, .level = 0, .layer = 0};
            copy.region = {0, 0, 0, 4, 1, 1};
            Push(list, VC::Op::CopyTextureToBuffer, copy);
            PushEnd(list);
            VC::Submission submission =
                MakeSubmission(2, std::move(list), {PROGRAM, 10, 11, 1, 2});
            std::vector<u64> ids(IMAGE_ID + 1, 0);
            ids[IMAGE_ID] = 11;
            submission.texture_pool_snapshot =
                VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::move(ids))};
            context.Submit(std::move(submission));
            REQUIRE(context.Wait(2, 60s));
        }

        const Vulkan::Nvn::ContextStats stats = context.Stats();
        CHECK(stats.ops_failed == 0);
        CHECK(stats.ops_unsupported == 0);
        CHECK(stats.alias_byte_transfers == 0);
        for (u32 x = 0; x < 3; ++x) {
            CHECK(WordAt(data, 0x1000 + x * 4) == 0x88000000u + x);
        }
        CHECK(WordAt(data, 0x1000 + 3 * 4) == 0xFF0000FFu);
    }

    SECTION("write-only full-dispatch compute overwrite skips alias resolution on GPU-only pool") {
        FakeMemory memory;
        u8* data = memory.Add(POOL_VA, 64_KiB);
        std::memset(data, 0xCD, 64_KiB);
        memory.Add(TEXTURE_POOL_VA, 1_MiB);

        Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
        context.SetGuestMemory(&memory);
        context.CreatePool(
            {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
        context.CreatePool({.serial = 2,
                            .guest_address = TEXTURE_POOL_VA,
                            .size = 1_MiB,
                            .flags = 1u });

        VC::TextureDesc src{};
        src.target = 1;
        src.format = NVN_FORMAT_R32UI;
        src.width = 4;
        src.height = 1;
        src.depth = 1;
        src.levels = 1;
        src.serial = 10;
        src.pool_serial = 2;
        src.pool_offset = 0;
        context.CreateTexture(src);

        VC::TextureDesc dst = src;
        dst.serial = 11;
        dst.flags = Vulkan::Nvn::TexFlag::Linear;
        dst.stride = 16;
        context.CreateTexture(dst);
        context.CreateProgram(MakeProgram(PROGRAM, writer_program, {.images = 1}));

        std::vector<u64> list;
        VC::ClearTexturePayload clear{};
        clear.texture = {.serial = 10, .level = 0, .layer = 0};
        clear.region = {0, 0, 0, 4, 1, 1};
        clear.layer_count = 1;
        clear.is_integer = 1;
        clear.color[0] = 0x11111111u;
        Push(list, VC::Op::ClearTexture, clear, {}, 0xF);
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = PROGRAM, .stages = 1u << 5});
        const u64 handle = IMAGE_ID;
        Push(list, VC::Op::BindImages, VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 4, .y = 1, .z = 1});
        VC::CopyBufferTexturePayload copy{};
        copy.buffer = POOL_VA + 0x1000;
        copy.texture = {.serial = 11, .level = 0, .layer = 0};
        copy.region = {0, 0, 0, 4, 1, 1};
        Push(list, VC::Op::CopyTextureToBuffer, copy);
        PushEnd(list);
        VC::Submission submission = MakeSubmission(1, std::move(list), {PROGRAM, 10, 11, 1, 2});
        std::vector<u64> ids(IMAGE_ID + 1, 0);
        ids[IMAGE_ID] = 11;
        submission.texture_pool_snapshot =
            VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::move(ids))};
        context.Submit(std::move(submission));
        REQUIRE(context.Wait(1, 60s));

        const Vulkan::Nvn::ContextStats stats = context.Stats();
        CHECK(stats.ops_failed == 0);
        CHECK(stats.ops_unsupported == 0);
        CHECK(stats.alias_byte_transfers == 0);
        for (u32 x = 0; x < 4; ++x) {
            CHECK(WordAt(data, 0x1000 + x * 4) == 0x88000000u + x);
        }
    }
}

TEST_CASE("NVN bindless: layout-only BindlessPrepare skips dead transient alias transfers",
          "[nvn][compute][alias]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan || !vulkan->device->IsBindlessTableSupported()) {
        SKIP("no Vulkan device with bindless texture table");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);

    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2,
                        .guest_address = TEXTURE_POOL_VA,
                        .size = 1_MiB,
                        .flags = 1u });

    constexpr s32 NVN_FORMAT_RGBA8 = 0x25;
    VC::TextureDesc dead{};
    dead.target = 1;
    dead.format = NVN_FORMAT_RGBA8;
    dead.width = 64;
    dead.height = 64;
    dead.depth = 1;
    dead.levels = 1;
    dead.flags = Vulkan::Nvn::TexFlag::Linear;
    dead.stride = 64 * 4;
    dead.serial = 10;
    dead.pool_serial = 2;
    dead.pool_offset = 0;
    context.CreateTexture(dead);

    VC::TextureDesc live = dead;
    live.flags = 0;
    live.stride = 0;
    live.serial = 11;
    live.pool_offset = 0;
    context.CreateTexture(live);

    VC::TextureDesc sampled = live;
    sampled.serial = 12;
    sampled.pool_offset = 64_KiB;
    context.CreateTexture(sampled);

    VC::SamplerDesc sampler{};
    sampler.min_filter = 0;
    sampler.mag_filter = 0;
    sampler.wrap_s = 7;
    sampler.wrap_t = 7;
    sampler.wrap_r = 7;
    sampler.serial = 20;
    context.CreateSampler(sampler);

    constexpr u32 SAMPLED_ID = 3;
    constexpr u32 SAMPLER_ID = 1;
    const u32 bindless_handle = SAMPLED_ID | (SAMPLER_ID << 20);
    for (u32 lane = 0; lane < 64; ++lane) {
        std::memcpy(data + lane * sizeof(u32), &bindless_handle, sizeof(u32));
    }

    constexpr Inst TexBLz2D{{0x04087361, 0x28000006, 0x008e01ff, Sched}};
    const std::array<Inst, 13> bindless_vert{{
        AddImm(4, 255, 0x3f000000),
        AddImm(5, 255, 0x3f000000),
        S2R(0, 0x00 ),
        MulImm(1, 0, 4),
        MovC0(2, 0x110),
        MovC0(3, 0x114),
        Add(2, 2, 1),
        Ldg(6, 2),
        TexBLz2D,
        MovC0(2, 0x110),
        MovC0(3, 0x114),
        AddImm(2, 2, 0x100),
        Stg(2, 8),
    }};
    std::vector<Inst> program_insns(bindless_vert.begin(), bindless_vert.end());
    program_insns.push_back(Exit);
    VC::ProgramDesc vert_desc = MakeVertexProgram(VERTEX_PROGRAM, program_insns);
    vert_desc.code[0][2] |= 0x01;
    context.CreateProgram(std::move(vert_desc));

    const auto make_clear = [](u64 serial, float r, float g, float b, float a) {
        VC::ClearTexturePayload clear{};
        clear.texture = {.serial = serial, .level = 0, .layer = 0};
        clear.region = {0, 0, 0, 64, 64, 1};
        clear.layer_count = 1;
        const float color[4] = {r, g, b, a};
        std::memcpy(clear.color, color, sizeof(color));
        return clear;
    };

    std::vector<u64> list1;
    Push(list1, VC::Op::ClearTexture, make_clear(10, 0.0f, 0.0f, 0.0f, 1.0f), {}, 0xF);
    Push(list1, VC::Op::ClearTexture, make_clear(11, 0.25f, 0.5f, 0.75f, 1.0f), {}, 0xF);
    Push(list1, VC::Op::ClearTexture, make_clear(12, 1.0f, 0.0f, 0.0f, 1.0f), {}, 0xF);
    Push(list1, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 0}, {});
    Push(list1, VC::Op::SetDepthClamp, VC::EnablePayload{.enable = 0});
    Push(list1, VC::Op::SetSampleMask, VC::U32Payload{.value = 0xFFFFFFFFu});
    Push(list1, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = 1});
    Push(list1, VC::Op::BindProgram,
         VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
    const VC::BufferRange storage_range{POOL_VA, 0x200};
    Push(list1, VC::Op::BindStorageBuffers,
         VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&storage_range), sizeof(storage_range)});
    Push(list1, VC::Op::Draw,
         VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
    PushEnd(list1);

    VC::Submission sub1 = MakeSubmission(1, std::move(list1), {VERTEX_PROGRAM, 10, 11, 12, 20, 1, 2});
    sub1.texture_pool_snapshot =
        VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 10, 11, 12})};
    sub1.sampler_pool_snapshot =
        VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
    context.Submit(std::move(sub1));
    REQUIRE(context.Wait(1, 60s));

    const Vulkan::Nvn::ContextStats stats1 = context.Stats();
    CHECK(stats1.ops_failed == 0);
    CHECK(stats1.ops_unsupported == 0);
    CHECK(WordAt(data, 0x100) == 0x3f800000u);
    CHECK(stats1.alias_byte_transfers == 0);

    std::vector<u64> list2;
    VC::CopyBufferTexturePayload copy{};
    copy.buffer = POOL_VA + 0x2000;
    copy.texture = {.serial = 10, .level = 0, .layer = 0};
    copy.region = {0, 0, 0, 64, 64, 1};
    Push(list2, VC::Op::CopyTextureToBuffer, copy);
    PushEnd(list2);
    context.Submit(MakeSubmission(2, std::move(list2), {10, 11, 1, 2}));
    REQUIRE(context.Wait(2, 60s));

    const Vulkan::Nvn::ContextStats stats2 = context.Stats();
    CHECK(stats2.ops_failed == 0);
    CHECK(stats2.ops_unsupported == 0);
    CHECK(stats2.alias_byte_transfers == 1);
    const u32 readback = WordAt(data, 0x2000);
    const int r = static_cast<int>(readback & 0xFFu);
    const int g = static_cast<int>((readback >> 8) & 0xFFu);
    const int b = static_cast<int>((readback >> 16) & 0xFFu);
    const int a = static_cast<int>((readback >> 24) & 0xFFu);
    CHECK(std::abs(r - 0x40) <= 1);
    CHECK(std::abs(g - 0x80) <= 1);
    CHECK(std::abs(b - 0xBF) <= 1);
    CHECK(a == 0xFF);
}

TEST_CASE("NVN bindless: dirty sync tracks storage readiness, format upgrade, and erasure",
          "[nvn][compute][alias]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan || !vulkan->device->IsBindlessTableSupported()) {
        SKIP("no Vulkan device with bindless texture table");
    }
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    std::memset(data, 0xCD, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);

    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2,
                        .guest_address = TEXTURE_POOL_VA,
                        .size = 1_MiB,
                        .flags = 1u });

    constexpr s32 NVN_FORMAT_RGBA8 = 0x25;
    constexpr s32 NVN_FORMAT_RGBA8_SRGB = 0x38;
    VC::TextureDesc tex1{};
    tex1.target = 1;
    tex1.format = NVN_FORMAT_RGBA8;
    tex1.width = 64;
    tex1.height = 64;
    tex1.depth = 1;
    tex1.levels = 1;
    tex1.serial = 10;
    tex1.pool_serial = 2;
    tex1.pool_offset = 0;
    context.CreateTexture(tex1);

    VC::TextureDesc tex2 = tex1;
    tex2.serial = 11;
    tex2.pool_offset = 64_KiB;
    context.CreateTexture(tex2);

    VC::SamplerDesc sampler{};
    sampler.min_filter = 0;
    sampler.mag_filter = 0;
    sampler.wrap_s = 7;
    sampler.wrap_t = 7;
    sampler.wrap_r = 7;
    sampler.serial = 20;
    context.CreateSampler(sampler);

    constexpr u32 SAMPLED_ID = 1;
    constexpr u32 SAMPLER_ID = 1;
    const u32 bindless_handle = SAMPLED_ID | (SAMPLER_ID << 20);
    for (u32 lane = 0; lane < 64; ++lane) {
        std::memcpy(data + lane * sizeof(u32), &bindless_handle, sizeof(u32));
    }

    constexpr Inst TexBLz2D{{0x04087361, 0x28000006, 0x008e01ff, Sched}};
    const std::array<Inst, 13> bindless_vert{{
        AddImm(4, 255, 0x3f000000),
        AddImm(5, 255, 0x3f000000),
        S2R(0, 0x00 ),
        MulImm(1, 0, 4),
        MovC0(2, 0x110),
        MovC0(3, 0x114),
        Add(2, 2, 1),
        Ldg(6, 2),
        TexBLz2D,
        MovC0(2, 0x110),
        MovC0(3, 0x114),
        AddImm(2, 2, 0x100),
        Stg(2, 8),
    }};
    std::vector<Inst> program_insns(bindless_vert.begin(), bindless_vert.end());
    program_insns.push_back(Exit);
    VC::ProgramDesc vert_desc = MakeVertexProgram(VERTEX_PROGRAM, program_insns);
    vert_desc.code[0][2] |= 0x01;
    context.CreateProgram(std::move(vert_desc));

    const auto append_draw = [&](std::vector<u64>& list) {
        Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 0}, {});
        Push(list, VC::Op::SetDepthClamp, VC::EnablePayload{.enable = 0});
        Push(list, VC::Op::SetSampleMask, VC::U32Payload{.value = 0xFFFFFFFFu});
        Push(list, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = 1});
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1u << 0});
        const VC::BufferRange storage_range{POOL_VA, 0x200};
        Push(list, VC::Op::BindStorageBuffers,
             VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&storage_range), sizeof(storage_range)});
        Push(list, VC::Op::Draw,
             VC::DrawPayload{.mode = 0, .first = 0, .count = 1, .instance_count = 1});
    };
    const auto make_clear = [](u64 serial, float r, float g, float b, float a) {
        VC::ClearTexturePayload clear{};
        clear.texture = {.serial = serial, .level = 0, .layer = 0};
        clear.region = {0, 0, 0, 64, 64, 1};
        clear.layer_count = 1;
        const float color[4] = {r, g, b, a};
        std::memcpy(clear.color, color, sizeof(color));
        return clear;
    };

    const auto snap1 = std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 10});
    const auto sampler_snap = std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20});

    std::vector<u64> list1;
    append_draw(list1);
    PushEnd(list1);
    VC::Submission sub1 = MakeSubmission(1, std::move(list1), {VERTEX_PROGRAM, 10, 20, 1, 2});
    sub1.texture_pool_snapshot = VC::IdSnapshot{snap1};
    sub1.sampler_pool_snapshot = VC::IdSnapshot{sampler_snap};
    context.Submit(std::move(sub1));
    REQUIRE(context.Wait(1, 60s));
    CHECK(WordAt(data, 0x100) == 0u);

    std::vector<u64> list2;
    append_draw(list2);
    Push(list2, VC::Op::ClearTexture, make_clear(10, 1.0f, 0.0f, 0.0f, 1.0f), {}, 0xF);
    append_draw(list2);
    PushEnd(list2);
    VC::Submission sub2 = MakeSubmission(2, std::move(list2), {VERTEX_PROGRAM, 10, 20, 1, 2});
    sub2.texture_pool_snapshot = VC::IdSnapshot{snap1};
    sub2.sampler_pool_snapshot = VC::IdSnapshot{sampler_snap};
    context.Submit(std::move(sub2));
    REQUIRE(context.Wait(2, 60s));
    CHECK(WordAt(data, 0x100) == 0x3f800000u);

    VC::TextureDesc tex1_srgb = tex1;
    tex1_srgb.serial = 12;
    tex1_srgb.view_of = 10;
    tex1_srgb.view.set_format = true;
    tex1_srgb.view.format = NVN_FORMAT_RGBA8_SRGB;
    context.CreateTexture(tex1_srgb);
    const auto snap2 = std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 12});
    std::vector<u64> list3;
    Push(list3, VC::Op::ClearTexture, make_clear(10, 0.5f, 0.0f, 0.0f, 1.0f), {}, 0xF);
    append_draw(list3);
    PushEnd(list3);
    VC::Submission sub3 = MakeSubmission(3, std::move(list3), {VERTEX_PROGRAM, 10, 12, 20, 1, 2});
    sub3.texture_pool_snapshot = VC::IdSnapshot{snap2};
    sub3.sampler_pool_snapshot = VC::IdSnapshot{sampler_snap};
    context.Submit(std::move(sub3));
    REQUIRE(context.Wait(3, 60s));
    const u32 upgraded_word = WordAt(data, 0x100);
    f32 upgraded_red = 0.0f;
    std::memcpy(&upgraded_red, &upgraded_word, sizeof(upgraded_red));
    CHECK(upgraded_red > 0.15f);
    CHECK(upgraded_red < 0.30f);

    context.Destroy(12);
    context.Destroy(10);
    const auto snap3 = std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 11});
    std::vector<u64> list4;
    Push(list4, VC::Op::ClearTexture, make_clear(11, 0.25f, 0.5f, 0.75f, 1.0f), {}, 0xF);
    append_draw(list4);
    PushEnd(list4);
    VC::Submission sub4 = MakeSubmission(4, std::move(list4), {VERTEX_PROGRAM, 11, 20, 1, 2});
    sub4.texture_pool_snapshot = VC::IdSnapshot{snap3};
    sub4.sampler_pool_snapshot = VC::IdSnapshot{sampler_snap};
    context.Submit(std::move(sub4));
    REQUIRE(context.Wait(4, 60s));
    const u32 replaced_word = WordAt(data, 0x100);
    f32 replaced_red = 0.0f;
    std::memcpy(&replaced_red, &replaced_word, sizeof(replaced_red));
    CHECK(std::abs(replaced_red - 0.25f) < 0.02f);

    context.Destroy(11);
    std::vector<u64> list5;
    append_draw(list5);
    PushEnd(list5);
    VC::Submission sub5 = MakeSubmission(5, std::move(list5), {VERTEX_PROGRAM, 20, 1, 2});
    sub5.texture_pool_snapshot = VC::IdSnapshot{snap3};
    sub5.sampler_pool_snapshot = VC::IdSnapshot{sampler_snap};
    context.Submit(std::move(sub5));
    REQUIRE(context.Wait(5, 60s));
    CHECK(WordAt(data, 0x100) == 0u);

    const Vulkan::Nvn::ContextStats stats = context.Stats();
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
}

TEST_CASE("nvn compute: raw global memory reaches mirror pools without host import",
          "[nvn][compute][raw]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan || !vulkan->device->IsBufferDeviceAddressSupported() ||
        !vulkan->device->IsShaderInt64Supported() ||
        !vulkan->device->IsDescriptorAliasingSupported()) {
        SKIP("raw global memory prerequisites unavailable");
    }
    FakeMemory memory;
    constexpr u64 POOL_SIZE = 64_KiB;
    constexpr u64 INPUT_VA = POOL_VA;
    constexpr u64 MID_VA = POOL_VA + 2 * POOL_SIZE;
    constexpr u64 OUT_VA = POOL_VA + 4 * POOL_SIZE;
    constexpr u64 UNUSED_VA = POOL_VA + 6 * POOL_SIZE;
    u8* const input = memory.Add(INPUT_VA, POOL_SIZE);
    u8* const mid = memory.Add(MID_VA, POOL_SIZE);
    u8* const out = memory.Add(OUT_VA, POOL_SIZE);
    u8* const unused = memory.Add(UNUSED_VA, POOL_SIZE);
    std::memset(input, 0, POOL_SIZE);
    std::memset(mid, 0, POOL_SIZE);
    std::memset(out, 0, POOL_SIZE);
    std::memset(unused, 0, POOL_SIZE);

    constexpr u32 INITIAL_INPUT = 0x13572468;
    std::memcpy(input, &INITIAL_INPUT, sizeof(INITIAL_INPUT));

    Vulkan::Nvn::Context context(
        *vulkan->device, vulkan->submit_mutex, nullptr,
        {.allow_host_import = false,
         .background_backing = false,
         .early_submit = false,
         .try_storage_vram = true,
         .mirror_hash_tracked = true});
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = INPUT_VA, .size = POOL_SIZE, .flags = POOL_CPU_CACHED});
    context.CreatePool(
        {.serial = 2, .guest_address = MID_VA, .size = POOL_SIZE, .flags = POOL_CPU_CACHED});
    context.CreatePool(
        {.serial = 3, .guest_address = OUT_VA, .size = POOL_SIZE, .flags = POOL_CPU_CACHED});
    context.CreatePool(
        {.serial = 4, .guest_address = UNUSED_VA, .size = POOL_SIZE, .flags = POOL_CPU_CACHED});

    const std::array<Inst, 5> pure_raw_write{MovC0(2, 0x10), MovC0(3, 0x14),
                                             AddImm(6, 255, 0x1234), Stg(2, 6), Exit};
    constexpr u64 PROGRAM_PURE_RAW_WRITE = 210;
    context.CreateProgram(
        MakeProgram(PROGRAM_RAW_READ, RawReadProgram(), {.push_words = 2, .storage = 1}));
    context.CreateProgram(
        MakeProgram(PROGRAM_PURE_RAW_WRITE, pure_raw_write, {.push_words = 2}));
    const std::array<Inst, 6> untraced_raw_write{MovC0(2, 0x10),          MovC0(3, 0x14),
                                                 MulImm(2, 2, 2),         AddImm(6, 255, 0x5678),
                                                 Stg(2, 6),               Exit};
    constexpr u64 PROGRAM_UNTRACED_RAW_WRITE = 211;
    context.CreateProgram(
        MakeProgram(PROGRAM_UNTRACED_RAW_WRITE, untraced_raw_write, {.push_words = 2}));

    u64 seq = 0;
    const auto submit_and_wait = [&](std::vector<u64> list, std::initializer_list<u64> used) {
        PushEnd(list);
        context.Submit(MakeSubmission(++seq, std::move(list), used));
        REQUIRE(context.Wait(seq, 20s));
    };

    {
        std::vector<u64> list;
        BindCompute(list, PROGRAM_RAW_READ, OUT_VA, 4096);
        PushRawAddress(list, INPUT_VA);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        submit_and_wait(std::move(list), {1, 3, PROGRAM_RAW_READ});
        CHECK(WordAt(out, 0) == INITIAL_INPUT);
    }

    {
        std::vector<u64> list;
        BindCompute(list, PROGRAM_RAW_READ, OUT_VA, 4096);
        PushRawAddress(list, INPUT_VA);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        submit_and_wait(std::move(list), {1, 3, PROGRAM_RAW_READ});
        CHECK(WordAt(out, 0) == INITIAL_INPUT);
    }

    constexpr u32 UPDATED_INPUT = 0x24681357;
    memory.CpuWrite(INPUT_VA, &UPDATED_INPUT, sizeof(UPDATED_INPUT));
    {
        std::vector<u64> list;
        BindCompute(list, PROGRAM_RAW_READ, OUT_VA, 4096);
        PushRawAddress(list, INPUT_VA);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        submit_and_wait(std::move(list), {1, 3, PROGRAM_RAW_READ});
        CHECK(WordAt(out, 0) == UPDATED_INPUT);
    }

    {
        std::vector<u64> list;
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = PROGRAM_PURE_RAW_WRITE, .stages = 1u << 5});
        PushRawAddress(list, MID_VA);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        submit_and_wait(std::move(list), {2, PROGRAM_PURE_RAW_WRITE});
    }
    {
        std::vector<u64> list;
        Push(list, VC::Op::CopyBufferToBuffer,
             VC::CopyBufferToBufferPayload{.src = MID_VA, .dst = OUT_VA, .size = 4});
        submit_and_wait(std::move(list), {2, 3});
        CHECK(WordAt(out, 0) == 0x1234u);
    }
    for (int pass = 0; pass < 2; ++pass) {
        std::vector<u64> list;
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = PROGRAM_UNTRACED_RAW_WRITE,
                                    .stages = 1u << 5});
        PushRawAddress(list, UNUSED_VA / 2);
        Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 1, .y = 1, .z = 1});
        submit_and_wait(std::move(list), {4, PROGRAM_UNTRACED_RAW_WRITE});
    }
    {
        std::vector<u64> list;
        Push(list, VC::Op::CopyBufferToBuffer,
             VC::CopyBufferToBufferPayload{.src = UNUSED_VA, .dst = OUT_VA, .size = 4});
        submit_and_wait(std::move(list), {4, 3});
        CHECK(WordAt(out, 0) == 0x5678u);
    }

    const Vulkan::Nvn::ContextStats stats = context.Stats();
    CHECK(stats.pools_imported == 0);
    CHECK(stats.pools_mirrored == 4u);
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
}

TEST_CASE("NVN draw: replay cost of many small draws", "[.draw-bench]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    constexpr u32 DRAWS = 9000;
    constexpr u32 FRAMES = 600;
    constexpr u32 PROGRAMS = 32;
    constexpr u32 TEXTURES = 700;
    constexpr u32 BOUND_TEXTURES = 5;
    constexpr u32 BOUND_UNIFORMS = 5;
    constexpr u32 STREAMS = 3;
    constexpr u64 GEOMETRY_SIZE = 40_MiB;
    constexpr u64 UNIFORM_SIZE = 8_MiB;
    constexpr u32 STAGE_VERTEX = 0;
    constexpr u32 STAGE_COMPUTE = 5;
    enum class Sharing { None, Pairs, PairsBoundAgain };
    const auto sharing = GENERATE(Sharing::None, Sharing::Pairs, Sharing::PairsBoundAgain);
    FakeMemory memory;
    memory.Add(POOL_VA, UNIFORM_SIZE);
    memory.Add(VERTEX_POOL_VA, GEOMETRY_SIZE);
    memory.Add(TEXTURE_POOL_VA, 16_MiB);
    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = UNIFORM_SIZE, .flags = POOL_CPU_CACHED});
    context.CreatePool({.serial = 2,
                        .guest_address = VERTEX_POOL_VA,
                        .size = GEOMETRY_SIZE,
                        .flags = POOL_CPU_CACHED});
    context.CreatePool(
        {.serial = 3, .guest_address = TEXTURE_POOL_VA, .size = 16_MiB, .flags = 1});
    std::vector<u64> retained{1, 2, 3};
    VC::TextureDesc texture{};
    texture.target = 1;
    texture.format = 0x25;
    texture.width = texture.height = 32;
    texture.depth = texture.levels = 1;
    texture.pool_serial = 3;
    std::vector<u64> ids{0};
    for (u32 i = 0; i < TEXTURES; ++i) {
        texture.serial = 1000 + i;
        texture.pool_offset = 4_MiB + i * 16_KiB;
        context.CreateTexture(texture);
        ids.push_back(texture.serial);
        retained.push_back(texture.serial);
    }
    texture.width = texture.height = 320;
    texture.serial = 11;
    texture.pool_offset = 0;
    context.CreateTexture(texture);
    texture.format = 0x35;
    texture.serial = 10;
    texture.pool_offset = 2_MiB;
    context.CreateTexture(texture);
    VC::SamplerDesc sampler{};
    sampler.serial = 20;
    sampler.wrap_s = sampler.wrap_t = sampler.wrap_r = 7;
    context.CreateSampler(sampler);
    retained.insert(retained.end(), {10, 11, 20});
    for (u32 p = 0; p < PROGRAMS; ++p) {
        std::vector<Inst> code;
        for (u32 s = 0; s < STREAMS; ++s) {
            code.push_back(AldAttribute(8 + s, 0x80 + 16 * s));
        }
        for (u32 u = 0; u < BOUND_UNIFORMS; ++u) {
            code.push_back(MovCb(12 + u, 3 + u, 16 * p));
        }
        for (u32 t = 0; t < BOUND_TEXTURES; ++t) {
            code.push_back(AddImm(4, 255, 0x3f000000));
            code.push_back(AddImm(3, 255, 0x3f000000));
            code.push_back({{0x04047b60, 0x30800803 + ((2 * t) << 8), 0x049e01ff, 0x000f4800}});
        }
        code.push_back(AddImm(0, 4, 0));
        code.push_back(AddImm(1, 255, F32_ONE_64TH));
        code.push_back(AddImm(2, 255, 0));
        code.push_back(AddImm(3, 255, F32_ONE));
        code.push_back(AstPositionWord);
        code.push_back(Exit);
        auto program = MakeVertexProgram(2000 + p, code);
        program.control[0][0xb3] = BOUND_TEXTURES;
        context.CreateProgram(std::move(program));
        retained.push_back(2000 + p);
    }
    const auto build = [&] {
        std::vector<u64> list;
        const std::array<VC::RenderTargetRef, 2> targets{
            {{.texture = {.serial = 11}}, {.texture = {.serial = 10}}}};
        Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{1, 1},
             {reinterpret_cast<const u8*>(targets.data()), sizeof(targets)});
        const VC::ViewportRect viewport{0, 0, 320, 320};
        Push(list, VC::Op::SetViewports, VC::SetViewportsPayload{.first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&viewport), sizeof(viewport)});
        std::array<u32, STREAMS> attributes{};
        std::array<VC::VertexStreamState, STREAMS> streams{};
        for (u32 s = 0; s < STREAMS; ++s) {
            attributes[s] = NVN_FORMAT_R32F | s;
            streams[s] = {.stride = 16, .divisor = 0};
        }
        Push(list, VC::Op::BindVertexAttribs,
             VC::BindVertexAttribsPayload{.first = 0, .count = STREAMS},
             {reinterpret_cast<const u8*>(attributes.data()), sizeof(attributes)});
        Push(list, VC::Op::BindVertexStreams,
             VC::BindVertexStreamsPayload{.first = 0, .count = STREAMS},
             {reinterpret_cast<const u8*>(streams.data()), sizeof(streams)});
        const auto uniform = [&](u32 slot, u64 offset, u32 stage = STAGE_VERTEX) {
            const VC::BufferRange range{POOL_VA + offset % UNIFORM_SIZE, 256};
            Push(list, VC::Op::BindUniformBuffers,
                 VC::BindBuffersPayload{.stage = stage, .first = slot, .count = 1},
                 {reinterpret_cast<const u8*>(&range), sizeof(range)});
        };
        uniform(0, 0);
        uniform(1, 256);
        for (u32 i = 0; i < DRAWS; ++i) {
            if (i % 12 == 0) {
                Push(list, VC::Op::BindProgram,
                     VC::BindProgramPayload{.program_serial = 2000 + i / 12 % PROGRAMS,
                                            .stages = 1u << 0});
            }
            if (i % 6 == 0) {
                std::array<u64, BOUND_TEXTURES> handles;
                for (u32 t = 0; t < BOUND_TEXTURES; ++t) {
                    handles[t] = (1 + (i / 6 * (t + 1) + t) % TEXTURES) | u64{1} << 20;
                }
                Push(list, VC::Op::BindTextures,
                     VC::BindHandlesPayload{.stage = 0, .first = 0, .count = BOUND_TEXTURES},
                     {reinterpret_cast<const u8*>(handles.data()), sizeof(handles)});
                uniform(2, 4096 + i / 6 * 256);
            }
            if (sharing == Sharing::None) {
                uniform(3, 1_MiB + u64{i} * 256);
            } else {
                const u32 stage =
                    sharing == Sharing::PairsBoundAgain ? STAGE_VERTEX : STAGE_COMPUTE;
                if (i % 2 == 0) {
                    uniform(3, 1_MiB + u64{i} * 256);
                }
                uniform(3, 0, stage);
                uniform(3, 1_MiB + u64{i / 2 * 2} * 256, stage);
            }
            if (i % 2 == 0) {
                uniform(4, 5_MiB + u64{i} * 256);
            }
            const u64 mesh = VERTEX_POOL_VA + u64{i} * 4096;
            const std::array<VC::BufferRange, STREAMS> ranges{
                {{mesh, 1024}, {mesh + 1024, 1024}, {mesh + 2048, 1024}}};
            Push(list, VC::Op::BindVertexBuffers,
                 VC::BindVertexBuffersPayload{.first = 0, .count = STREAMS},
                 {reinterpret_cast<const u8*>(ranges.data()), sizeof(ranges)});
            Push(list, VC::Op::DrawIndexed,
                 VC::DrawIndexedPayload{.mode = 4,
                                        .index_type = 1,
                                        .count = 3,
                                        .instance_count = 1,
                                        .index_address = mesh + 3072});
        }
        PushEnd(list);
        return list;
    };
    const std::vector<u64> list = build();
    const auto textures =
        VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::move(ids))};
    const auto samplers =
        VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
    const auto cause = [](Common::FrameStats::Cause which) {
        return Common::FrameStats::Detail::g_stall_ns[static_cast<size_t>(which)].load();
    };
    using Common::FrameStats::Cause;
    std::vector<u64> total;
    std::vector<u64> draw;
    for (u32 frame = 1; frame <= FRAMES; ++frame) {
        auto submission = MakeSubmission(frame, list, retained);
        submission.texture_pool_snapshot = textures;
        submission.sampler_pool_snapshot = samplers;
        const u64 cpu = cause(Cause::ReplayExecute);
        const u64 draws = cause(Cause::ReplayDraw);
        context.Submit(std::move(submission));
        REQUIRE(context.Wait(frame, 60s));
        total.push_back(cause(Cause::ReplayExecute) - cpu);
        draw.push_back(cause(Cause::ReplayDraw) - draws);
    }
    const auto stats = context.Stats();
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
    std::ranges::sort(total);
    std::ranges::sort(draw);
    CHECK((stats.repeated_descriptors != 0) == (sharing == Sharing::Pairs));
    WARN((sharing == Sharing::None    ? "own descriptors"
          : sharing == Sharing::Pairs ? "descriptors shared by two draws"
                                      : "shared descriptors, bound again")
         << ", repeated " << stats.repeated_descriptors / FRAMES
         << "; replay us per draw: median " << total[FRAMES / 2] / 1000.0 / DRAWS << ", draws alone "
                                       << draw[FRAMES / 2] / 1000.0 / DRAWS << "; fastest "
                                       << total[0] / 1000.0 / DRAWS);
}

struct TextureTableRig {
    static constexpr u32 ENTRIES = 640;
    static constexpr u32 TABLES = 3;
    static constexpr u32 TABLE_OFFSET = 160;
    static constexpr u32 TABLE_SIZE = 32 * 1024;
    static constexpr u32 TEXTURES = 24;
    static constexpr u32 TABLE_SLOT = 3;
    static constexpr u64 UNIFORM_SIZE = 4_MiB;
    static constexpr u64 OUTPUT_OFFSET = 1_MiB;
    static constexpr u64 INDEX_OFFSET = 2_MiB;

    explicit TextureTableRig(HeadlessVulkan& vulkan)
        : data{memory.Add(POOL_VA, UNIFORM_SIZE)},
          context(*vulkan.device, vulkan.submit_mutex, nullptr, {}) {
        memory.Add(TEXTURE_POOL_VA, 16_MiB);
        context.SetGuestMemory(&memory);
        context.CreatePool({.serial = 1,
                            .guest_address = POOL_VA,
                            .size = UNIFORM_SIZE,
                            .flags = POOL_CPU_CACHED});
        context.CreatePool(
            {.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 16_MiB, .flags = 1});
        VC::TextureDesc texture{};
        texture.target = 1;
        texture.format = 0x25;
        texture.width = texture.height = 16;
        texture.depth = texture.levels = 1;
        texture.pool_serial = 2;
        for (u32 i = 0; i < TEXTURES; ++i) {
            texture.serial = 1000 + i;
            texture.pool_offset = i * 64_KiB;
            context.CreateTexture(texture);
            retained.push_back(texture.serial);
        }
        VC::SamplerDesc sampler{};
        sampler.serial = 20;
        sampler.wrap_s = sampler.wrap_t = sampler.wrap_r = 7;
        context.CreateSampler(sampler);
        constexpr Inst LoadHandle{
            {0x01067b82, (VC::FirstUniformBank + TABLE_SLOT) << 22, 0x00000800, Sched}};
        std::vector<Inst> code{AddImm(4, 255, 0x3f000000), AddImm(5, 255, 0x3f000000),
                               MovC0(2, 0x110), MovC0(3, 0x114)};
        for (u32 t = 0; t < TABLES; ++t) {
            code.push_back(MovCb(0, VC::FirstUniformBank, t * 4));
            code.push_back(MulImm(1, 0, 8));
            Inst load = LoadHandle;
            load.w[1] |= OffsetOf(t) << 6;
            code.push_back(load);
            code.push_back({{0x04087361, 0x28000006, 0x008e01ff, Sched}});
            code.push_back(Stg(2, 8));
            code.push_back(AddImm(2, 2, 4));
        }
        code.push_back(MovCb(8, VC::FirstUniformBank + TABLE_SLOT, 0));
        code.push_back(Stg(2, 8));
        code.push_back(Exit);
        VC::ProgramDesc program = MakeVertexProgram(VERTEX_PROGRAM, code);
        program.code[0][2] |= 0x01;
        context.CreateProgram(std::move(program));
    }

    static constexpr u32 OffsetOf(u32 table) {
        return TABLE_OFFSET + table * ENTRIES * 8;
    }
    static constexpr u32 HandleOf(u32 id) {
        return id | (1u << 20);
    }
    static void Uniform(std::vector<u64>& list, u32 slot, u64 offset, u64 size) {
        const VC::BufferRange range{POOL_VA + offset, size};
        Push(list, VC::Op::BindUniformBuffers,
             VC::BindBuffersPayload{.stage = 0, .first = slot, .count = 1},
             {reinterpret_cast<const u8*>(&range), sizeof(range)});
    }
    static void Begin(std::vector<u64>& list) {
        Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 0});
        Push(list, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = 1});
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = VERTEX_PROGRAM, .stages = 1});
    }
    void Draw(std::vector<u64>& list, u32 index, const std::array<u32, TABLES>& entries) {
        std::memcpy(data + INDEX_OFFSET + index * 256, entries.data(), sizeof(entries));
        Uniform(list, 0, INDEX_OFFSET + index * 256, 256);
        const VC::BufferRange output{POOL_VA + OUTPUT_OFFSET + index * 256, 256};
        Push(list, VC::Op::BindStorageBuffers,
             VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&output), sizeof(output)});
        Push(list, VC::Op::Draw, VC::DrawPayload{.mode = 0, .count = 1, .instance_count = 1});
    }
    void Submit(u64 seq, std::vector<u64> list, const std::vector<u64>& ids) {
        std::vector<u64> serials = retained;
        serials.insert(serials.end(), {VERTEX_PROGRAM, 20, 1, 2});
        VC::Submission submission = MakeSubmission(seq, std::move(list), std::move(serials));
        submission.texture_pool_snapshot =
            VC::IdSnapshot{std::make_shared<const std::vector<u64>>(ids)};
        submission.sampler_pool_snapshot =
            VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
        context.Submit(std::move(submission));
        REQUIRE(context.Wait(seq, 60s));
    }

    FakeMemory memory;
    u8* data;
    std::vector<u64> retained;
    Vulkan::Nvn::Context context;
};

TEST_CASE("NVN draw: large texture tables follow every change of their handles",
          "[nvn][texture-tables]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    using Rig = TextureTableRig;
    constexpr u32 BUFFERS = 3;
    constexpr u32 SUBMISSIONS = 12;
    constexpr u32 DRAWS = 60;
    Rig rig(*vulkan);
    std::mt19937 random{0x7AB1E};
    const auto below = [&](u32 limit) { return static_cast<u32>(random() % limit); };
    std::vector<u64> ids(Rig::TEXTURES + 9, 0);
    for (u32 i = 0; i < Rig::TEXTURES; ++i) {
        ids[1 + i] = 1000 + i;
    }
    std::vector<u32> words(BUFFERS * Rig::TABLES * Rig::ENTRIES, 0);
    const auto address = [](u32 word) {
        const u32 table = word / Rig::ENTRIES;
        return u64{table / Rig::TABLES} * Rig::TABLE_SIZE + Rig::OffsetOf(table % Rig::TABLES) +
               word % Rig::ENTRIES * 8;
    };
    const auto pick = [&] {
        return below(4) == 0 ? 0u : Rig::HandleOf(1 + below(static_cast<u32>(ids.size())));
    };
    const auto texture_of = [&](u32 word) -> u64 {
        const u32 id = word & 0xFFFFF;
        return id < ids.size() ? ids[id] : 0;
    };
    std::vector<u64> first;
    for (u32 i = 0; i < Rig::TEXTURES; ++i) {
        VC::ClearTexturePayload clear{};
        clear.texture = {.serial = 1000 + i};
        clear.region = {0, 0, 0, 16, 16, 1};
        clear.layer_count = 1;
        const std::array<float, 4> color{(1 + i) * 8 / 255.0f, 0.0f, 0.0f, 1.0f};
        std::memcpy(clear.color, color.data(), sizeof(color));
        Push(first, VC::Op::ClearTexture, clear, {}, 0xF);
    }
    PushEnd(first);
    rig.Submit(1, std::move(first), ids);
    u32 checked = 0;
    for (u64 seq = 2; seq < 2 + SUBMISSIONS; ++seq) {
        for (u32 change = below(3) == 0 ? 0 : 1 + below(200); change != 0; --change) {
            const u32 word = below(static_cast<u32>(words.size()));
            words[word] = pick();
            std::memcpy(rig.data + address(word), &words[word], sizeof(u32));
        }
        for (u32 swap = below(3); swap != 0; --swap) {
            std::swap(ids[1 + below(static_cast<u32>(ids.size()) - 1)],
                      ids[1 + below(static_cast<u32>(ids.size()) - 1)]);
        }
        std::vector<u64> list;
        Rig::Begin(list);
        std::array<std::array<u32, Rig::TABLES>, DRAWS> expected{};
        u32 buffer = 0;
        const bool inline_updates = below(2) == 0;
        for (u32 draw = 0; draw < DRAWS; ++draw) {
            if (draw == 0 || below(5) == 0) {
                buffer = below(BUFFERS);
                Rig::Uniform(list, Rig::TABLE_SLOT, u64{buffer} * Rig::TABLE_SIZE, Rig::TABLE_SIZE);
            }
            if (inline_updates && below(6) == 0) {
                const u32 word = below(static_cast<u32>(words.size()));
                words[word] = pick();
                Push(list, VC::Op::UpdateUniformBuffer,
                     VC::UpdateUniformBufferPayload{POOL_VA + address(word), sizeof(u32)},
                     {reinterpret_cast<const u8*>(&words[word]), sizeof(u32)});
            }
            std::array<u32, Rig::TABLES> entries{};
            for (u32 t = 0; t < Rig::TABLES; ++t) {
                const u32 begin = (buffer * Rig::TABLES + t) * Rig::ENTRIES;
                const u32 from = below(Rig::ENTRIES);
                for (u32 i = 0; i < Rig::ENTRIES; ++i) {
                    const u32 entry = (from + i) % Rig::ENTRIES;
                    if (const u64 serial = texture_of(words[begin + entry])) {
                        entries[t] = entry;
                        expected[draw][t] = static_cast<u32>(serial - 999) * 8;
                        break;
                    }
                }
            }
            rig.Draw(list, draw, entries);
        }
        PushEnd(list);
        rig.Submit(seq, std::move(list), ids);
        for (u32 draw = 0; draw < DRAWS; ++draw) {
            for (u32 t = 0; t < Rig::TABLES; ++t) {
                if (expected[draw][t] == 0) {
                    continue;
                }
                CAPTURE(seq, draw, t);
                const u32 word = WordAt(rig.data, Rig::OUTPUT_OFFSET + draw * 256 + t * 4);
                CHECK(std::lround(std::bit_cast<float>(word) * 255.0f) == expected[draw][t]);
                ++checked;
            }
        }
    }
    CHECK(checked > SUBMISSIONS * DRAWS);
    const auto stats = rig.context.Stats();
    CHECK(stats.ops_failed == 0);
    CHECK(stats.ops_unsupported == 0);
}

TEST_CASE("NVN draw: replay cost of draws with large texture tables", "[.table-bench]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    using Rig = TextureTableRig;
    constexpr u32 DRAWS = 60;
    constexpr u32 FRAMES = 400;
    const u32 filled = GENERATE(0u, 30u);
    Rig rig(*vulkan);
    std::vector<u64> ids{0};
    for (u32 i = 0; i < Rig::TEXTURES; ++i) {
        ids.push_back(1000 + i);
    }
    for (u32 t = 0; t < Rig::TABLES; ++t) {
        for (u32 i = 0; i < filled; ++i) {
            const u32 handle = Rig::HandleOf(1 + (i + t) % Rig::TEXTURES);
            std::memcpy(rig.data + Rig::OffsetOf(t) + i * 21 * 8, &handle, sizeof(handle));
        }
    }
    std::vector<u64> list;
    Rig::Begin(list);
    Rig::Uniform(list, Rig::TABLE_SLOT, 0, Rig::TABLE_SIZE);
    for (u32 draw = 0; draw < DRAWS; ++draw) {
        rig.Draw(list, draw, {draw % 30 * 21, 0, 21});
    }
    PushEnd(list);
    const auto cause = [](Common::FrameStats::Cause which) {
        return Common::FrameStats::Detail::g_stall_ns[static_cast<size_t>(which)].load();
    };
    using Common::FrameStats::Cause;
    std::vector<u64> total;
    std::vector<u64> build;
    for (u32 frame = 1; frame <= FRAMES; ++frame) {
        const u64 draws = cause(Cause::ReplayDraw);
        const u64 descriptors = cause(Cause::BuildDescriptors);
        rig.Submit(frame, list, ids);
        total.push_back(cause(Cause::ReplayDraw) - draws);
        build.push_back(cause(Cause::BuildDescriptors) - descriptors);
    }
    CHECK(rig.context.Stats().ops_failed == 0);
    std::ranges::sort(total);
    std::ranges::sort(build);
    WARN(filled * Rig::TABLES << " handles; replay us per draw: median "
                              << total[FRAMES / 2] / 1000.0 / DRAWS << ", building descriptors "
                              << build[FRAMES / 2] / 1000.0 / DRAWS << "; fastest "
                              << total[0] / 1000.0 / DRAWS << ", " << build[0] / 1000.0 / DRAWS);
}

namespace Vulkan::Nvn {

struct DrawContextTest {
    static constexpr u32 STAGE = 0;
    static constexpr u32 SLOT = 3;

    explicit DrawContextTest(Context& context)
        : impl{*context.impl}, draw{impl.GetDrawContext(0)} {}

    void Bind(u64 address, u64 size) {
        draw.stages[STAGE].uniform[SLOT] = {address, size};
    }
    [[nodiscard]] bool Remember(u64 address, u64 size, size_t snapshot_index) {
        Pool* pool = nullptr;
        u64 offset = 0;
        if (!impl.ResolveBuffer(address, size, pool, offset) || pool->host == nullptr ||
            pool->pending.load()) {
            return false;
        }
        draw.uniform_cache[STAGE][SLOT] = {
            .ref = {.buffer = pool->Handle(), .offset = offset, .range = size, .pool = pool,
                    .pool_offset = offset},
            .pool_gen = impl.pool_generation.load(),
            .mapping_gen = impl.mkw_mapping_generation,
            .address = address,
            .binding_size = size,
            .snapshot_index = snapshot_index,
        };
        return true;
    }
    void Snapshot(VC::UniformSnapshot* snapshot) {
        draw.usnap.Reset(snapshot, 1);
    }
    void InlineWrite(u64 address, std::span<const u8> bytes) {
        draw.inline_updates.clear();
        if (!bytes.empty()) {
            draw.inline_updates.push_back(
                {.address = address, .size = static_cast<u32>(bytes.size()), .data = bytes.data()});
        }
        draw.inline_begin = address;
        draw.inline_end = address + bytes.size();
    }
    void PendingInline(u64 begin, u64 end) {
        impl.pending_inline = begin != end ? 1 : 0;
        impl.pending_inline_begin = begin;
        impl.pending_inline_end = end;
    }
    [[nodiscard]] bool ReadsWholeBlock() const {
        return draw.UniformBlockBytes(STAGE, SLOT) != nullptr;
    }
    [[nodiscard]] std::optional<u32> Old(u32 offset) const {
        return draw.ReadUniformWord(STAGE, SLOT, offset);
    }
    [[nodiscard]] u32 Differences(u64 size) const {
        DrawContext::UniformBlock block;
        u32 differences = 0;
        for (u32 offset = 0; offset < size + 16; offset += 2) {
            const VC::HandleRef ref{.source = VC::HandleSource::UniformBuffer,
                                    .slot = SLOT,
                                    .byte_offset = offset};
            differences += draw.ReadBlockWord(block, STAGE, ref) != Old(offset) ? 1 : 0;
        }
        return differences;
    }
    [[nodiscard]] PipelineCacheStats PipelineStats() const {
        return draw.resources.Cache().Stats();
    }
    [[nodiscard]] bool UpgradesStandin() const {
        return impl.standin_upgrades.active != nullptr;
    }

    Context::Impl& impl;
    DrawContext& draw;
};

}

TEST_CASE("NVN draw: a pipeline whose texture handle is in uniform memory is built ahead",
          "[nvn][pipeline-lookahead]") {
    const bool written_in_list = GENERATE(false, true);
    CAPTURE(written_in_list);
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    auto& disk_cache = Settings::values.use_disk_shader_cache;
    const bool previous = disk_cache.GetValue();
    SCOPE_EXIT { disk_cache.SetValue(previous); };
    disk_cache.SetValue(false);
    constexpr u64 OTHER_PROGRAM = VERTEX_PROGRAM + 1;
    constexpr u64 UNIFORM_VA = POOL_VA + 0x3000;
    constexpr u32 HANDLE_OFFSET = 0x20;
    constexpr u32 SAMPLER_ID = 1;
    constexpr u32 PLANE_HANDLE = 1 | (SAMPLER_ID << 20);
    constexpr u32 RECTANGLE_HANDLE = 2 | (SAMPLER_ID << 20);
    FakeMemory memory;
    u8* data = memory.Add(POOL_VA, 64_KiB);
    memory.Add(TEXTURE_POOL_VA, 1_MiB);
    const u32 stored = written_in_list ? RECTANGLE_HANDLE : PLANE_HANDLE;
    std::memcpy(data + 0x3000 + HANDLE_OFFSET, &stored, sizeof(stored));

    Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
    context.SetGuestMemory(&memory);
    context.CreatePool(
        {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
    context.CreatePool(
        {.serial = 2, .guest_address = TEXTURE_POOL_VA, .size = 1_MiB, .flags = 1u});
    VC::TextureDesc plane{};
    plane.target = static_cast<s32>(Vulkan::Nvn::TexTarget::Dim2D);
    plane.format = 0x25;
    plane.width = 16;
    plane.height = 16;
    plane.depth = 1;
    plane.levels = 1;
    plane.serial = 10;
    plane.pool_serial = 2;
    context.CreateTexture(plane);
    VC::TextureDesc rectangle = plane;
    rectangle.target = static_cast<s32>(Vulkan::Nvn::TexTarget::Rectangle);
    rectangle.serial = 11;
    rectangle.pool_offset = 64_KiB;
    context.CreateTexture(rectangle);
    VC::SamplerDesc sampler{};
    sampler.wrap_s = 7;
    sampler.wrap_t = 7;
    sampler.wrap_r = 7;
    sampler.serial = 20;
    context.CreateSampler(sampler);

    context.CreateProgram(MakeVertexProgram(VERTEX_PROGRAM, StoreProgram(0, 0x1337)));
    constexpr Inst TexBLz2D{{0x04087361, 0x28000006, 0x008e01ff, Sched}};
    const std::array<Inst, 8> samples{{AddImm(4, 255, 0x3f000000), AddImm(5, 255, 0x3f000000),
                                       MovCb(6, VC::FirstUniformBank, HANDLE_OFFSET), TexBLz2D,
                                       MovC0(2, 0x110), MovC0(3, 0x114), Stg(2, 8), Exit}};
    VC::ProgramDesc other = MakeVertexProgram(OTHER_PROGRAM, samples);
    other.code[0][2] |= 0x01;
    context.CreateProgram(std::move(other));

    std::vector<u64> list;
    VC::ClearTexturePayload clear{};
    clear.texture = {.serial = 10};
    clear.region = {0, 0, 0, 16, 16, 1};
    clear.layer_count = 1;
    const std::array<float, 4> color{1.0f, 0.0f, 0.0f, 1.0f};
    std::memcpy(clear.color, color.data(), sizeof(color));
    Push(list, VC::Op::ClearTexture, clear, {}, 0xF);
    Push(list, VC::Op::SetRenderTargets, VC::SetRenderTargetsPayload{0, 0});
    Push(list, VC::Op::SetRasterizerDiscard, VC::EnablePayload{.enable = 1});
    const auto draw = [&](u64 program, u64 output) {
        Push(list, VC::Op::BindProgram,
             VC::BindProgramPayload{.program_serial = program, .stages = 1});
        const VC::BufferRange range{output, 256};
        Push(list, VC::Op::BindStorageBuffers,
             VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
             {reinterpret_cast<const u8*>(&range), sizeof(range)});
        Push(list, VC::Op::Draw, VC::DrawPayload{.mode = 0, .count = 1, .instance_count = 1});
    };
    draw(VERTEX_PROGRAM, POOL_VA + 0x1000);
    const VC::BufferRange uniform{UNIFORM_VA, 256};
    Push(list, VC::Op::BindUniformBuffers,
         VC::BindBuffersPayload{.stage = 0, .first = 0, .count = 1},
         {reinterpret_cast<const u8*>(&uniform), sizeof(uniform)});
    if (written_in_list) {
        Push(list, VC::Op::UpdateUniformBuffer,
             VC::UpdateUniformBufferPayload{UNIFORM_VA + HANDLE_OFFSET, sizeof(PLANE_HANDLE)},
             {reinterpret_cast<const u8*>(&PLANE_HANDLE), sizeof(PLANE_HANDLE)});
    }
    draw(OTHER_PROGRAM, POOL_VA + 0x2000);
    PushEnd(list);
    VC::Submission submission =
        MakeSubmission(1, std::move(list), {VERTEX_PROGRAM, OTHER_PROGRAM, 10, 11, 20, 1, 2});
    submission.texture_pool_snapshot =
        VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 10, 11})};
    submission.sampler_pool_snapshot =
        VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
    context.Submit(std::move(submission));
    REQUIRE(context.Wait(1, 60s));

    CHECK(context.Stats().ops_failed == 0);
    CHECK(context.Stats().ops_unsupported == 0);
    CHECK(WordAt(data, 0x1000) == 0x1337);
    CHECK(WordAt(data, 0x2000) == F32_ONE);
    const auto stats = Vulkan::Nvn::DrawContextTest{context}.PipelineStats();
    CHECK(stats.prefetch_queued == 2);
    CHECK(stats.prefetch_used == 2);
    CHECK(stats.variants_retranslated == 0);
}

TEST_CASE("NVN smart BC: a context ends while a texture is moving to BC7",
          "[nvn][compute][standin-upgrade]") {
    auto vulkan = MakeHeadlessVulkan();
    if (!vulkan || vulkan->device->IsOptimalAstcSupported() ||
        !Vulkan::Nvn::BcGpuEncoder::Supported(*vulkan->device) ||
        !Vulkan::Nvn::BcGpuEncoder::SupportsBc7(*vulkan->device)) {
        SKIP("requires ASTC recompression with BC7");
    }
    constexpr u32 SIZE = 2048;
    constexpr u64 TEXTURE_SIZE = 4_MiB;
    constexpr u64 SAMPLE_PROGRAM = 304;
    constexpr u32 MOST_PRESENTS = 400;
    FakeMemory memory;
    memory.Add(POOL_VA, 64_KiB);
    u8* const texels = memory.Add(TEXTURE_POOL_VA, TEXTURE_SIZE);
    constexpr std::array<u8, 16> block{0xfc, 0xfd, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                       0x14, 0x14, 0x32, 0x32, 0x5a, 0x5a, 0xff, 0xff};
    for (u64 offset = 0; offset < TEXTURE_SIZE; offset += block.size()) {
        std::memcpy(texels + offset, block.data(), block.size());
    }
    bool upgrading = false;
    std::string state;
    {
        Vulkan::Nvn::Context context(*vulkan->device, vulkan->submit_mutex, nullptr, {});
        context.SetGuestMemory(&memory);
        context.CreatePool(
            {.serial = 1, .guest_address = POOL_VA, .size = 64_KiB, .flags = POOL_CPU_CACHED});
        context.CreatePool({.serial = 2,
                            .guest_address = TEXTURE_POOL_VA,
                            .size = TEXTURE_SIZE,
                            .flags = POOL_CPU_CACHED});
        VC::TextureDesc texture{};
        texture.target = 1;
        texture.format = 0x80;
        texture.width = texture.height = SIZE;
        texture.depth = texture.levels = 1;
        texture.serial = 10;
        texture.pool_serial = 2;
        context.CreateTexture(texture);
        VC::SamplerDesc sampler{};
        sampler.serial = 20;
        context.CreateSampler(sampler);
        context.CreateProgram(
            MakeProgram(SAMPLE_PROGRAM, SampleTextureRedProgram(), {.storage = 1, .textures = 1}));
        u64 seq = 0;
        for (u32 i = 0; i < MOST_PRESENTS && !upgrading; ++i) {
            std::vector<u64> list;
            BindCompute(list, SAMPLE_PROGRAM, POOL_VA + 0x1000, 16);
            const u64 handle = 1 | u64{1} << 20;
            Push(list, VC::Op::BindTextures,
                 VC::BindHandlesPayload{.stage = 5, .first = 0, .count = 1},
                 {reinterpret_cast<const u8*>(&handle), sizeof(handle)});
            Push(list, VC::Op::Dispatch, VC::DispatchPayload{.x = 4, .y = 1, .z = 1});
            PushEnd(list);
            VC::Submission submission =
                MakeSubmission(seq + 2, std::move(list), {SAMPLE_PROGRAM, 10, 20, 1, 2});
            submission.texture_pool_snapshot =
                VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 10})};
            submission.sampler_pool_snapshot =
                VC::IdSnapshot{std::make_shared<const std::vector<u64>>(std::vector<u64>{0, 20})};
            context.Present({.seq = ++seq, .queue = 0});
            context.Submit(std::move(submission));
            REQUIRE(context.Wait(++seq, 60s));
            upgrading = Vulkan::Nvn::DrawContextTest{context}.UpgradesStandin();
        }
        CHECK(context.Stats().ops_failed == 0);
        state = context.DescribeState();
    }
    if (!upgrading) {
        SKIP("no BC7 upgrade was running: " + state);
    }
    CHECK(vulkan->device->GetLogical().WaitIdle() == VK_SUCCESS);
}

TEST_CASE("NVN handle block reads: the same words as reading them one by one", "[nvn][compute]") {
    auto vulkan = MakeHeadlessVulkan({.nvn_hle = true});
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    ShadowRig rig(*vulkan);
    std::vector<u64> list;
    Dispatch(list, PROGRAM, STORAGE_VA, 4096, 1);
    rig.Run(1, std::move(list));
    if (!rig.Imported()) {
        SKIP("the pool is not imported on this device");
    }
    constexpr u64 OFFSET = 0x4000;
    constexpr u64 ADDRESS = POOL_VA + OFFSET;
    constexpr u64 SIZE = 0x100;
    constexpr size_t NONE = Vulkan::Nvn::UniformSnapshotView::npos;
    std::mt19937 random{0x48424C};
    for (u64 i = 0; i < 2 * SIZE; ++i) {
        rig.data[OFFSET + i] = static_cast<u8>(random());
    }
    Vulkan::Nvn::DrawContextTest test{rig.context};
    test.Snapshot(nullptr);
    test.InlineWrite(ADDRESS, {});
    test.Bind(ADDRESS, SIZE);
    REQUIRE(test.Remember(ADDRESS, SIZE, NONE));

    CHECK(test.ReadsWholeBlock());
    CHECK(test.Old(8) == WordAt(rig.data, OFFSET + 8));
    CHECK(test.Old(SIZE - 4).has_value());
    CHECK_FALSE(test.Old(SIZE - 2).has_value());
    CHECK_FALSE(test.Old(SIZE).has_value());
    CHECK(test.Differences(SIZE) == 0);

    test.Bind(ADDRESS + SIZE, SIZE);
    CHECK(test.Old(8) == WordAt(rig.data, OFFSET + SIZE + 8));
    CHECK(test.Differences(SIZE) == 0);
    test.Bind(ADDRESS, SIZE);

    const std::array<u8, 8> update{1, 2, 3, 4, 5, 6, 7, 8};
    test.InlineWrite(ADDRESS + 0x20, update);
    CHECK_FALSE(test.ReadsWholeBlock());
    CHECK(test.Old(0x20) == 0x04030201);
    CHECK(test.Differences(SIZE) == 0);
    test.InlineWrite(ADDRESS + SIZE, update);
    CHECK(test.ReadsWholeBlock());
    CHECK(test.Differences(SIZE) == 0);
    test.InlineWrite(ADDRESS, {});

    test.PendingInline(ADDRESS + SIZE - 4, ADDRESS + SIZE);
    CHECK_FALSE(test.ReadsWholeBlock());
    test.PendingInline(0, 0);

    const auto snapshot_of = [](u64 bytes) {
        VC::UniformSnapshot snapshot;
        snapshot.ranges.push_back({ADDRESS, ADDRESS + bytes, 0});
        snapshot.bytes.assign(bytes, 0x5A);
        return snapshot;
    };
    VC::UniformSnapshot half = snapshot_of(SIZE / 2);
    test.Snapshot(&half);
    REQUIRE(test.Remember(ADDRESS, SIZE, 0));
    CHECK_FALSE(test.ReadsWholeBlock());
    CHECK(test.Old(0) == 0x5A5A5A5A);
    CHECK(test.Old(SIZE / 2) == WordAt(rig.data, OFFSET + SIZE / 2));
    CHECK(test.Differences(SIZE) == 0);

    VC::UniformSnapshot whole = snapshot_of(SIZE);
    test.Snapshot(&whole);
    CHECK(test.ReadsWholeBlock());
    CHECK(test.Old(SIZE - 4) == 0x5A5A5A5A);
    CHECK(test.Differences(SIZE) == 0);
    test.Snapshot(nullptr);
}
