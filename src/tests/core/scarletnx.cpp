// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <semaphore>
#include <span>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#else
#include <windows.h>
#endif

#if defined(__linux__) && defined(ARCHITECTURE_x86_64)
#include <elf.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/filter.h>
#include <linux/magic.h>
#include <linux/seccomp.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/sysmacros.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#elif defined(_WIN32) && defined(ARCHITECTURE_x86_64)
#include "core/arm/scarletnx/scarletnx_win64_store.h"
#endif

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "common/cpu_features.h"
#include "common/scope_exit.h"
#include "core/arm/scarletnx/scarletnx_api.h"
#include "core/arm/scarletnx/scarletnx_aot_profile.h"
#include "core/arm/scarletnx/scarletnx_dispatch_cache.h"
#include "core/arm/scarletnx/scarletnx_jit_budget.h"
#include "core/arm/scarletnx/scarletnx_process.h"
#include "core/arm/scarletnx/scarletnx_x64_store.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/device_memory.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_resource_limit.h"
#include "core/hle/kernel/k_thread.h"
#include "core/hle/kernel/kernel.h"
#include "core/memory.h"
#include "core/memory/page_tracker.h"
#include "tests/core/system_test_context.h"

#if defined(__linux__) && defined(ARCHITECTURE_x86_64)
extern "C" {
#include "common/cpu/recompiler/object/fresh_image.h"
int __real_snx_fresh_image_load(const SnxLinkOutput* linked, SnxFreshImage* image,
                              const SnxFreshTextBacking* backing);
int __wrap_snx_fresh_image_load(const SnxLinkOutput* linked, SnxFreshImage* image,
                              const SnxFreshTextBacking* backing);
int __real_mprotect(void* address, size_t size, int protection);
int __wrap_mprotect(void* address, size_t size, int protection);
void* __real_mmap(void* address, size_t size, int prot, int flags, int fd, off_t offset);
void* __wrap_mmap(void* address, size_t size, int prot, int flags, int fd, off_t offset);
}

namespace {

enum class ImageFaultKind { InvalidDescriptor, DeniedExec, DeniedFileMap, ObserveFileMap };
struct ImageFault {
    ImageFaultKind kind;
    uintptr_t injected_at{};
    ino_t inode{};
    bool read_only_unlinked{};
    bool no_writers{};
};

thread_local ImageFault* active_image_fault{};
thread_local bool protect_fresh_image{};
thread_local bool observe_file_map{};

struct ProtectionPause {
    void* address{};
    std::binary_semaphore entered{0};
    std::binary_semaphore proceed{0};
};
thread_local ProtectionPause* protection_pause{};

struct Mapping {
    unsigned long start, end, inode;
    dev_t device;
    std::string permissions;
};

std::vector<Mapping> ProcessMappings() {
    std::ifstream maps{"/proc/self/maps"};
    std::vector<Mapping> result;
    for (std::string line; std::getline(maps, line);) {
        unsigned long start, end, inode;
        unsigned major_id, minor_id;
        char permissions[5]{};
        if (std::sscanf(line.c_str(), "%lx-%lx %4s %*s %x:%x %lu", &start, &end, permissions,
                        &major_id, &minor_id, &inode) == 6) {
            result.push_back({start, end, inode, makedev(major_id, minor_id), permissions});
        }
    }
    return result;
}

std::string AnonymousMappingPermissions(uintptr_t address) {
    for (const auto& mapping : ProcessMappings()) {
        if (address >= mapping.start && address < mapping.end) {
            return mapping.inode == 0 ? mapping.permissions : "file-backed";
        }
    }
    return {};
}

}

int __wrap_mprotect(void* address, size_t size, int protection) {
    if (protect_fresh_image && protection == (PROT_READ | PROT_EXEC)) {
        active_image_fault->injected_at = reinterpret_cast<uintptr_t>(address);
        errno = EACCES;
        return -1;
    }
    const int result = __real_mprotect(address, size, protection);
    if (result == 0 && protection_pause && address == protection_pause->address) {
        protection_pause->entered.release();
        protection_pause->proceed.acquire();
    }
    return result;
}

void* __wrap_mmap(void* address, size_t size, int prot, int flags, int fd, off_t offset) {
    if (observe_file_map && fd >= 0 && (flags & MAP_FIXED)) {
        auto& observation = *active_image_fault;
        observation.injected_at = reinterpret_cast<uintptr_t>(address);
        struct stat text{};
        if (!fstat(fd, &text)) {
            observation.inode = text.st_ino;
            observation.read_only_unlinked = S_ISREG(text.st_mode) && !text.st_nlink &&
                                             (fcntl(fd, F_GETFL) & O_ACCMODE) == O_RDONLY;
            if (DIR* dir = opendir("/proc/self/fd")) {
                observation.no_writers = true;
                while (const auto* entry = readdir(dir)) {
                    char* end{};
                    const long candidate = std::strtol(entry->d_name, &end, 10);
                    struct stat other{};
                    if (end != entry->d_name && !*end && !fstat(static_cast<int>(candidate), &other) &&
                        other.st_dev == text.st_dev && other.st_ino == text.st_ino &&
                        (fcntl(static_cast<int>(candidate), F_GETFL) & O_ACCMODE) != O_RDONLY) {
                        observation.no_writers = false;
                    }
                }
                closedir(dir);
            }
        }
        if (observation.kind == ImageFaultKind::DeniedFileMap) {
            errno = EACCES;
            return MAP_FAILED;
        }
    }
    return __real_mmap(address, size, prot, flags, fd, offset);
}

int __wrap_snx_fresh_image_load(const SnxLinkOutput* linked, SnxFreshImage* image,
                              const SnxFreshTextBacking* backing) {
    if (!active_image_fault) {
        return __real_snx_fresh_image_load(linked, image, backing);
    }
    if (active_image_fault->kind == ImageFaultKind::DeniedExec) {
        protect_fresh_image = true;
        const int result = __real_snx_fresh_image_load(linked, image, backing);
        protect_fresh_image = false;
        return result;
    }
    if (active_image_fault->kind != ImageFaultKind::InvalidDescriptor) {
        observe_file_map = true;
        const int result = __real_snx_fresh_image_load(linked, image, backing);
        observe_file_map = false;
        return result;
    }

    const auto& layout = linked->fresh;
    if (layout.descriptor > linked->size || linked->size - layout.descriptor < sizeof(u32)) {
        return __real_snx_fresh_image_load(linked, image, backing);
    }
    std::memset(linked->data + layout.descriptor, 0, sizeof(u32));
    const int loaded = __real_snx_fresh_image_load(linked, image, backing);
    if (loaded == 0) {
        active_image_fault->injected_at = reinterpret_cast<uintptr_t>(image->base + layout.descriptor);
    }
    return loaded;
}

#endif

TEST_CASE("ScarletNX AOT profile reuses matching code and filters invalid entries", "[scarletnx][aot]") {
    const auto path = std::filesystem::temp_directory_path() /
                      ("scarletnx-aot-profile-" + std::to_string(
                           std::chrono::steady_clock::now().time_since_epoch().count()));
    SCOPE_EXIT { std::filesystem::remove(path); };
    {
        Core::ScarletNxAotProfile profile{path};
        profile.Record(0x1234, 4);
        profile.Record(0x1234, 4);
        profile.Record(0x1234, 3);
        profile.Record(0x1234, 4096);
        profile.Record(0x5678, 8);
    }
    {
        std::ofstream out{path, std::ios::app};
        out << "bad record\n1234 ffffffff\n";
    }
    {
        Core::ScarletNxAotProfile profile{path};
        CHECK(profile.Hints(0x1234, 0x10000, 16) == std::vector<u64>{0x10004});
        CHECK(profile.Hints(0x1234, 0x21000, 16) == std::vector<u64>{0x21004});
        CHECK(profile.Hints(0x1234, 0x20000, 4).empty());
        CHECK(profile.Hints(0x5678, 0x30000, 16) == std::vector<u64>{0x30008});
        CHECK(profile.Hints(0x9999, 0x10000, 16).empty());
        profile.Record(0x1234, 8);
        profile.Record(0x1234, 12);
        const auto batch = profile.Batch(0x1234, 0x10000, 16, 0x10008, 2,
                                         [](u64 pc) { return pc == 0x10004; });
        CHECK(batch == std::vector<u64>{0x10008, 0x1000c});
        CHECK(profile.Batch(0x1234, 0x10000, 16, 0x10008, 1,
                            [](u64) { return false; }) == std::vector<u64>{0x10008});
        CHECK(profile.Batch(0x9999, 0x10000, 16, 0x10008, 16,
                            [](u64) { return false; }) == std::vector<u64>{0x10008});
        CHECK(profile.Batch(0x1234, 0x10000, 16, 0x10008, 0,
                            [](u64) { return false; }).empty());
    }
}

TEST_CASE("ScarletNX JIT batches separate profiled entries", "[scarletnx][profile-batch]") {
    constexpr u64 Base = 0x10000;
    constexpr std::array<u32, 6> Code{0xd2800020, 0xd65f03c0, 0xd2800040,
                                      0xd65f03c0, 0xd2800060, 0xd65f03c0};
    constexpr std::array<u64, 3> Entries{Base + 8, Base, Base + 16};
    const snx_code_range range{Base, Code.data(), sizeof(Code)};
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);
    snx_recompiler_set_hook_direct_calls(compiler.get(), 1);
    std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> module{
        snx_recompile_from(compiler.get(), &range, 1, Entries.data(), Entries.size(), 128,
                           nullptr, nullptr),
        &snx_recompiled_free};
    INFO(snx_recompiler_error(compiler.get()));
    REQUIRE(module);
    for (const auto entry : Entries) {
        CHECK(snx_recompiled_function(module.get(), entry) != nullptr);
    }
    CHECK(snx_recompiled_invalidate(module.get(), Base, sizeof(u32), nullptr, nullptr) > 0);
    CHECK(snx_recompiled_function(module.get(), Base) == nullptr);
    CHECK(snx_recompiled_function(module.get(), Base + 8) != nullptr);
    CHECK(snx_recompiled_function(module.get(), Base + 16) != nullptr);
    std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> limited{
        snx_recompile_from(compiler.get(), &range, 1, Entries.data(), Entries.size(), 1,
                           nullptr, nullptr),
        &snx_recompiled_free};
    REQUIRE(limited);
    CHECK(snx_recompiled_function(limited.get(), Entries[0]) != nullptr);
    CHECK(snx_recompiled_function(limited.get(), Entries[1]) == nullptr);
    CHECK(snx_recompiled_function(limited.get(), Entries[2]) == nullptr);
}

TEST_CASE("ScarletNX AOT discovers and invalidates executable code", "[scarletnx][aot]") {
    constexpr u64 Entry = 0x10000;
    constexpr std::array<u32, 4> code{0x94000002, 0xd65f03c0, 0xd2800540, 0xd65f03c0};
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 2);
    snx_recompiler_set_hook_direct_calls(compiler.get(), 1);
    const snx_code_range range{Entry, code.data(), sizeof(code)};
    std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> module{
        snx_recompile_ranges(compiler.get(), &range, 1, &Entry, 1), &snx_recompiled_free};
    INFO(snx_recompiler_error(compiler.get()));
    REQUIRE(module);
    REQUIRE(snx_recompiled_function(module.get(), Entry));
    REQUIRE(snx_recompiled_function(module.get(), Entry + 8));
    RtAPI runtime{};
    snx_runtime_defaults(&runtime);
    runtime.svc = +[](CPU*, u32) {};
    runtime.undef = +[](CPU*, u64, u32) {};
    runtime.brk = runtime.undef;
    std::array<u8, 16> memory{};
    CPU cpu{};
    cpu.mem = memory.data();
    cpu.rt = &runtime;
    cpu.x[30] = Entry + 0x1000;
    REQUIRE(snx_recompiled_bind(module.get(), &cpu) == 0);
    snx_recompiled_call(module.get(), &cpu, Entry + 8);
    CHECK(cpu.x[0] == 42);
    CHECK(cpu.pc == Entry + 0x1000);
    CHECK(snx_recompiled_invalidate(module.get(), Entry, sizeof(code), nullptr, nullptr) > 0);
    CHECK_FALSE(snx_recompiled_function(module.get(), Entry));
    CHECK_FALSE(snx_recompiled_function(module.get(), Entry + 8));
}

