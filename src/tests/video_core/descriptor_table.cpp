// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <chrono>
#include <cstring>
#include <iostream>
#include <limits>
#include <random>
#include <catch2/catch_test_macros.hpp>
#include "video_core/texture_cache/descriptor_table.h"

namespace {
struct DescriptorMemory {
    std::array<std::array<u64, 128>, 2> banks{};

    const u8* GetPointer(GPUVAddr) const {
        return nullptr;
    }

    void ReadBlockUnsafe(GPUVAddr address, void* output, size_t size) const {
        const auto bank = (address - 0x1000) / 0x1000;
        const auto offset = (address - 0x1000) % 0x1000;
        std::memcpy(output, reinterpret_cast<const u8*>(banks[bank].data()) + offset, size);
    }
};
}

TEST_CASE("Descriptor invalidation matches eager refresh across mutations", "[descriptor_table]") {
    DescriptorMemory memory;
    VideoCommon::DescriptorTable<u64> table;
    REQUIRE(table.Synchronize(0x1000, 127));
    std::array<bool, 128> seen{};
    std::array<u64, 128> previous{};
    std::mt19937 random{0x5080};
    unsigned bank{};
    u32 limit = 127;
    for (unsigned i = 0; i < 40000; ++i) {
        switch (random() % 5) {
        case 0:
            table.Invalidate();
            seen.fill(false);
            break;
        case 1:
            memory.banks[random() % 2][random() % 128] = random();
            break;
        case 2: {
            const auto next_bank = random() % 2;
            const u32 next_limit = random() % 2 ? 63 : 127;
            const bool changed = next_bank != bank || next_limit != limit;
            REQUIRE(table.Synchronize(0x1000 + next_bank * 0x1000, next_limit) == changed);
            if (changed) {
                seen.fill(false);
            }
            bank = next_bank;
            limit = next_limit;
            break;
        }
        default: {
            const u32 index = random() % (limit + 1);
            const u64 expected = memory.banks[bank][index];
            const bool changed = !seen[index] || previous[index] != expected;
            const auto actual = table.Read(memory, index);
            REQUIRE(actual.first == expected);
            REQUIRE(actual.second == changed);
            seen[index] = true;
            previous[index] = expected;
        }
        }
    }
}

TEST_CASE("Repeated image deletion cannot reuse stale descriptor view IDs", "[descriptor_table]") {
    DescriptorMemory memory;
    std::array<VideoCommon::DescriptorTable<u64>, 5> channels;
    std::array<std::array<unsigned, 128>, 5> view_ids{};
    unsigned live_generation = 1;
    const auto visit = [&](size_t channel, u32 index) {
        if (channels[channel].Read(memory, index).second) {
            view_ids[channel][index] = live_generation;
        }
        return view_ids[channel][index];
    };
    for (size_t channel = 0; channel < channels.size(); ++channel) {
        REQUIRE(channels[channel].Synchronize(0x1000, 127));
        for (u32 index = 0; index < 128; ++index) {
            REQUIRE(visit(channel, index) == live_generation);
        }
    }
    for (unsigned generation = 0; generation < 32; ++generation) {
        ++live_generation;
        const u64 previous_generation = channels[0].binding_generation;
        for (unsigned deletion = 0; deletion < 50; ++deletion) {
            for (auto& table : channels) {
                table.Invalidate();
            }
        }
        for (size_t channel = 0; channel < channels.size(); ++channel) {
            REQUIRE(channels[channel].binding_generation != previous_generation);
            for (u32 index = 0; index < 128; ++index) {
                REQUIRE(visit(channel, index) == live_generation);
                REQUIRE_FALSE(channels[channel].Read(memory, index).second);
            }
        }
    }
}