TEST_CASE("ScarletNX AOT compiles separate units on multiple workers", "[scarletnx][aot]") {
    constexpr u64 Entry = 0x10000;
    constexpr std::size_t FunctionCount = 10000;
    std::vector<u32> code(FunctionCount * 2);
    std::vector<u64> hints(FunctionCount);
    for (std::size_t i = 0; i < FunctionCount; ++i) {
        code[2 * i] = 0xd2800540;
        code[2 * i + 1] = 0xd65f03c0;
        hints[i] = Entry + i * 8;
    }
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    std::unordered_set<std::thread::id> workers;
    snx_recompiler_set_jobs(compiler.get(), 2);
    snx_recompiler_set_progress(
        compiler.get(),
        +[](void* user, unsigned long long done, unsigned long long, unsigned long long,
            unsigned long long) {
            if (done) {
                static_cast<std::unordered_set<std::thread::id>*>(user)->insert(
                    std::this_thread::get_id());
            }
        },
        &workers);
    const snx_code_range range{Entry, code.data(), code.size() * sizeof(u32)};
    std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> module{
        snx_recompile_ranges(compiler.get(), &range, 1, hints.data(), hints.size()),
        &snx_recompiled_free};
    INFO(snx_recompiler_error(compiler.get()));
    REQUIRE(module);
    CHECK(snx_recompiled_functions(module.get()) == FunctionCount);
    CHECK(workers.size() == 2);
}

TEST_CASE("ScarletNX passes SVC arguments, guest CNTFRQ and confined fastmem", "[scarletnx]") {
    constexpr u64 Entry = 0x10000;
    constexpr u64 Stop = Entry + 0x1000;
    constexpr u64 Tick = 0x123456789abc;
    constexpr std::array<u32, 12> code{
        0xd53be001,
        0xd53be047,
        0xf9400402,
        0xf8656808,
        0x3dc00400,
        0x4c408c05,
        0xf8230004,
        0xc85f7c09,
        0xc80a7c09,
        0xd40008e1,
        0x91000400,
        0xd65f03c0,
    };
    struct Call {
        u64 pc{};
        u64 address{};
        u64 frequency{};
        u64 loaded{};
        u32 number{};
        bool exception{};
    };

    REQUIRE(snx_recompiler_abi() == SNX_ABI);
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);
    snx_recompiler_set_hook_direct_calls(compiler.get(), 1);
    REQUIRE(snx_recompiler_set_a64_target(compiler.get(), SNX_RECOMPILER_A64_MAX) == 0);
    const snx_code_range range{Entry, code.data(), sizeof(code)};
    std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> module{
        snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, code.size(), nullptr, nullptr),
        &snx_recompiled_free};
    INFO(snx_recompiler_error(compiler.get()));
    REQUIRE(module);
    REQUIRE(snx_recompiled_functions(module.get()) > 0);
#ifdef ARCHITECTURE_x86_64
    CHECK(snx_recompiled_x64_functions(module.get()) == snx_recompiled_functions(module.get()));
#endif

    RtAPI runtime{};
    snx_runtime_defaults(&runtime);
    runtime.ticks = +[] { return Tick; };
    runtime.svc = +[](CPU* cpu, u32 number) {
        *static_cast<Call*>(cpu->thread) = {cpu->pc, cpu->x[0], cpu->x[1], cpu->x[2], number};
        cpu->x[0] = 41;
    };
    runtime.undef = +[](CPU* cpu, u64, u32) { static_cast<Call*>(cpu->thread)->exception = true; };
    runtime.brk = runtime.undef;

    constexpr std::array<u64, 6> InitialMemory{29, 42, 13, 97, 101, 103};
    struct Access {
        u64 address;
        bool confined;
    };
    constexpr std::array accesses{
        Access{16, false},
        Access{0xabcd000000000010ULL, false},
        Access{Core::ScarletNxProcess::ArenaSize + 16, true},
        Access{Core::ScarletNxProcess::ArenaSize - 32, true},
    };
    for (const auto [address, confined] : accesses) {
        CAPTURE(address);
        alignas(16) auto memory = InitialMemory;
        Call call;
        CPU cpu{};
        cpu.mem = reinterpret_cast<u8*>(memory.data());
        cpu.rt = &runtime;
        cpu.thread = &call;
        cpu.cntfrq = Common::WallClock::Switch2CNTFRQ;
        cpu.fastmem_mask = SNX_FASTMEM_MASK;
        cpu.fastmem_limit = SNX_FASTMEM_LIMIT;
        cpu.fastmem_zero = 0;
        cpu.x[0] = address;
        cpu.x[3] = 3;
        cpu.x[5] = 8;
        cpu.x[30] = Stop;
        REQUIRE(snx_recompiled_bind(module.get(), &cpu) == 0);
        snx_recompiled_call(module.get(), &cpu, Entry);
        CHECK_FALSE(call.exception);
        CHECK(call.number == 0x47);
        CHECK(call.pc == Entry + 40);
        CHECK(call.address == address);
        CHECK(call.frequency == Common::WallClock::Switch2CNTFRQ);
        CHECK(call.loaded == InitialMemory[confined ? 0 : 3]);
        CHECK(cpu.x[8] == InitialMemory[confined ? 0 : 3]);
        CHECK(cpu.v[0].d[0] == InitialMemory[confined ? 0 : 4]);
        CHECK(cpu.v[0].d[1] == InitialMemory[confined ? 1 : 5]);
        CHECK(cpu.v[5].d[0] == InitialMemory[confined ? 0 : 2]);
        CHECK(cpu.v[5].d[1] == InitialMemory[confined ? 0 : 4]);
        if (!confined) {
            CHECK(cpu.v[6].d[0] == InitialMemory[3]);
            CHECK(cpu.v[6].d[1] == InitialMemory[5]);
        }
        const size_t atomic_index = confined ? 0 : 2;
        CHECK(cpu.x[4] == InitialMemory[atomic_index]);
        CHECK(memory[atomic_index] == InitialMemory[atomic_index] + 3);
        CHECK(cpu.x[9] == memory[atomic_index]);
        CHECK(cpu.x[10] == 0);
        CHECK(cpu.x[7] == Tick);
        CHECK(cpu.x[0] == 42);
        CHECK(cpu.pc == Stop);
    }

    REQUIRE(snx_recompiled_function(module.get(), Entry) != nullptr);
    CHECK(snx_recompiled_invalidate(module.get(), Entry, sizeof(u32), nullptr, nullptr) != 0);
    CHECK(snx_recompiled_function(module.get(), Entry) == nullptr);
}

TEST_CASE("ScarletNX matches Dynarmic's PAuth hints and authenticated returns", "[scarletnx][pauth]") {
    constexpr u64 Entry = 0x10000;
    constexpr u64 Return = Entry + 0x200;
    constexpr u32 UndefinedWord = 0x00001234;
    struct Variant {
        int target;
        u32 last;
        bool undefined = false;
    };
    constexpr std::array variants{
        Variant{SNX_RECOMPILER_A64_SWITCH, 0xd65f03c0},
        Variant{SNX_RECOMPILER_A64_MAX, 0xd65f0bff},
        Variant{SNX_RECOMPILER_A64_MAX, 0xd65f0fff},
        Variant{SNX_RECOMPILER_A64_SWITCH, 0xd65f0fff, true},
        Variant{SNX_RECOMPILER_A64_MAX, UndefinedWord, true},
    };
    struct Fault {
        u64 pc{};
        u32 word{};
    };

    RtAPI runtime{};
    snx_runtime_defaults(&runtime);
    runtime.svc = +[](CPU*, u32) {};
    runtime.undef = +[](CPU* cpu, u64 pc, u32 word) {
        *static_cast<Fault*>(cpu->thread) = {pc, word};
    };
    runtime.brk = runtime.undef;

    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);

    for (const auto [target, last, undefined] : variants) {
        CAPTURE(target, last);
        const std::array<u32, 5> code{
            0xd503237f,
            0xaa1e03e0,
            0xd50323ff,
            0xaa1e03e1,
            last,
        };
        REQUIRE(snx_recompiler_set_a64_target(compiler.get(), target) == 0);
        const snx_code_range range{Entry, code.data(), sizeof(code)};
        std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> module{
            snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, code.size(), nullptr, nullptr),
            &snx_recompiled_free};
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);

        Fault fault;
        CPU cpu{};
        cpu.rt = &runtime;
        cpu.thread = &fault;
        cpu.x[30] = Return;
        cpu.x[31] = 0x7000;
        REQUIRE(snx_recompiled_bind(module.get(), &cpu) == 0);
        snx_recompiled_call(module.get(), &cpu, Entry);
        CHECK(cpu.x[0] == Return);
        CHECK(cpu.x[1] == Return);
        CHECK(cpu.x[30] == Return);
        CHECK(cpu.x[31] == 0x7000);
        if (undefined) {
            CHECK(fault.pc == Entry + 4 * (code.size() - 1));
            CHECK(fault.word == last);
            CHECK(cpu.pc == fault.pc);
        } else {
            CHECK(fault.pc == 0);
            CHECK(cpu.pc == Return);
        }
    }
}

TEST_CASE("ScarletNX keeps valid register PAuth operations as identities", "[scarletnx][pauth]") {
    constexpr u64 Entry = 0x10000;
    constexpr u64 Return = Entry + 0x200;
    constexpr u64 Pointer = 0xa5ff0000fedcba98;
    constexpr u32 PacibSp = 0xdac107fe;
    constexpr u32 RetX29 = 0xd65f03a0;
    constexpr std::array code{
        PacibSp,
        0xaa1e03e0u,
        0xdac117feu,
        0xaa1e03e1u,
        0xdac127feu,
        0xdac137feu,
        0xdac12bfeu,
        0xdac13bfeu,
        0xaa1e03e2u,
        0xdac143feu,
        0xdac147feu,
        RetX29,
    };
    struct Fault {
        u64 pc{};
        u32 word{};
    };
    RtAPI runtime{};
    snx_runtime_defaults(&runtime);
    runtime.svc = +[](CPU*, u32) {};
    runtime.undef = +[](CPU* cpu, u64 pc, u32 word) {
        *static_cast<Fault*>(cpu->thread) = {pc, word};
    };
    runtime.brk = runtime.undef;
    using Module = std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)>;
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);

    CPU cpu{};
    Fault fault{};
    const auto run = [&](int target, std::span<const u32> words) {
        REQUIRE(snx_recompiler_set_a64_target(compiler.get(), target) == 0);
        const snx_code_range range{Entry, words.data(), words.size_bytes()};
        Module module{snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, words.size(),
                                         nullptr, nullptr),
                      &snx_recompiled_free};
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);
        cpu = {};
        fault = {};
        cpu.rt = &runtime;
        cpu.thread = &fault;
        cpu.x[29] = Return;
        cpu.x[30] = Pointer;
        cpu.x[31] = 0x7000;
        set_nzcv(&cpu, 0xa);
        REQUIRE(snx_recompiled_bind(module.get(), &cpu) == 0);
        snx_recompiled_call(module.get(), &cpu, Entry);
    };

    run(SNX_RECOMPILER_A64_MAX, code);
    CHECK(fault.pc == 0);
    CHECK(cpu.pc == Return);
    CHECK(cpu.x[0] == Pointer);
    CHECK(cpu.x[1] == Pointer);
    CHECK(cpu.x[2] == Pointer);
    CHECK(cpu.x[30] == Pointer);
    CHECK(cpu.x[31] == 0x7000);
    CHECK(get_nzcv(&cpu) == 0xa0000000);

    const auto expect_undefined = [&](int target, u32 word) {
        CAPTURE(target, word);
        const std::array rejected{word, RetX29};
        run(target, rejected);
        CHECK(fault.pc == Entry);
        CHECK(fault.word == word);
        CHECK(cpu.pc == Entry);
    };
    expect_undefined(SNX_RECOMPILER_A64_SWITCH, PacibSp);
    expect_undefined(SNX_RECOMPILER_A64_MAX, 0xdac127de);
    expect_undefined(SNX_RECOMPILER_A64_MAX, 0xdac143de);
}