TEST_CASE("Descriptor limits clear exposed slots after shrink and growth", "[descriptor_table]") {
    struct AddressMemory {
        const u8* GetPointer(GPUVAddr) const {
            return nullptr;
        }

        void ReadBlockUnsafe(GPUVAddr address, void* output, size_t size) const {
            std::memcpy(output, &address, size);
        }
    } memory;
    constexpr std::array<u32, 9> limits{0, 63, 64, 127, 128, 0x7ffff, 0x80000, 0x80001, 0x100000};
    for (const u32 limit : limits) {
        VideoCommon::DescriptorTable<u64> table;
        REQUIRE(table.Synchronize(0x1000, limit));
        CHECK(table.Read(memory, limit).second);
        CHECK_FALSE(table.Read(memory, limit).second);
        table.Refresh(0x1000, 0);
        table.Invalidate();
        CHECK(table.Read(memory, 0).second);
        CHECK_FALSE(table.Read(memory, 0).second);
        table.Refresh(0x1000, limit);
        CHECK(table.Read(memory, limit).second);
        CHECK_FALSE(table.Read(memory, limit).second);
        table.Invalidate();
        table.Invalidate();
        CHECK(table.Read(memory, limit).second);
        CHECK_FALSE(table.Read(memory, limit).second);
    }
    for (const u32 limit :
         {std::numeric_limits<u32>::max(), std::numeric_limits<u32>::max() - 0x1000}) {
        VideoCommon::DescriptorTable<u64> table;
        table.Refresh(0x1000, limit);
        CHECK(table.Read(memory, 0).second);
        table.Invalidate();
        CHECK(table.Read(memory, 0).second);
        CHECK_FALSE(table.Read(memory, 0).second);
    }
}

TEST_CASE("Kept descriptor bytes detect in-place edits across page boundaries",
          "[video_core][texture_cache][descriptor_snapshot][separate_texture_arrays]") {
    constexpr size_t page_size = Core::Memory::YUZU_PAGESIZE;
    constexpr GPUVAddr base = page_size - 2;
    struct Memory {
        std::array<u8, page_size * 2> bytes{};

        const u8* GetPointer(GPUVAddr addr) const { return bytes.data() + addr; }
        void ReadBlockUnsafe(GPUVAddr addr, void* target, size_t size) const {
            std::memcpy(target, GetPointer(addr), size);
        }
    } memory;
    VideoCommon::DescriptorTable<u32> table;
    table.Refresh(base, 4);
    REQUIRE(table.Read(memory, 0).second);
    REQUIRE(table.Read(memory, 1).second);
    REQUIRE(table.Read(memory, 3).second);
    VideoCommon::DescriptorTable<u32>::Snapshot snapshot;
    const auto capture = [&] {
        std::array indices{3U, 0U, 1U, 0U};
        table.CaptureSnapshot(indices, snapshot);
    };
    capture();
    REQUIRE(table.MatchesSnapshot(memory, snapshot));

    memory.bytes[base + 2 * sizeof(u32)] = 1;
    CHECK(table.MatchesSnapshot(memory, snapshot));
    memory.bytes[page_size] = 1;
    CHECK_FALSE(table.MatchesSnapshot(memory, snapshot));
    REQUIRE(table.Read(memory, 0).second);
    CHECK_FALSE(table.MatchesSnapshot(memory, snapshot));
    capture();
    CHECK(table.MatchesSnapshot(memory, snapshot));
    table.Retry(1);
    capture();
    CHECK_FALSE(table.MatchesSnapshot(memory, snapshot));
}

TEST_CASE("Descriptor invalidation CPU benchmark", "[.][cache_bench]") {
    DescriptorMemory memory;
    const auto measure = [&](bool deferred) {
        std::array<VideoCommon::DescriptorTable<u64>, 5> tables;
        for (auto& table : tables) {
            REQUIRE(table.Synchronize(0x1000, 127));
        }
        void (*volatile invalidate)(VideoCommon::DescriptorTable<u64>&) =
            deferred ? +[](VideoCommon::DescriptorTable<u64>& table) { table.Invalidate(); }
                     : +[](VideoCommon::DescriptorTable<u64>& table) {
                           std::ranges::fill(table.read_descriptors, 0);
                       };
        size_t changed{};
        const auto start = std::chrono::steady_clock::now();
        for (unsigned batch = 0; batch < 2000; ++batch) {
            for (unsigned deletion = 0; deletion < 50; ++deletion) {
                for (auto& table : tables) {
                    invalidate(table);
                }
            }
            for (auto& table : tables) {
                changed += table.Read(memory, 0).second;
            }
        }
        const auto ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count();
        REQUIRE(changed == 10000);
        return ms;
    };
    const double eager = measure(false);
    const double deferred = measure(true);
    std::cout << "Descriptor bitmap invalidation: eager=" << eager << " ms deferred=" << deferred
              << " ms (CPU only, not gameplay FPS)\n";
}