TEST_CASE("ScarletNX PACGA matches the Dynarmic identity model", "[scarletnx][pauth]") {
    constexpr u64 Entry = 0x10000;
    constexpr u64 Return = Entry + 0x200;
    constexpr u64 Pointer = 0xfedcba9876543210;
    constexpr u64 Modifier = 0x12345678a5a5a5a5;
    constexpr u64 Stack = 0x0f0f0f0fdeadbee0;
    constexpr u32 Observed = 0x9ad13262;
    constexpr u32 Ret = 0xd65f03c0;
    constexpr std::array code{
        Observed,
        0x9adf3263u,
        0x9ad133e4u,
        0x9adf327fu,
        Ret,
    };
    struct Fault {
        u64 pc{};
        u32 word{};
    };
    RtAPI runtime{};
    snx_runtime_defaults(&runtime);
    runtime.svc = +[](CPU*, u32) {};
    runtime.undef = +[](CPU* cpu, u64 pc, u32 word) {
        *static_cast<Fault*>(cpu->thread) = {pc, word};
    };
    runtime.brk = runtime.undef;
    using Module = std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)>;
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);

    CPU cpu{};
    Fault fault{};
    const auto run = [&](int target, std::span<const u32> words) {
        REQUIRE(snx_recompiler_set_a64_target(compiler.get(), target) == 0);
        const snx_code_range range{Entry, words.data(), words.size_bytes()};
        Module module{snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, words.size(),
                                         nullptr, nullptr),
                      &snx_recompiled_free};
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);
        cpu = {};
        fault = {};
        cpu.rt = &runtime;
        cpu.thread = &fault;
        cpu.x[17] = Modifier;
        cpu.x[19] = Pointer;
        cpu.x[30] = Return;
        cpu.x[31] = Stack;
        set_nzcv(&cpu, 0xa);
        REQUIRE(snx_recompiled_bind(module.get(), &cpu) == 0);
        snx_recompiled_call(module.get(), &cpu, Entry);
    };

    run(SNX_RECOMPILER_A64_MAX, code);
    CHECK(fault.pc == 0);
    CHECK(cpu.pc == Return);
    CHECK(cpu.x[2] == 0xece8ece000000000);
    CHECK(cpu.x[3] == 0xf1d3b59700000000);
    CHECK(cpu.x[4] == 0x1234567800000000);
    CHECK(cpu.x[17] == Modifier);
    CHECK(cpu.x[19] == Pointer);
    CHECK(cpu.x[31] == Stack);
    CHECK(get_nzcv(&cpu) == 0xa0000000);

    const auto expect_undefined = [&](int target, u32 word) {
        CAPTURE(target, word);
        const std::array rejected{word, Ret};
        run(target, rejected);
        CHECK(fault.pc == Entry);
        CHECK(fault.word == word);
        CHECK(cpu.pc == Entry);
    };
    expect_undefined(SNX_RECOMPILER_A64_SWITCH, Observed);
    expect_undefined(SNX_RECOMPILER_A64_MAX, 0x9ad13662);
}

TEST_CASE("ScarletNX decodes x86-64 cached stores", "[scarletnx][fastmem]") {
    using Core::ScarletNxX64::DecodeStore;
    using Core::ScarletNxX64::Store;
    constexpr u64 Arena = 0x100000000ULL;
    std::array<u64, 16> regs{};
    regs[4] = Arena + 0x1000;
    regs[12] = Arena + 0x1000;
    regs[1] = 0x20;
    Store store;
    const auto decode = [&](std::initializer_list<u8> bytes, u64 fault) {
        std::array<u8, 16> buffer{};
        std::copy(bytes.begin(), bytes.end(), buffer.begin());
        return DecodeStore(buffer.data(), regs, Arena, fault, 4096, store);
    };

    REQUIRE(decode({0x4d, 0x89, 0x04, 0x0c}, 0x1020));
    CHECK(store.address == 0x1020);
    CHECK(store.size == 8);
    CHECK(store.length == 4);
    CHECK(store.source == Store::Source::Register);
    CHECK(store.index == 8);

    REQUIRE(decode({0xf3, 0x41, 0x0f, 0x7f, 0x44, 0x0c, 0xf0}, 0x1010));
    CHECK(store.size == 16);
    CHECK(store.length == 7);
    CHECK(store.source == Store::Source::Xmm);
    CHECK(store.index == 0);

    REQUIRE(decode({0x66, 0x0f, 0xd6, 0x04, 0x0c}, 0x1020));
    CHECK(store.size == 8);
    CHECK(store.length == 5);
    CHECK(store.source == Store::Source::Xmm);

    REQUIRE(decode({0x0f, 0x29, 0x04, 0x0c}, 0x1020));
    CHECK(store.size == 16);
    CHECK(store.source == Store::Source::Xmm);
    CHECK(store.index == 0);

    REQUIRE(decode({0x0f, 0x2b, 0x0c, 0x0c}, 0x1020));
    CHECK(store.size == 16);
    CHECK(store.source == Store::Source::Xmm);
    CHECK(store.index == 1);

    REQUIRE(decode({0x0f, 0x13, 0x44, 0x0c, 0xf0}, 0x1010));
    CHECK(store.size == 8);
    CHECK(store.length == 5);
    CHECK(store.source_offset == 0);

    REQUIRE(decode({0x0f, 0x17, 0x44, 0x0c, 0xf0}, 0x1010));
    CHECK(store.size == 8);
    CHECK(store.source_offset == 8);

    REQUIRE(decode({0x66, 0x0f, 0xe7, 0x44, 0x0c, 0xf0}, 0x1010));
    CHECK(store.size == 16);
    CHECK(store.length == 6);

    REQUIRE(decode({0x48, 0x0f, 0xc3, 0x04, 0x0c}, 0x1020));
    CHECK(store.size == 8);
    CHECK(store.length == 5);
    CHECK(store.source == Store::Source::Register);
    CHECK(store.index == 0);

    REQUIRE(decode({0x48, 0xc7, 0x04, 0x0c, 0x78, 0x56, 0x34, 0x12}, 0x1020));
    CHECK(store.size == 8);
    CHECK(store.length == 8);
    CHECK(store.source == Store::Source::Immediate);
    CHECK(store.immediate == std::array<u8, 8>{0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0});

    REQUIRE(decode({0x48, 0xc7, 0x04, 0x0c, 0xff, 0xff, 0xff, 0xff}, 0x1020));
    CHECK(store.immediate == std::array<u8, 8>{0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff});

    REQUIRE(decode({0x66, 0xc7, 0x04, 0x0c, 0x34, 0x12}, 0x1020));
    CHECK(store.size == 2);
    CHECK(store.length == 6);
    CHECK(store.immediate[0] == 0x34);
    CHECK(store.immediate[1] == 0x12);

    REQUIRE(decode({0xc6, 0x04, 0x0c, 0x7f}, 0x1020));
    CHECK(store.size == 1);
    CHECK(store.length == 4);
    CHECK(store.immediate[0] == 0x7f);

    CHECK_FALSE(decode({0x48, 0x89, 0x05, 0, 0, 0, 0}, 0x1020));
    CHECK_FALSE(decode({0x4d, 0x89, 0x04, 0x0c}, 0x1024));
    CHECK_FALSE(decode({0x88, 0x20}, 0x1000));
    CHECK_FALSE(decode({0xc7, 0x0c, 0x0c, 0, 0, 0, 0}, 0x1020));
    regs[4] = Arena + 0xff8;
    CHECK_FALSE(decode({0x0f, 0x29, 0x04, 0x0c}, 0xff8));
}

TEST_CASE("ScarletNX classifies host faults before selecting a retry", "[scarletnx][fastmem]") {
    using Access = Core::ScarletNxAccess;
    CHECK(Core::X86PageAccess(0x5) == Access::Read);
    CHECK(Core::X86PageAccess(0x7) == Access::Write);
    CHECK(Core::X86PageAccess(0x15) == Access::Execute);
    CHECK(Core::Arm64PageAccess(0x9200000f) == Access::Read);
    CHECK(Core::Arm64PageAccess(0x9200004f) == Access::Write);
    CHECK(Core::Arm64PageAccess(0x8200000f) == Access::Execute);
    CHECK(Core::Arm64PageAccess(0) == Access::Unknown);

    std::array<u8, 32> frame{1, 0, 0, 0, 16};
    CHECK(Core::LinuxArm64PageAccess(frame) == Access::Unknown);
    constexpr std::array<u8, 16> esr{1, 0x52, 0x53, 0x45, 16, 0, 0, 0, 0x4f, 0, 0, 0x92};
    std::copy(esr.begin(), esr.end(), frame.begin() + 16);
    CHECK(Core::LinuxArm64PageAccess(frame) == Access::Write);
    CHECK(Core::LinuxArm64PageAccess(std::span{frame}.first(31)) == Access::Unknown);
    for (const u8 size : {0, 8, 17, 48}) {
        frame[4] = size;
        CHECK(Core::LinuxArm64PageAccess(frame) == Access::Unknown);
    }
}

TEST_CASE("ScarletNX only retries data protection faults on cached backing", "[scarletnx][fastmem]") {
    using Core::ScarletNxFault;
    using Core::ScarletNxFaultAction;

    const ScarletNxFault read{
        .address = 0x21000,
        .host_pc = 0x10000,
        .access = Core::ScarletNxAccess::Read,
        .exception = 1,
        .protection_fault = true,
        .page_type = Common::PageType::RasterizerCachedMemory,
        .backing = 0x100000,
    };
    CHECK(read.SelectAction({}) == ScarletNxFaultAction::ReadCache);
    CHECK(read.SelectAction(read) == ScarletNxFaultAction::RetryAlreadyRequested);

    auto fault = read;
    fault.access = Core::ScarletNxAccess::Write;
    CHECK(fault.SelectAction(read) == ScarletNxFaultAction::InvalidateCache);
    CHECK(fault.SelectAction(fault) == ScarletNxFaultAction::RetryAlreadyRequested);

    fault = read;
    ++fault.host_pc;
    CHECK(fault.SelectAction(read) == ScarletNxFaultAction::ReadCache);

    fault = read;
    fault.page_type = Common::PageType::Memory;
    CHECK(fault.SelectAction({}) == ScarletNxFaultAction::NotCachedBacking);
    fault.page_type = Common::PageType::Unmapped;
    CHECK(fault.SelectAction({}) == ScarletNxFaultAction::NotCachedBacking);
    fault = read;
    fault.backing = 0;
    CHECK(fault.SelectAction({}) == ScarletNxFaultAction::NotCachedBacking);

    fault = read;
    fault.protection_fault = false;
    CHECK(fault.SelectAction({}) == ScarletNxFaultAction::NotDataProtectionFault);
    fault = read;
    fault.access = Core::ScarletNxAccess::Execute;
    CHECK(fault.SelectAction({}) == ScarletNxFaultAction::NotDataProtectionFault);
    fault = read;
    fault.access = Core::ScarletNxAccess::Unknown;
    CHECK(fault.SelectAction({}) == ScarletNxFaultAction::NotDataProtectionFault);
}

#if defined(__linux__) && defined(ARCHITECTURE_x86_64)
TEST_CASE("Fastmem fault classification waits for a protection transition",
          "[scarletnx][fastmem][page_tracker]") {
    using namespace std::chrono_literals;
    constexpr u64 Address = 0x40000000;
    constexpr size_t Page = Core::Memory::YUZU_PAGESIZE;
    ScopedSystemTestContext environment;
    Core::System system;
    system.Initialize();
    auto& kernel = system.Kernel();
    Kernel::KThread bootstrap{kernel};
    REQUIRE(Kernel::KThread::InitializeDummyThread(system, &bootstrap, nullptr).IsSuccess());
    kernel.SetCurrentEmuThread(&bootstrap);
    kernel.Initialize();
    SCOPE_EXIT {
        system.CoreTiming().ClearPendingEvents();
        kernel.Shutdown();
        kernel.SetCurrentEmuThread(nullptr);
        kernel.UnregisterKernelObject(&bootstrap);
    };
    Kernel::KProcess process{kernel};
    Kernel::KAutoObject::Create(&process);
    SCOPE_EXIT { kernel.UnregisterKernelObject(&process); };
    auto& process_table = process.GetPageTable();
    auto& memory = process.GetMemory();
    REQUIRE(process_table.Initialize(Kernel::Svc::CreateProcessFlag::AddressSpace64Bit, false,
                                     false, false, Kernel::KMemoryManager::Pool::Application,
                                     0x8000000, 0x1000, &kernel.GetSystemSystemResource(),
                                     kernel.GetSystemResourceLimit(), memory, 0).IsSuccess());
    SCOPE_EXIT { process_table.Finalize(); };
    Kernel::Svc::CreateProcessParameter parameters{};
    parameters.flags = Kernel::Svc::CreateProcessFlag::AddressSpace64Bit;
    REQUIRE(process.Initialize(kernel, parameters, kernel.GetSystemResourceLimit(), false).IsSuccess());
    SCOPE_EXIT { process.GetResourceLimit()->Close(kernel); };
    memory.SetCurrentPageTable(process);
    const bool tracker_enabled = GENERATE(false, true);
    if (tracker_enabled) {
        memory.EnablePageTracker();
    }
    auto& buffer = system.DeviceMemory().buffer;
    REQUIRE(buffer.VirtualBasePointer());
    auto& table = process_table.GetImpl();
    table.fastmem_arena = buffer.VirtualBasePointer();
    buffer.Map(Address, 0, Page, Common::MemoryPermission::Read | Common::MemoryPermission::Write,
               false);
    auto& entry = table.entries.GetAndFault(Address >> Core::Memory::YUZU_PAGEBITS);
    entry.Store(false, Common::PageType::Memory, 1,
                reinterpret_cast<uintptr_t>(buffer.BackingBasePointer()) - Address);
    SCOPE_EXIT {
        entry.Store(false, Common::PageType::Unmapped, 1, 0);
        buffer.Unmap(Address, Page, false);
        table.fastmem_arena = nullptr;
    };
    const u64 tracker = tracker_enabled ? memory.PageTracker().Register(Address, Page, false) : 0;
    REQUIRE((!tracker_enabled || tracker != 0));
    SCOPE_EXIT {
        if (tracker) {
            memory.PageTracker().Unregister(tracker);
        }
    };

    ProtectionPause pause{.address = buffer.VirtualBasePointer() + Address};
    std::thread writer{[&] {
        protection_pause = &pause;
        memory.RasterizerMarkRegionCached(Address, Page, true);
        protection_pause = nullptr;
    }};
    const bool paused = pause.entered.try_acquire_for(5s);
    if (!paused) {
        pause.proceed.release();
        writer.join();
    }
    REQUIRE(paused);
    CHECK(entry.Type() == Common::PageType::Memory);
    std::binary_semaphore started{0}, finished{0};
    u64 observed{};
    std::thread reader{[&] {
        started.release();
        observed = memory.ReadFastmemPageEntry(table, Address >> Core::Memory::YUZU_PAGEBITS);
        finished.release();
    }};
    started.acquire();
    const bool returned_while_protecting = finished.try_acquire_for(50ms);
    pause.proceed.release();
    writer.join();
    reader.join();
    CHECK_FALSE(returned_while_protecting);
    CHECK(entry.Type() == Common::PageType::RasterizerCachedMemory);
    const auto raw = std::bit_cast<Common::PageTable::PageEntryData::Data>(observed);
    CHECK(static_cast<Common::PageType>(raw.type) == Common::PageType::RasterizerCachedMemory);
    const Core::ScarletNxFault fault{
        .access = Core::ScarletNxAccess::Write,
        .exception = 1,
        .protection_fault = true,
        .page_type = static_cast<Common::PageType>(raw.type),
        .backing = Common::PageTable::PageEntryData::ExtractPointer(raw, true),
    };
    CHECK(fault.SelectAction({}) == Core::ScarletNxFaultAction::InvalidateCache);
}
#endif

TEST_CASE("ScarletNX dispatch cache reloads positive slots and rejects invalidation epochs",
          "[scarletnx][dispatch-cache]") {
    using Core::ScarletNxDispatchCache;
    constexpr u64 Entry = 0x10000;
    constexpr u64 Collision = Entry + 256 * sizeof(u32);
    constexpr u64 Missing = Collision + 256 * sizeof(u32);
    constexpr u64 Failed = Missing + 256 * sizeof(u32);
    using Module = std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)>;
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);
    snx_recompiler_set_hook_direct_calls(compiler.get(), 1);
    REQUIRE(snx_recompiler_set_optimization(compiler.get(), '0') == 0);
    const auto compile = [&](u64 pc, u32 immediate) {
        const std::array<u32, 2> code{0xd2800000 | (immediate << 5), 0xd65f03c0};
        const snx_code_range range{pc, code.data(), sizeof(code)};
        Module module{snx_recompile_from(compiler.get(), &range, 1, &pc, 1, code.size(), nullptr,
                                         nullptr),
                      &snx_recompiled_free};
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);
        return module;
    };
    const auto first = compile(Entry, 1);
    const auto second = compile(Entry, 2);
    const auto third = compile(Entry, 3);
    const auto colliding = compile(Collision, 4);

    ScarletNxDispatchCache cache;
    snx_recompiled* published = first.get();
    u64 generation = 0;
    unsigned locked = 0;
    unsigned reloaded = 0;
    u64 generation_delta_on_reload = 0;
    const auto lookup = [&](u64 pc) {
        return cache.Lookup(
            pc, [&] { return generation; },
            [&](const snx_recompiled* module, u64 address) {
                ++reloaded;
                const auto entry = snx_recompiled_function(module, address);
                generation += generation_delta_on_reload;
                return entry;
            },
            [&](u64 address, u64& locked_generation) -> ScarletNxDispatchCache::Function {
                ++locked;
                if (!ScarletNxDispatchCache::IsStable(generation)) {
                    ++generation;
                    published = third.get();
                }
                locked_generation = generation;
                if (address == Entry || address == Collision) {
                    auto* module = address == Entry ? published : colliding.get();
                    if (const auto entry = snx_recompiled_function(module, address)) {
                        return {module, entry, false};
                    }
                }
                return {.failed = address == Failed};
            });
    };

    REQUIRE(lookup(Entry).module == first.get());
    CHECK(lookup(Entry).entry == snx_recompiled_function(first.get(), Entry));
    CHECK(locked == 1);
    CHECK(reloaded == 1);
    CHECK(lookup(Missing).entry == nullptr);
    CHECK(lookup(Missing).entry == nullptr);
    CHECK(lookup(Failed).failed);
    CHECK(lookup(Failed).failed);
    CHECK(lookup(Entry).module == first.get());
    CHECK(locked == 5);

    CHECK(lookup(Collision).module == colliding.get());
    CHECK(lookup(Collision).module == colliding.get());
    CHECK(lookup(Entry).module == first.get());
    CHECK(locked == 7);

    REQUIRE(snx_recompiled_invalidate(first.get(), Entry, sizeof(u32), nullptr, nullptr) == 1);
    CHECK(lookup(Entry).entry == nullptr);
    CHECK(locked == 8);
    generation = 2;
    published = second.get();
    CHECK(lookup(Entry).module == second.get());
    CHECK(locked == 9);

    generation_delta_on_reload = 1;
    CHECK(lookup(Entry).module == third.get());
    generation_delta_on_reload = 0;
    CHECK(generation == 4);
    CHECK(locked == 10);
    CHECK(lookup(Entry).module == third.get());
    CHECK(locked == 10);

    const auto reads_before = reloaded;
    generation = 5;
    CHECK(lookup(Entry).module == third.get());
    CHECK(generation == 6);
    CHECK(locked == 11);
    CHECK(reloaded == reads_before);

    generation_delta_on_reload = 2;
    published = second.get();
    CHECK(lookup(Entry).module == second.get());
    generation_delta_on_reload = 0;
    CHECK(generation == 8);
    CHECK(locked == 12);
    CHECK(lookup(Entry).module == second.get());
    CHECK(locked == 12);

    REQUIRE_FALSE(cache.HasNvnCache());
    cache.EnableNvnCache();
    REQUIRE(cache.HasNvnCache());
    CHECK(lookup(Entry).module == second.get());
    CHECK(lookup(Collision).module == colliding.get());
    cache.EnableNvnCache();
    CHECK(lookup(Entry).module == second.get());
    CHECK(locked == 14);
    generation = 10;
    published = third.get();
    CHECK(lookup(Entry).module == third.get());
    CHECK(locked == 15);
    REQUIRE(snx_recompiled_invalidate(third.get(), Entry, sizeof(u32), nullptr, nullptr) == 1);
    CHECK(lookup(Entry).entry == nullptr);
    CHECK(locked == 16);
}

TEST_CASE("ScarletNX clears only the requested shared dispatch range",
          "[scarletnx][dispatch-cache]") {
    Core::ScarletNxSharedDispatch table;
    constexpr u64 Base = 0x40000;
    REQUIRE(table.Initialize(Base, Base + 0x40));
    const auto first = reinterpret_cast<Core::ScarletNxSharedDispatch::GuestFn>(0x1000);
    const auto second = reinterpret_cast<Core::ScarletNxSharedDispatch::GuestFn>(0x2000);
    table.Publish(Base, first);
    table.Publish(Base + 0x10, second);
    table.ClearRange(Base + 1, Base + 2);
    RtAPI rt{};
    snx_runtime_defaults(&rt);
    rt.miss = +[](CPU* cpu, u64) {
        cpu->pc = cpu->x[30];
    };
    CPU cpu{};
    cpu.rt = &rt;
    table.Bind(cpu);
    CHECK(snx_lookup(&cpu, Base) == rt.miss);
    CHECK(snx_lookup(&cpu, Base + 0x10) == second);
    table.Publish(Base, first);
    table.ClearRange(Base + 0x10, Base + 0x14);
    CHECK(snx_lookup(&cpu, Base) == first);
    CHECK(snx_lookup(&cpu, Base + 0x10) == rt.miss);
}

TEST_CASE("ScarletNX separate recompilers compile concurrently",
          "[scarletnx][parallel]") {
    constexpr size_t CompilerCount = 4;
    constexpr size_t ModuleCount = 4;
    constexpr u64 Base = 0x20000;
    constexpr u64 Return = Base + 0x10000;
    std::atomic<bool> passed{true};
    std::vector<std::thread> workers;
    workers.reserve(CompilerCount);
    for (size_t compiler_index = 0; compiler_index < CompilerCount; ++compiler_index) {
        workers.emplace_back([&, compiler_index] {
            std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
                snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
            if (!compiler) {
                passed.store(false);
                return;
            }
            snx_recompiler_set_jobs(compiler.get(), 1);
            snx_recompiler_set_hook_direct_calls(compiler.get(), 1);
            snx_recompiler_set_local_links(compiler.get(), 1);
            RtAPI runtime{};
            snx_runtime_defaults(&runtime);
            runtime.svc = +[](CPU*, u32) {};
            runtime.undef = +[](CPU* cpu, u64, u32) {
                cpu->x[0] = 0;
            };
            runtime.brk = runtime.undef;
            for (size_t module_index = 0; module_index < ModuleCount; ++module_index) {
                const u32 value = static_cast<u32>(compiler_index * ModuleCount + module_index + 1);
                const u64 entry = Base + value * 0x20;
                const std::array<u32, 2> code{0xd2800000 | (value << 5), 0xd65f03c0};
                const snx_code_range range{entry, code.data(), sizeof(code)};
                std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> module{
                    snx_recompile_from(compiler.get(), &range, 1, &entry, 1, code.size(), nullptr,
                                       nullptr),
                    &snx_recompiled_free};
                if (!module) {
                    passed.store(false);
                    return;
                }
                CPU cpu{};
                cpu.rt = &runtime;
                cpu.x[30] = Return;
                if (snx_recompiled_bind(module.get(), &cpu) != 0) {
                    passed.store(false);
                    return;
                }
                snx_recompiled_call(module.get(), &cpu, entry);
                if (cpu.x[0] != value || cpu.pc != Return) {
                    passed.store(false);
                    return;
                }
            }
        });
    }
    for (auto& worker : workers) {
        worker.join();
    }
    CHECK(passed.load());
}