TEST_CASE("Descriptor reference refreshes page pointers after remapping",
          "[video_core][texture_cache][descriptor_snapshot]") {
    struct Entry {
        std::array<u64, 4> raw{};
        bool operator==(const Entry&) const = default;
    };
    struct RemappableMemory {
        std::array<Entry, 8> banks{};
        size_t id{1};
        u64 serial{1};

        const u8* GetPointer(GPUVAddr address) const {
            const size_t index = (address - 0x1000) / sizeof(Entry);
            return reinterpret_cast<const u8*>(&banks[index]);
        }
        void ReadBlockUnsafe(GPUVAddr address, void* output, size_t size) const {
            std::memcpy(output, GetPointer(address), size);
        }
        size_t GetID() const { return id; }
        u64 GetMapSerial() const { return serial; }
    } memory;
    const auto fill = [&](u64 base) {
        for (size_t i = 0; i < memory.banks.size(); ++i) {
            memory.banks[i].raw = {base + i, 0, 0, 0};
        }
    };
    fill(10);
    VideoCommon::DescriptorTable<Entry> table;
    REQUIRE(table.Synchronize(0x1000, 7));
    auto first = table.ReadReference(memory, 2, true);
    CHECK(first.second);
    CHECK(first.first.raw[0] == 12);
    CHECK_FALSE(table.ReadReference(memory, 2, true).second);
    memory.serial += 1;
    fill(80);
    auto remapped = table.ReadReference(memory, 2, true);
    CHECK(remapped.second);
    CHECK(remapped.first.raw[0] == 82);
    memory.id += 1;
    fill(1);
    CHECK(table.ReadReference(memory, 2, true).first.raw[0] == 3);

    VideoCommon::DescriptorTable<Entry>::Snapshot snapshot;
    std::array indices{2U};
    table.CaptureSnapshot(indices, snapshot);
    REQUIRE(snapshot.valid);
    CHECK(table.MatchesSnapshot(memory, snapshot));
    memory.serial += 1;
    fill(20);
    CHECK_FALSE(table.MatchesSnapshot(memory, snapshot));
    REQUIRE(table.ReadReference(memory, 2, true).second);
    table.CaptureSnapshot(indices, snapshot);
    REQUIRE(snapshot.valid);
    CHECK(table.MatchesSnapshot(memory, snapshot));
    memory.id += 1;
    fill(40);
    CHECK_FALSE(table.MatchesSnapshot(memory, snapshot));
    REQUIRE(table.ReadReference(memory, 2, true).second);
    table.CaptureSnapshot(indices, snapshot);
    REQUIRE(snapshot.valid);
    CHECK(table.MatchesSnapshot(memory, snapshot));
}

TEST_CASE("Descriptor host page cache follows mapping serial changes",
          "[descriptor_table]") {
    struct MappedMemory {
        std::array<std::array<u64, 16>, 2> banks{};
        mutable u64 serial{1};
        mutable u32 bank{0};
        mutable u32 lookups{};
        u64 HostPointerSerial() const {
            return serial;
        }
        const u8* GetPointer(GPUVAddr) const {
            ++lookups;
            return reinterpret_cast<const u8*>(banks[bank].data());
        }
        void ReadBlockUnsafe(GPUVAddr, void* output, size_t size) const {
            std::memset(output, 0, size);
        }
    } memory;
    memory.banks[0][0] = 0x1122334455667788ULL;
    memory.banks[1][0] = 0x99aabbccddeeff00ULL;
    VideoCommon::DescriptorTable<u64> table;
    REQUIRE(table.Synchronize(0x1000, 15));
    const auto first = table.Read(memory, 0);
    REQUIRE(first.first == 0x1122334455667788ULL);
    REQUIRE(first.second);
    REQUIRE(memory.lookups == 1);
    const auto repeat = table.Read(memory, 0);
    REQUIRE(repeat.first == 0x1122334455667788ULL);
    REQUIRE_FALSE(repeat.second);
    REQUIRE(memory.lookups == 1);
    table.Invalidate();
    const auto after_invalidate = table.Read(memory, 0);
    REQUIRE(after_invalidate.first == 0x1122334455667788ULL);
    REQUIRE(after_invalidate.second);
    REQUIRE(memory.lookups == 1);
    memory.bank = 1;
    memory.serial = 2;
    const auto after_remap = table.Read(memory, 0);
    REQUIRE(after_remap.first == 0x99aabbccddeeff00ULL);
    REQUIRE(after_remap.second);
    REQUIRE(memory.lookups == 2);
}