TEST_CASE("ScarletNX partial invalidation keeps unaffected dispatch entries",
          "[scarletnx][dispatch-cache]") {
    constexpr u64 Entry = 0x10000;
    constexpr u64 Other = Entry + 0x40;
    constexpr u64 Return = Entry + 0x1000;
    std::array<u32, 2 + 16 + 2> code{};
    code[0] = 0xd2800020;
    code[1] = 0xd65f03c0;
    code[18] = 0xd2800040;
    code[19] = 0xd65f03c0;
    const snx_code_range range{Entry, code.data(), code.size() * sizeof(u32)};
    const std::array<u64, 2> hints{Entry, Other};
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);
    snx_recompiler_set_hook_direct_calls(compiler.get(), 1);
    snx_recompiler_set_optimization(compiler.get(), '0');
    std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> module{
        snx_recompile_from(compiler.get(), &range, 1, hints.data(), hints.size(), code.size(),
                           nullptr, nullptr),
        &snx_recompiled_free};
    INFO(snx_recompiler_error(compiler.get()));
    REQUIRE(module);
    REQUIRE(snx_recompiled_function(module.get(), Entry));
    REQUIRE(snx_recompiled_function(module.get(), Other));

    Core::ScarletNxSharedDispatch table;
    REQUIRE(table.Initialize(Entry, Other + 8));
    table.PublishModule(module.get());
    RtAPI runtime{};
    snx_runtime_defaults(&runtime);
    runtime.svc = +[](CPU*, u32) {};
    runtime.undef = +[](CPU* cpu, u64, u32) {
        cpu->x[0] = 0;
    };
    runtime.brk = runtime.undef;
    CPU cpu{};
    cpu.rt = &runtime;
    cpu.x[30] = Return;
    table.Bind(cpu);
    CHECK(snx_lookup(&cpu, Entry) == snx_recompiled_function(module.get(), Entry));
    CHECK(snx_lookup(&cpu, Other) == snx_recompiled_function(module.get(), Other));

    const auto retired = snx_recompiled_invalidate(
        module.get(), Other, sizeof(u32),
        [](void* context, u64 start, u64 end) {
            static_cast<Core::ScarletNxSharedDispatch*>(context)->ClearRange(start, end);
        },
        &table);
    CHECK(retired == 1);
    table.PublishModule(module.get());
    CHECK(snx_lookup(&cpu, Entry) == snx_recompiled_function(module.get(), Entry));
    CHECK(snx_lookup(&cpu, Other) == runtime.miss);
    snx_lookup(&cpu, Entry)(&cpu, Entry);
    CHECK(cpu.x[0] == 1);
    CHECK(cpu.pc == Return);
}

TEST_CASE("ScarletNX shares NVN entries across modules and drops invalidated windows",
          "[scarletnx][dispatch-cache]") {
    Core::ScarletNxSharedDispatch table;
    constexpr u64 entry = 0x40000;
    constexpr u64 callee = entry + 0x20000;
    CHECK_FALSE(table.Initialize(entry, entry));
    CHECK_FALSE(table.Initialize(entry, entry + 3));
    CHECK_FALSE(table.Initialize(entry, entry + (1ULL << 32)));
    REQUIRE(table.Initialize(entry, callee + 0x1000));
    REQUIRE_FALSE(table.Contains(entry - 4));
    REQUIRE_FALSE(table.Contains(entry + 1));
    REQUIRE_FALSE(table.Contains(callee + 0x1000));

    using Module = std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)>;
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);
    snx_recompiler_set_hook_direct_calls(compiler.get(), 1);
    snx_recompiler_set_local_links(compiler.get(), 1);
    const auto compile = [&](u64 pc, std::span<const u32> words) {
        const snx_code_range range{pc, words.data(), words.size_bytes()};
        Module module{
            snx_recompile_from(compiler.get(), &range, 1, &pc, 1, words.size(), nullptr, nullptr),
            &snx_recompiled_free};
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);
        table.Publish(pc, snx_recompiled_function(module.get(), pc));
        return module;
    };
    constexpr std::array<u32, 5> caller_code{
        0xaa1e03e9,
        0xd63f0040,
        0x91000400,
        0xaa0903fe,
        0xd65f03c0,
    };
    constexpr std::array<u32, 2> target_code{0xd2800540, 0xd65f03c0};
    const auto caller = compile(entry, caller_code);
    const auto target = compile(callee, target_code);

    RtAPI rt{};
    snx_runtime_defaults(&rt);
    rt.miss = +[](CPU* cpu, u64) {
        cpu->x[0] = 0;
        cpu->pc = cpu->x[30];
    };
    CPU cpu{};
    cpu.rt = &rt;
    cpu.x[2] = callee;
    cpu.x[30] = 0x123000;
    table.Bind(cpu);
    REQUIRE(snx_lookup(&cpu, entry) != rt.miss);
    REQUIRE(snx_lookup(&cpu, callee) != rt.miss);
    CHECK(snx_lookup(&cpu, callee + 0x1000) == rt.miss);
    snx_lookup(&cpu, entry)(&cpu, entry);
    CHECK(cpu.x[0] == 43);
    table.ClearWindow(callee, callee + 0x20000);
    CHECK(snx_lookup(&cpu, callee) == rt.miss);
    CHECK(snx_lookup(&cpu, entry) != rt.miss);
    snx_lookup(&cpu, entry)(&cpu, entry);
    CHECK(cpu.x[0] == 1);
    table.ClearWindow(0, callee);
    CHECK(snx_lookup(&cpu, entry) == rt.miss);
}

TEST_CASE("ScarletNX links direct calls within a batch and retires a changed callee",
          "[scarletnx][local-links]") {
    constexpr u64 entry = 0x104000;
    constexpr u64 callee = entry + 20;
    constexpr u64 return_pc = 0x1240000;
    constexpr std::array<u32, 7> code{
        0xaa1e03e9,
        0x94000004,
        0x91000400,
        0xaa0903fe,
        0xd65f03c0,
        0x91000800,
        0xd65f03c0,
    };
    const snx_code_range range{entry, code.data(), sizeof(code)};
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);
    snx_recompiler_set_hook_direct_calls(compiler.get(), 1);
    const bool linked = GENERATE(false, true);
    snx_recompiler_set_local_links(compiler.get(), linked);
    using Module = std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)>;
    const auto compile = [&] {
        Module module{
            snx_recompile_from(compiler.get(), &range, 1, &entry, 1, code.size(), nullptr, nullptr),
            &snx_recompiled_free};
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);
        return module;
    };
    const auto module = compile();
    const auto caller = snx_recompiled_function(module.get(), entry);
    REQUIRE(caller);
    REQUIRE(snx_recompiled_function(module.get(), callee));

    RtAPI rt{};
    snx_runtime_defaults(&rt);
    rt.miss = +[](CPU* cpu, u64) {
        ++cpu->x[1];
        cpu->pc = cpu->x[30];
    };
    CPU cpu{};
    cpu.rt = &rt;
    cpu.x[30] = return_pc;
    caller(&cpu, entry);
    CHECK(cpu.pc == return_pc);
    CHECK(cpu.x[0] == (linked ? 3 : 1));
    CHECK(cpu.x[1] == (linked ? 0 : 1));

    Core::ScarletNxSharedDispatch table;
    REQUIRE(table.Initialize(entry, entry + 0x1000));
    table.Bind(cpu);
    table.PublishModule(module.get());
    REQUIRE(snx_lookup(&cpu, entry) == caller);
    REQUIRE(snx_lookup(&cpu, callee) == snx_recompiled_function(module.get(), callee));
    const auto other = compile();
    table.PublishModule(other.get());
    CHECK(snx_lookup(&cpu, entry) == caller);
    cpu.x[0] = 0;
    caller(&cpu, entry);
    CHECK(cpu.x[0] == 3);

    REQUIRE(snx_recompiled_invalidate(module.get(), callee, sizeof(u32), nullptr, nullptr) == 1);
    table.ClearWindow(entry, entry + 0x1000);
    table.PublishModule(module.get());
    REQUIRE(snx_lookup(&cpu, callee) == rt.miss);
    REQUIRE(snx_lookup(&cpu, entry) == caller);
    cpu.x[0] = 7;
    caller(&cpu, entry);
    if (linked) {
        CHECK(cpu.pc == callee);
        CHECK(cpu.x[0] == 7);
    } else {
        CHECK(cpu.pc == return_pc);
        CHECK(cpu.x[0] == 8);
    }
    table.PublishModule(other.get());
    CHECK(snx_lookup(&cpu, callee) == snx_recompiled_function(other.get(), callee));
}

TEST_CASE("ScarletNX requires fastmem without reactive flushing", "[scarletnx][cpu-backend]") {
    using Core::ScarletNxProcess;
    CHECK(ScarletNxProcess::MemoryModeFallback(false, false) == "requires fastmem");
    CHECK(ScarletNxProcess::MemoryModeFallback(false, true) == "requires fastmem");
    CHECK(ScarletNxProcess::MemoryModeFallback(true, true) == "requires Reactive Flushing disabled");
    CHECK(ScarletNxProcess::MemoryModeFallback(true, false).empty());
}

TEST_CASE("ScarletNX accepts only bounded decimal JIT budgets", "[scarletnx][jit-budget]") {
    using Core::ParseScarletNxJitBudget;
    CHECK(ParseScarletNxJitBudget(nullptr) == 2048);
    CHECK(ParseScarletNxJitBudget("2048") == 2048);
    CHECK(ParseScarletNxJitBudget("4096") == 4096);
    CHECK(ParseScarletNxJitBudget("8192") == 8192);
    for (const char* value : {"", "0", "2047", "8193", "99999999999999999999999", " 8192",
                              "8192 ", "+8192", "-8192", "8192x", "0x2000"}) {
        CAPTURE(value);
        CHECK_FALSE(ParseScarletNxJitBudget(value).has_value());
    }
}

TEST_CASE("ScarletNX batches an additional direct callee at a larger JIT budget",
          "[scarletnx][jit-budget]") {
    constexpr u64 Entry = 0x10000;
    constexpr size_t CallIndex = Core::ScarletNxDefaultJitBudget - 1;
    constexpr size_t CalleeIndex = CallIndex + 2;
    constexpr u64 Callee = Entry + CalleeIndex * sizeof(u32);
    std::vector<u32> code(CalleeIndex + 1, 0xd503201f);
    code[CallIndex] = 0x94000002;
    code[CallIndex + 1] = code[CalleeIndex] = 0xd65f03c0;
    const snx_code_range range{Entry, code.data(), code.size() * sizeof(u32)};

    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);
    snx_recompiler_set_hook_direct_calls(compiler.get(), 1);
    REQUIRE(snx_recompiler_set_optimization(compiler.get(), '0') == 0);

    for (const auto budget : {Core::ScarletNxDefaultJitBudget, Core::ScarletNxMaxJitBudget}) {
        CAPTURE(budget);
        const std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> module{
            snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, budget, nullptr, nullptr),
            &snx_recompiled_free};
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);
        CHECK(snx_recompiled_function(module.get(), Entry) != nullptr);
        CHECK((snx_recompiled_function(module.get(), Callee) != nullptr) ==
              (budget == Core::ScarletNxMaxJitBudget));
    }
}

TEST_CASE("ScarletNX profiles cold compilation and native cache reuse", "[scarletnx][profile]") {
    struct Counter {
        u64 calls{};
        u64 successes{};
        u64 ns{};
        u64 bytes{};
    };
    using Counters = std::array<Counter, SNX_PROFILE_STAGE_COUNT>;
    Counters counters{};
    const auto profile = +[](void* context, snx_profile_stage stage, uint64_t ns, uint64_t bytes,
                             int success) {
        auto& counter = (*static_cast<Counters*>(context))[stage];
        ++counter.calls;
        counter.successes += success != 0;
        counter.ns += ns;
        counter.bytes += bytes;
    };

#ifdef _WIN32
    const auto pid = GetCurrentProcessId();
#else
    const auto pid = getpid();
#endif
    const auto cache_path =
        std::filesystem::temp_directory_path() / ("scarletnx-profile-" + std::to_string(pid));
    REQUIRE(std::filesystem::create_directory(cache_path));
    SCOPE_EXIT {
        std::error_code error;
        std::filesystem::remove_all(cache_path, error);
    };
    const auto cache_utf8 = cache_path.u8string();
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);
    REQUIRE(snx_recompiler_set_optimization(compiler.get(), '0') == 0);
    REQUIRE(snx_recompiler_set_cache(compiler.get(),
                                     reinterpret_cast<const char*>(cache_utf8.c_str())) == 0);
    snx_recompiler_set_profile(compiler.get(), profile, &counters);

    constexpr u64 Entry = 0x10000;
    constexpr std::array<u32, 2> code{0xd2800540, 0xd65f03c0};
    const snx_code_range range{Entry, code.data(), sizeof(code)};
    const auto compile = [&] {
        const std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> module{
            snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, code.size(), nullptr, nullptr),
            &snx_recompiled_free};
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);
        RtAPI runtime{};
        snx_runtime_defaults(&runtime);
        runtime.svc = +[](CPU*, u32) {};
        runtime.undef = +[](CPU* cpu, u64, u32) { cpu->x[0] = 0; };
        runtime.brk = runtime.undef;
        CPU cpu{};
        cpu.rt = &runtime;
        cpu.x[30] = Entry + 0x1000;
        REQUIRE(snx_recompiled_bind(module.get(), &cpu) == 0);
        snx_recompiled_call(module.get(), &cpu, Entry);
        CHECK(cpu.x[0] == 42);
        CHECK(cpu.pc == cpu.x[30]);
    };

    compile();
    for (const auto stage : {SNX_PROFILE_DISCOVERY, SNX_PROFILE_NATIVE_UNITS,
                             SNX_PROFILE_NATIVE_METADATA, SNX_PROFILE_IMAGE_LOAD,
#ifdef __linux__
                             SNX_PROFILE_LINK, SNX_PROFILE_IMAGE_WRITE, SNX_PROFILE_DLOPEN,
#endif
                             SNX_PROFILE_CACHE_WRITE}) {
        CAPTURE(stage);
        CHECK(counters[stage].calls == 1);
        CHECK(counters[stage].successes == 1);
    }
    CHECK(counters[SNX_PROFILE_CACHE_LOOKUP].calls == 1);
    CHECK(counters[SNX_PROFILE_CACHE_LOOKUP].successes == 0);
    CHECK(counters[SNX_PROFILE_CACHE_READ].calls == 1);
    CHECK(counters[SNX_PROFILE_CACHE_READ].bytes == 0);
    CHECK(counters[SNX_PROFILE_CACHE_IMAGE_LOAD].calls == 0);
    const auto module_bytes = counters[SNX_PROFILE_CACHE_WRITE].bytes;
    REQUIRE(module_bytes > 0);
#ifdef _WIN32
    CHECK(counters[SNX_PROFILE_IMAGE_WRITE].calls == 0);
    CHECK(counters[SNX_PROFILE_DLOPEN].calls == 0);
#else
    CHECK(counters[SNX_PROFILE_IMAGE_WRITE].bytes == module_bytes);
#endif

    counters = {};
    compile();
    for (const auto stage : {SNX_PROFILE_DISCOVERY, SNX_PROFILE_CACHE_LOOKUP,
                             SNX_PROFILE_CACHE_READ,
#ifdef __linux__
                             SNX_PROFILE_IMAGE_WRITE, SNX_PROFILE_DLOPEN,
#endif
                             SNX_PROFILE_CACHE_IMAGE_LOAD}) {
        CAPTURE(stage);
        CHECK(counters[stage].calls == 1);
        CHECK(counters[stage].successes == 1);
    }
    for (const auto stage : {SNX_PROFILE_NATIVE_UNITS, SNX_PROFILE_NATIVE_METADATA,
                             SNX_PROFILE_LINK, SNX_PROFILE_IMAGE_LOAD, SNX_PROFILE_CACHE_WRITE}) {
        CAPTURE(stage);
        CHECK(counters[stage].calls == 0);
    }
    CHECK(counters[SNX_PROFILE_CACHE_READ].bytes == module_bytes);
#ifdef _WIN32
    CHECK(counters[SNX_PROFILE_IMAGE_WRITE].calls == 0);
    CHECK(counters[SNX_PROFILE_DLOPEN].calls == 0);
#else
    CHECK(counters[SNX_PROFILE_IMAGE_WRITE].bytes == module_bytes);
#endif
    CHECK(counters[SNX_PROFILE_CACHE_LOOKUP].ns >=
          counters[SNX_PROFILE_CACHE_READ].ns + counters[SNX_PROFILE_CACHE_IMAGE_LOAD].ns);
    CHECK(counters[SNX_PROFILE_CACHE_IMAGE_LOAD].ns >=
          counters[SNX_PROFILE_IMAGE_WRITE].ns + counters[SNX_PROFILE_DLOPEN].ns);

    REQUIRE(snx_recompiler_set_cache(compiler.get(), nullptr) == 0);
    counters = {};
    compile();
    compile();
    CHECK(counters[SNX_PROFILE_CACHE_LOOKUP].calls == 0);
    CHECK(counters[SNX_PROFILE_CACHE_READ].calls == 0);
    CHECK(counters[SNX_PROFILE_CACHE_WRITE].calls == 0);
    CHECK(counters[SNX_PROFILE_NATIVE_UNITS].successes == 2);

    counters = {};
    snx_recompiler_set_profile(compiler.get(), nullptr, nullptr);
    compile();
    for (const auto& counter : counters) {
        CHECK(counter.calls == 0);
    }
}

#if defined(__linux__) && defined(ARCHITECTURE_x86_64)
TEST_CASE("ScarletNX fresh image validates relocations and finalizes distinct R/RX/RW mappings",
          "[scarletnx][inprocess]") {
    constexpr size_t Page = 4096;
    constexpr size_t Reloc = 8;
    std::array<unsigned char, 2 * Page + 16> bytes{};
    SnxLinkOutput linked{
        .data = bytes.data(),
        .size = bytes.size(),
        .fresh = {
            .r_size = 64,
            .rx_offset = Page,
            .rx_size = 16,
            .rw_offset = 2 * Page,
            .rw_file_size = 16,
            .rw_mem_size = Page + 16,
            .rw_reloc_size = 16,
            .rela_offset = Reloc,
            .rela_count = 1,
            .descriptor = 2 * Page + 8,
        },
    };
    const Elf64_Rela relative{2 * Page, ELF64_R_INFO(0, R_X86_64_RELATIVE), Page};
    const auto write = [&](const Elf64_Rela& rela) {
        std::memcpy(bytes.data() + Reloc, &rela, sizeof(rela));
    };
    struct ResidentImage {
        SnxFreshImage value{};
        ~ResidentImage() {
            snx_fresh_image_unload(&value);
        }
    };
    ResidentImage trial;
    for (const Elf64_Rela invalid : {
             Elf64_Rela{2 * Page, ELF64_R_INFO(1, R_X86_64_RELATIVE), Page},
             Elf64_Rela{2 * Page, ELF64_R_INFO(0, R_X86_64_64), Page},
             Elf64_Rela{Page, relative.r_info, Page},
             Elf64_Rela{2 * Page + 1, relative.r_info, Page},
             Elf64_Rela{2 * Page + 16, relative.r_info, Page},
             Elf64_Rela{2 * Page, relative.r_info, -1},
             Elf64_Rela{2 * Page, relative.r_info, Page + 16},
         }) {
        write(invalid);
        CHECK(snx_fresh_image_load(&linked, &trial.value, nullptr) == -1);
        CHECK(trial.value.base == nullptr);
        CHECK(trial.value.size == 0);
    }
    write(relative);
    auto bad = linked;
    bad.fresh.rx_offset = 0;
    CHECK(snx_fresh_image_load(&bad, &trial.value, nullptr) == -1);
    bad = linked;
    bad.fresh.rw_mem_size = SIZE_MAX;
    CHECK(snx_fresh_image_load(&bad, &trial.value, nullptr) == -1);
    bad = linked;
    bad.fresh.rela_count = SIZE_MAX;
    CHECK(snx_fresh_image_load(&bad, &trial.value, nullptr) == -1);
    bad = linked;
    bad.fresh.descriptor = Page;
    CHECK(snx_fresh_image_load(&bad, &trial.value, nullptr) == -1);

    bool file_attempted = false;
    const SnxFreshTextBacking invalid_backing{
        .directory = nullptr,
        .profile = +[](void* context, int, uint64_t, size_t, int) {
            *static_cast<bool*>(context) = true;
        },
        .context = &file_attempted,
    };
    CHECK(snx_fresh_image_load(&bad, &trial.value, &invalid_backing) == -1);
    CHECK_FALSE(file_attempted);

    std::array<ResidentImage, 128> residents;
    std::unordered_set<uintptr_t> bases;
    for (auto& [image] : residents) {
        REQUIRE(snx_fresh_image_load(&linked, &image, nullptr) == 0);
        CHECK(bases.insert(reinterpret_cast<uintptr_t>(image.base)).second);
    }
    auto& image = residents.front().value;
    const auto base = reinterpret_cast<uintptr_t>(image.base);
    CHECK(AnonymousMappingPermissions(base) == "r--p");
    CHECK(AnonymousMappingPermissions(base + Page) == "r-xp");
    CHECK(AnonymousMappingPermissions(base + 2 * Page) == "rw-p");
    CHECK(snx_fresh_image_load(&linked, &image, nullptr) == -1);
    uintptr_t relocated{};
    std::memcpy(&relocated, image.base + 2 * Page, sizeof(relocated));
    CHECK(relocated == base + Page);
    CHECK(image.base[3 * Page + 15] == 0);
    snx_fresh_image_unload(&image);
    CHECK(AnonymousMappingPermissions(base + Page).empty());
}

TEST_CASE("ScarletNX fresh deltas match cached dlopen dispatch and outlive retirement",
          "[scarletnx][inprocess]") {
    auto cache_path = (std::filesystem::temp_directory_path() / "scarletnx-loader-XXXXXX").string();
    const auto cleanup = [](const char* path) {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    };
    const std::unique_ptr<const char, decltype(cleanup)> cache{mkdtemp(cache_path.data()), cleanup};
    REQUIRE(cache);
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);
    snx_recompiler_set_hook_direct_calls(compiler.get(), 1);
    snx_recompiler_set_inprocess_delta_loader(compiler.get(), 1);
    REQUIRE(snx_recompiler_set_optimization(compiler.get(), '0') == 0);
    REQUIRE(snx_recompiler_set_cache(compiler.get(), cache.get()) == 0);

    using StageCounts = std::array<unsigned, SNX_PROFILE_STAGE_COUNT>;
    StageCounts calls{}, successes{};
    std::array counts{&calls, &successes};
    snx_recompiler_set_profile(
        compiler.get(),
        +[](void* context, snx_profile_stage stage, uint64_t, uint64_t, int success) {
            const auto& count = *static_cast<const std::array<StageCounts*, 2>*>(context);
            ++(*count[0])[stage];
            (*count[1])[stage] += success != 0;
        },
        &counts);

    constexpr u64 Entry = 0x10000;
    constexpr u64 Return = Entry + 0x1000;
    using Module = std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)>;
    const auto compile = [&](u32 value) {
        const std::array<u32, 2> code{0xd2800000 | (value << 5), 0xd65f03c0};
        const snx_code_range range{Entry, code.data(), sizeof(code)};
        Module module{snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, code.size(), nullptr,
                                         nullptr),
                      &snx_recompiled_free};
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);
        return module;
    };
    auto first = compile(41);
    const auto second = compile(42);
    REQUIRE(calls[SNX_PROFILE_INPROCESS_LOAD] == 2);
    REQUIRE(successes[SNX_PROFILE_INPROCESS_LOAD] == 2);
    CHECK(successes[SNX_PROFILE_INPROCESS_MAP] == 2);
    CHECK(successes[SNX_PROFILE_INPROCESS_DESCRIPTOR] == 2);
    CHECK(calls[SNX_PROFILE_DLOPEN] == 0);
    CHECK(successes[SNX_PROFILE_CACHE_WRITE] == 2);
    const auto cached = compile(41);
    CHECK(calls[SNX_PROFILE_INPROCESS_LOAD] == 2);
    CHECK(successes[SNX_PROFILE_CACHE_LOOKUP] == 1);
    CHECK(successes[SNX_PROFILE_CACHE_IMAGE_LOAD] == 1);
    CHECK(successes[SNX_PROFILE_DLOPEN] == 1);

    const auto entry = [&](const Module& module) { return snx_recompiled_function(module.get(), Entry); };
    REQUIRE(entry(first) != nullptr);
    CHECK(entry(first) != entry(second));
    CHECK(entry(first) != entry(cached));
    const auto first_code = reinterpret_cast<uintptr_t>(entry(first));
    CHECK(AnonymousMappingPermissions(first_code) == "r-xp");
    CHECK(AnonymousMappingPermissions(reinterpret_cast<uintptr_t>(entry(cached))) == "file-backed");

    RtAPI runtime{};
    snx_runtime_defaults(&runtime);
    runtime.svc = +[](CPU*, u32) {};
    runtime.undef = +[](CPU* cpu, u64, u32) { cpu->x[0] = 0; };
    runtime.brk = runtime.undef;
    const auto check_value = [&](const Module& module, u64 expected) {
        u64 lo{}, hi{};
        snx_recompiled_range(module.get(), &lo, &hi);
        CHECK(lo == Entry);
        CHECK(hi == Entry + 2 * sizeof(u32));
        CPU cpu{};
        cpu.rt = &runtime;
        cpu.x[30] = Return;
        REQUIRE(snx_recompiled_bind(module.get(), &cpu) == 0);
        snx_recompiled_call(module.get(), &cpu, Entry);
        CHECK(cpu.x[0] == expected);
        CHECK(cpu.pc == Return);
    };
    check_value(first, 41);
    check_value(second, 42);
    check_value(cached, 41);
    CHECK(snx_recompiled_invalidate(first.get(), Entry, sizeof(u32), nullptr, nullptr) == 1);
    CHECK(entry(first) == nullptr);
    CHECK(AnonymousMappingPermissions(first_code) == "r-xp");
    check_value(second, 42);
    check_value(cached, 41);
    first.reset();
    CHECK(AnonymousMappingPermissions(first_code).empty());
}

TEST_CASE("ScarletNX prunes unreachable helpers without dropping their dependencies",
          "[scarletnx][inprocess]") {
    auto path = (std::filesystem::temp_directory_path() / "scarletnx-helpers-XXXXXX").string();
    const std::unique_ptr<const char, decltype([](const char* directory) {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    })> cache{mkdtemp(path.data())};
    REQUIRE(cache);

    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    REQUIRE(snx_recompiler_set_cache(compiler.get(), cache.get()) == 0);
    snx_recompiler_set_inprocess_delta_loader(compiler.get(), 1);

    struct LoadStats {
        u64 mapped{};
        u64 written{};
        bool cache_hit{};
    } stats;
    snx_recompiler_set_profile(
        compiler.get(),
        +[](void* context, snx_profile_stage stage, uint64_t, uint64_t bytes, int ok) {
            auto& load = *static_cast<LoadStats*>(context);
            if (stage == SNX_PROFILE_INPROCESS_MAP && ok) {
                load.mapped = bytes;
            }
            if (stage == SNX_PROFILE_IMAGE_WRITE && ok) {
                load.written = bytes;
            }
            if (stage == SNX_PROFILE_CACHE_LOOKUP && ok) {
                load.cache_hit = true;
            }
        },
        &stats);
    constexpr u64 Entry = 0x10000;
    constexpr u64 Counter = 0x123456789;
    constexpr std::array<u32, 3> code{0xd53be040, 0x1e622820, 0xd65f03c0};
    const snx_code_range range{Entry, code.data(), sizeof(code)};
    RtAPI runtime{};
    snx_runtime_defaults(&runtime);
    runtime.ticks = +[] { return Counter; };
    runtime.svc = +[](CPU*, u32) {};
    runtime.undef = +[](CPU* cpu, u64, u32) { *static_cast<bool*>(cpu->thread) = true; };
    runtime.brk = runtime.undef;

    const auto run = [&](bool prune, bool expected_hit, bool legacy = false) {
        CAPTURE(prune, expected_hit, legacy);
        stats = {};
        snx_recompiler_set_prune_rtlib(compiler.get(), prune);
        const std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> module{
            snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, code.size(), nullptr, nullptr),
            &snx_recompiled_free};
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);
        CHECK(stats.cache_hit == expected_hit);
        if (legacy) {
            CHECK(stats.mapped == 0);
            CHECK(stats.written > 0);
        } else {
            CHECK((stats.mapped == 0) == expected_hit);
        }

        bool exception = false;
        CPU cpu{};
        cpu.rt = &runtime;
        cpu.thread = &exception;
        cpu.x[30] = Entry + 0x1000;
        cpu.v[1].d[0] = cpu.v[2].d[0] = 1;
        REQUIRE(snx_recompiled_bind(module.get(), &cpu) == 0);
        snx_recompiled_call(module.get(), &cpu, Entry);
        CHECK_FALSE(exception);
        CHECK(cpu.x[0] == Counter);
        CHECK(cpu.v[0].d[0] == 2);
        CHECK(cpu.pc == cpu.x[30]);
        return legacy ? stats.written : stats.mapped;
    };

    const auto full = run(false, false);
    const auto pruned = run(true, false);
    CHECK(pruned < full);
    run(true, true);
    run(false, true);

    snx_recompiler_set_inprocess_delta_loader(compiler.get(), 0);
    REQUIRE(snx_recompiler_set_cache(compiler.get(), nullptr) == 0);
    const auto legacy_full = run(false, false, true);
    const auto legacy_pruned = run(true, false, true);
    CHECK(legacy_pruned < legacy_full);
}

TEST_CASE("ScarletNX disk RX preserves dispatch and keeps only an unlinked read-only mapping",
          "[scarletnx][inprocess][file-rx]") {
    const char* parent = std::getenv("EDEN_SCARLETNX_TEST_DISK_PARENT");
    const char* home = std::getenv("HOME");
    if (!parent && !home) {
        SKIP("No disk test parent or home");
    }
    const auto root = parent ? std::filesystem::path{parent} : std::filesystem::path{home} / ".cache";
    struct statfs fs{};
    if (statfs(root.c_str(), &fs) || (fs.f_type != EXT4_SUPER_MAGIC && fs.f_type != BTRFS_SUPER_MAGIC &&
                                    fs.f_type != XFS_SUPER_MAGIC && fs.f_type != F2FS_SUPER_MAGIC)) {
        SKIP("Disk RX test needs a supported disk filesystem");
    }
    auto path = (root / "scarletnx-file-rx-XXXXXX").string();
    const std::unique_ptr<const char, decltype([](const char* dir) {
        std::error_code error;
        std::filesystem::remove_all(dir, error);
    })> workspace{mkdtemp(path.data())};
    REQUIRE(workspace);
    const auto count_handles = [] {
#ifdef _WIN32
        DWORD handles{};
        REQUIRE(GetProcessHandleCount(GetCurrentProcess(), &handles));
        return handles;
#else
        return std::distance(std::filesystem::directory_iterator{"/proc/self/fd"},
                             std::filesystem::directory_iterator{});
#endif
    };
    const auto initial_handles = count_handles();
    using Outcomes = std::array<int, SNX_PROFILE_STAGE_COUNT>;
    using Module = std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)>;
    constexpr u64 Entry = 0x10000;
    constexpr u64 Return = Entry + 0x1000;
    const auto run = [&](bool disk) {
        CAPTURE(disk);
        const auto cache = std::filesystem::path{workspace.get()} / (disk ? "disk" : "anonymous");
        std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
            snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
        REQUIRE(compiler);
        REQUIRE(snx_recompiler_set_optimization(compiler.get(), '0') == 0);
        REQUIRE(snx_recompiler_set_cache(compiler.get(), cache.c_str()) == 0);
        snx_recompiler_set_inprocess_delta_loader(compiler.get(), 1);
        snx_recompiler_set_file_backed_rx(compiler.get(), disk);
        snx_recompiler_set_jobs(compiler.get(), 2);
        snx_recompiler_set_hook_direct_calls(compiler.get(), 1);
        Outcomes outcomes{};
        snx_recompiler_set_profile(
            compiler.get(),
            +[](void* context, snx_profile_stage stage, uint64_t, uint64_t, int ok) {
                (*static_cast<Outcomes*>(context))[stage] = ok ? 1 : -1;
            },
            &outcomes);
        const auto compile = [&](u32 immediate, ImageFault& fault) {
            const std::array<u32, 2> code{0xd2800000 | (immediate << 5), 0xd65f03c0};
            const snx_code_range range{Entry, code.data(), sizeof(code)};
            outcomes = {};
            active_image_fault = &fault;
            Module module{snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, code.size(),
                                             nullptr, nullptr),
                          &snx_recompiled_free};
            active_image_fault = nullptr;
            return module;
        };
        ImageFault observation{ImageFaultKind::ObserveFileMap};
        auto module = compile(42, observation);
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);
        CHECK(outcomes[SNX_PROFILE_INPROCESS_LOAD] == 1);
        CHECK(outcomes[SNX_PROFILE_RX_FILE_WRITE] == (disk ? 1 : 0));
        CHECK(outcomes[SNX_PROFILE_RX_FILE_MAP] == (disk ? 1 : 0));
        const auto entry = reinterpret_cast<uintptr_t>(snx_recompiled_function(module.get(), Entry));
        if (disk) {
            REQUIRE(observation.injected_at != 0);
            CHECK(observation.read_only_unlinked);
            CHECK(observation.no_writers);
            CHECK(observation.inode != 0);
            const auto mappings = ProcessMappings();
            const auto rx = std::find_if(mappings.begin(), mappings.end(), [&](const auto& mapping) {
                return mapping.start == observation.injected_at;
            });
            REQUIRE(rx != mappings.end());
            REQUIRE(rx->inode == observation.inode);
            unsigned inode_maps = 0;
            for (const auto& mapping : mappings) {
                if (mapping.device == rx->device && mapping.inode == rx->inode) {
                    ++inode_maps;
                    CHECK(mapping.permissions == "r-xs");
                    CHECK(mapping.start == observation.injected_at);
                    CHECK(entry >= mapping.start);
                    CHECK(entry < mapping.end);
                    CHECK(AnonymousMappingPermissions(mapping.start - 1) == "r--p");
                    CHECK(AnonymousMappingPermissions(mapping.end) == "rw-p");
                }
            }
            CHECK(inode_maps == 1);
            errno = 0;
            CHECK(mprotect(reinterpret_cast<void*>(observation.injected_at), 4096,
                           PROT_READ | PROT_WRITE) == -1);
            CHECK(errno == EACCES);
        } else {
            CHECK(AnonymousMappingPermissions(entry) == "r-xp");
        }
        CHECK(count_handles() == initial_handles);

        RtAPI runtime{};
        snx_runtime_defaults(&runtime);
        runtime.svc = +[](CPU*, u32) {};
        runtime.undef = +[](CPU* cpu, u64, u32) { cpu->x[0] = 0; };
        runtime.brk = runtime.undef;
        CPU cpu{};
        cpu.rt = &runtime;
        cpu.x[30] = Return;
        REQUIRE(snx_recompiled_bind(module.get(), &cpu) == 0);
        snx_recompiled_call(module.get(), &cpu, Entry);
        CHECK(cpu.x[0] == 42);
        CHECK(cpu.pc == Return);

        if (disk) {
            ImageFault denied{ImageFaultKind::DeniedFileMap};
            CHECK_FALSE(compile(43, denied));
            REQUIRE(denied.injected_at != 0);
            CHECK(denied.read_only_unlinked);
            CHECK(denied.no_writers);
            CHECK(AnonymousMappingPermissions(denied.injected_at).empty());
            CHECK(outcomes[SNX_PROFILE_RX_FILE_WRITE] == 1);
            CHECK(outcomes[SNX_PROFILE_RX_FILE_MAP] == -1);
            CHECK(outcomes[SNX_PROFILE_DLOPEN] == 0);
            CHECK(outcomes[SNX_PROFILE_CACHE_WRITE] == 0);
            CHECK(count_handles() == initial_handles);

            ImageFault invalid{ImageFaultKind::InvalidDescriptor};
            CHECK_FALSE(compile(44, invalid));
            REQUIRE(invalid.injected_at != 0);
            CHECK(AnonymousMappingPermissions(invalid.injected_at).empty());
            CHECK(outcomes[SNX_PROFILE_RX_FILE_MAP] == 1);
            CHECK(outcomes[SNX_PROFILE_INPROCESS_DESCRIPTOR] == -1);
            CHECK(outcomes[SNX_PROFILE_DLOPEN] == 0);
            CHECK(outcomes[SNX_PROFILE_CACHE_WRITE] == 0);
            CHECK(count_handles() == initial_handles);
        }
        module.reset();
        CHECK(AnonymousMappingPermissions(entry).empty());
        std::map<std::string, std::string> images;
        for (const auto& file : std::filesystem::directory_iterator{cache}) {
            if (file.path().extension() == ".so") {
                std::ifstream bytes{file.path(), std::ios::binary};
                REQUIRE(bytes.good());
                images.emplace(file.path().filename().string(),
                               std::string{std::istreambuf_iterator<char>{bytes}, {}});
            } else {
                CHECK(file.path().extension() == ".o");
            }
        }
        REQUIRE(images.size() == 1);
        return images;
    };
    const auto anonymous = run(false);
    CHECK(run(true) == anonymous);
}

TEST_CASE("ScarletNX fresh rejections never reach dlopen, dispatch or disk",
          "[scarletnx][inprocess]") {
    auto cache_path = (std::filesystem::temp_directory_path() / "scarletnx-reject-XXXXXX").string();
    const auto cleanup = [](const char* path) {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    };
    const std::unique_ptr<const char, decltype(cleanup)> cache{mkdtemp(cache_path.data()), cleanup};
    REQUIRE(cache);
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);
    snx_recompiler_set_inprocess_delta_loader(compiler.get(), 1);
    REQUIRE(snx_recompiler_set_cache(compiler.get(), cache.get()) == 0);

    using Outcomes = std::array<int, SNX_PROFILE_STAGE_COUNT>;
    Outcomes outcomes{};
    snx_recompiler_set_profile(
        compiler.get(),
        +[](void* context, snx_profile_stage stage, uint64_t, uint64_t, int ok) {
            (*static_cast<Outcomes*>(context))[stage] = ok ? 1 : -1;
        },
        &outcomes);

    constexpr u64 Entry = 0x10000;
    constexpr u32 Ret = 0xd65f03c0;
    const snx_code_range range{Entry, &Ret, sizeof(Ret)};
    for (const auto kind : {ImageFaultKind::InvalidDescriptor, ImageFaultKind::DeniedExec}) {
        ImageFault fault{kind};
        outcomes = {};
        active_image_fault = &fault;
        std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)> module{
            snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, 1, nullptr, nullptr),
            &snx_recompiled_free};
        active_image_fault = nullptr;
        const auto error = std::string_view{snx_recompiler_error(compiler.get())};
        const bool bad_descriptor = kind == ImageFaultKind::InvalidDescriptor;
        REQUIRE(fault.injected_at != 0);
        CHECK_FALSE(module);
        CHECK(error.find(bad_descriptor ? "invalid descriptor" : "mapping or protection") !=
              std::string_view::npos);
        CHECK(outcomes[SNX_PROFILE_INPROCESS_LOAD] == -1);
        CHECK(outcomes[SNX_PROFILE_INPROCESS_MAP] == (bad_descriptor ? 1 : -1));
        CHECK(outcomes[SNX_PROFILE_INPROCESS_DESCRIPTOR] == (bad_descriptor ? -1 : 0));
        CHECK(outcomes[SNX_PROFILE_DLOPEN] == 0);
        CHECK(outcomes[SNX_PROFILE_CACHE_WRITE] == 0);
        CHECK(AnonymousMappingPermissions(fault.injected_at).empty());
        for (const auto& file : std::filesystem::directory_iterator{cache.get()}) {
            CHECK(file.path().extension() == ".o");
        }
    }
}

TEST_CASE("ScarletNX rejects even a known cache hit without a verified W^X policy",
          "[scarletnx][inprocess]") {
    auto cache_path = (std::filesystem::temp_directory_path() / "scarletnx-policy-XXXXXX").string();
    const auto cleanup = [](const char* path) {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    };
    const std::unique_ptr<const char, decltype(cleanup)> cache{mkdtemp(cache_path.data()), cleanup};
    REQUIRE(cache);
    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);
    REQUIRE(snx_recompiler_set_cache(compiler.get(), cache.get()) == 0);
    constexpr u64 Entry = 0x10000;
    constexpr u32 Ret = 0xd65f03c0;
    const snx_code_range range{Entry, &Ret, sizeof(Ret)};
    const auto compile = [&] {
        return std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)>{
            snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, 1, nullptr, nullptr),
            &snx_recompiled_free};
    };
    REQUIRE(compile());
    using Outcomes = std::array<int, SNX_PROFILE_STAGE_COUNT>;
    Outcomes outcomes{};
    snx_recompiler_set_profile(
        compiler.get(),
        +[](void* context, snx_profile_stage stage, uint64_t, uint64_t, int ok) {
            (*static_cast<Outcomes*>(context))[stage] = ok ? 1 : -1;
        },
        &outcomes);
    snx_recompiler_set_inprocess_delta_loader(compiler.get(), 1);
    CHECK(snx_recompiler_inprocess_loader_supported() == 1);
    REQUIRE(compile());
    CHECK(outcomes[SNX_PROFILE_CACHE_LOOKUP] == 1);
    CHECK(outcomes[SNX_PROFILE_DLOPEN] == 1);

    const pid_t child = fork();
    REQUIRE(child >= 0);
    if (child == 0) {
        sock_filter filter[]{
            BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_personality, 0, 1),
            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
        };
        sock_fprog program{static_cast<unsigned short>(std::size(filter)), filter};
        if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program)) {
            _exit(77);
        }
        outcomes = {};
        const bool unsupported = snx_recompiler_inprocess_loader_supported() == 0;
        auto module = compile();
        const auto error = std::string_view{snx_recompiler_error(compiler.get())};
        const bool ok = unsupported && !module &&
                        error.find("verified W^X personality") != std::string_view::npos &&
                        outcomes[SNX_PROFILE_CACHE_LOOKUP] == 0 &&
                        outcomes[SNX_PROFILE_DLOPEN] == 0 &&
                        outcomes[SNX_PROFILE_INPROCESS_LOAD] == 0 &&
                        outcomes[SNX_PROFILE_CACHE_WRITE] == 0;
        module.reset();
        compiler.reset();
        _exit(ok ? 0 : 2);
    }
    int status{};
    REQUIRE(waitpid(child, &status, 0) == child);
    REQUIRE(WIFEXITED(status));
    if (WEXITSTATUS(status) == 77) {
        SKIP("seccomp test filter unavailable");
    }
    CHECK(WEXITSTATUS(status) == 0);
}

#endif

TEST_CASE("ScarletNX keeps distinct modules without retaining file handles", "[scarletnx][fd]") {
    constexpr u64 Entry = 0x10000;
    constexpr u64 Return = Entry + 0x1000;
    constexpr u32 ModuleCount = 64;
    using Module = std::unique_ptr<snx_recompiled, decltype(&snx_recompiled_free)>;
    const auto count_handles = [] {
#ifdef _WIN32
        DWORD handles{};
        REQUIRE(GetProcessHandleCount(GetCurrentProcess(), &handles));
        return handles;
#else
#ifdef __linux__
        constexpr auto directory = "/proc/self/fd";
#else
        constexpr auto directory = "/dev/fd";
#endif
        return std::distance(std::filesystem::directory_iterator{directory},
                             std::filesystem::directory_iterator{});
#endif
    };

    std::unique_ptr<snx_recompiler, decltype(&snx_recompiler_free)> compiler{
        snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE), &snx_recompiler_free};
    REQUIRE(compiler);
    snx_recompiler_set_jobs(compiler.get(), 1);

    const auto initial_handles = count_handles();
    std::vector<Module> modules;
    modules.reserve(ModuleCount);
    for (u32 value = 1; value <= ModuleCount; ++value) {
        CAPTURE(value);
        const std::array<u32, 2> code{
            0xd2800000 | (value << 5),
            0xd65f03c0,
        };
        const snx_code_range range{Entry, code.data(), sizeof(code)};
        auto& module = modules.emplace_back(
            snx_recompile_from(compiler.get(), &range, 1, &Entry, 1, code.size(), nullptr, nullptr),
            &snx_recompiled_free);
        INFO(snx_recompiler_error(compiler.get()));
        REQUIRE(module);
    }
    CHECK(count_handles() <= initial_handles + 2);

    RtAPI runtime{};
    snx_runtime_defaults(&runtime);
    runtime.svc = +[](CPU*, u32) {};
    runtime.undef = +[](CPU* cpu, u64, u32) { cpu->x[0] = 0; };
    runtime.brk = runtime.undef;
    for (u32 i = 0; i < ModuleCount; ++i) {
        CAPTURE(i);
        CPU cpu{};
        cpu.rt = &runtime;
        cpu.x[30] = Return;
        REQUIRE(snx_recompiled_bind(modules[i].get(), &cpu) == 0);
        snx_recompiled_call(modules[i].get(), &cpu, Entry);
        CHECK(cpu.x[0] == i + 1);
        CHECK(cpu.pc == Return);
    }
}

#if defined(_WIN32) && defined(ARCHITECTURE_x86_64)
TEST_CASE("ScarletNX Win64 completes only verified single-page stores", "[scarletnx][fastmem]") {
    constexpr uintptr_t Arena = 0x180000000;
    CONTEXT cpu{};
    cpu.R12 = Arena;
    cpu.Rcx = 0x1020;
    cpu.R8 = 0x0102030405060708;
    cpu.FltSave.XmmRegisters[0].Low = 0x88776655;
    cpu.FltSave.XmmRegisters[0].High = 0x44332211;
    size_t writes{};
    std::array<u64, 2> value{};
    const auto store = [&](std::initializer_list<u8> bytes, u64 address, bool accept = true) {
        cpu.Rip = reinterpret_cast<uintptr_t>(bytes.begin());
        const auto start = cpu.Rip;
        const bool ok = Core::ScarletNxWin64::TryStore<4096>(
            cpu, Arena, address, [&](u64 va, const void* data, size_t size) {
                CHECK(va == address);
                if (!accept) {
                    return false;
                }
                ++writes;
                std::memcpy(value.data(), data, size);
                return true;
            });
        CHECK(cpu.Rip == start + (ok ? bytes.size() : 0));
        return ok;
    };
    CHECK(store({0x4d, 0x89, 0x04, 0x0c}, 0x1020));
    CHECK(value[0] == cpu.R8);
    CHECK(store({0xf3, 0x41, 0x0f, 0x7f, 0x44, 0x0c, 0xf0}, 0x1010));
    CHECK(value[0] == 0x88776655);
    CHECK(value[1] == 0x44332211);
    CHECK_FALSE(store({0x4d, 0x89, 0x04, 0x0c}, 0x1020, false));
    CHECK_FALSE(store({0x4d, 0x89, 0x04, 0x0c}, 0x1030));
    CHECK_FALSE(store({0xf0, 0x4d, 0x0f, 0xc1, 0x04, 0x0c}, 0x1020));
    cpu.Rcx = 0x1fff;
    CHECK_FALSE(store({0x4d, 0x89, 0x04, 0x0c}, 0x1fff));
    cpu.R10 = 0x1030;
    cpu.FltSave.XmmRegisters[9].Low = 0x123456789abcdef0;
    value = {};
    CHECK(store({0x66, 0x47, 0x0f, 0x7e, 0x0c, 0x14}, 0x1030));
    CHECK(value[0] == 0x9abcdef0);
    CHECK(store({0x66, 0x4f, 0x0f, 0x7e, 0x0c, 0x14}, 0x1030));
    CHECK(value[0] == 0x123456789abcdef0);
    CHECK(writes == 4);
}
#endif
