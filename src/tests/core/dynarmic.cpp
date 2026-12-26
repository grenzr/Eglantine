// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/arm/dynarmic/jit_block_journal.h"
#include "dynarmic/interface/jit_stats.h"
#include "dynarmic/tests/A64/testenv.h"

TEST_CASE("Dynarmic preserves live scalar and vector values across spills", "[dynarmic]") {
    A64TestEnv env;
    Dynarmic::A64::UserConfig config{};
    config.callbacks = &env;
    config.code_cache_size = 8 * 1024 * 1024;
    Dynarmic::A64::Jit jit{config};
    auto regs = jit.GetRegisters();
    auto vectors = jit.GetVectors();
    for (u32 i = 0; i < regs.size(); ++i) {
        regs[i] = (u64{i} + 1) * 0x9e3779b97f4a7c15ULL;
        vectors[i] = {regs[i], ~regs[i]};
    }
    jit.SetRegisters(regs);
    jit.SetVectors(vectors);

    for (u32 round = 0; round < 4; ++round) {
        for (u32 i = 0; i < regs.size(); ++i) {
            const u32 n = (i + 7) % 31;
            const u32 m = round == 2 ? n : (i + 17) % 31;
            const u32 operands = (m << 16) | (n << 5) | i;
            env.code_mem.push_back(0x8b000000 | operands);
            regs[i] = regs[n] + regs[m];
            env.code_mem.push_back(0x4ee08400 | operands);
            for (size_t lane = 0; lane < 2; ++lane) {
                vectors[i][lane] = vectors[n][lane] + vectors[m][lane];
            }
        }
    }
    env.code_mem.push_back(0x14000000);
    env.ticks_left = env.code_mem.size();
    jit.Run();
    CHECK(jit.GetRegisters() == regs);
    CHECK(jit.GetVectors() == vectors);
    CHECK(jit.GetPC() == (env.code_mem.size() - 1) * sizeof(u32));
}

namespace {
class JournalEnv final : public A64TestEnv {
public:
    void BlockCompiled(u64 descriptor) override {
        compiled.push_back(descriptor);
    }
    void CompileBegin() override {
        ++on_demand;
    }

    std::vector<u64> compiled;
    u32 on_demand{};
};

struct JournalFile {
    JournalFile()
        : path{std::filesystem::temp_directory_path() /
               ("eglantine-jit-journal-" + std::to_string(std::rand()) + ".bin")} {
        std::filesystem::remove(path);
    }
    ~JournalFile() {
        std::error_code error;
        std::filesystem::remove(path, error);
    }
    std::filesystem::path path;
};

void PushProgram(A64TestEnv& env) {
    env.code_mem = {0x91000400, 0x14000002, 0xd503201f, 0x91000800, 0x14000000};
}
}

TEST_CASE("Dynarmic runs blocks compiled ahead without compiling on demand", "[dynarmic][jit-ahead]") {
    JournalEnv first;
    PushProgram(first);
    Dynarmic::A64::UserConfig config{};
    config.callbacks = &first;
    config.code_cache_size = 8 * 1024 * 1024;
    Dynarmic::A64::Jit recorder{config};
    first.ticks_left = 6;
    recorder.Run();
    REQUIRE(recorder.GetRegister(0) == 3);
    REQUIRE(first.compiled.size() >= 2);
    REQUIRE(first.on_demand == first.compiled.size());

    JournalEnv second;
    PushProgram(second);
    config.callbacks = &second;
    Dynarmic::A64::Jit jit{config};
    const u64 ahead = Dynarmic::g_jit_stats.blocks_compiled_ahead.load();
    for (const u64 descriptor : first.compiled) {
        CHECK(jit.CompileAhead(descriptor));
        CHECK(jit.CompileAhead(descriptor));
    }
    CHECK(Dynarmic::g_jit_stats.blocks_compiled_ahead.load() - ahead == first.compiled.size());
    CHECK(jit.GetPC() == 0);
    second.ticks_left = 6;
    jit.Run();
    CHECK(jit.GetRegister(0) == 3);
    CHECK(jit.GetPC() == recorder.GetPC());
    CHECK(second.on_demand == 0);

    second.code_mem[3] = 0x91001000;
    jit.InvalidateCacheRange(0, second.code_mem.size() * sizeof(u32));
    for (const u64 descriptor : first.compiled) {
        CHECK(jit.CompileAhead(descriptor));
    }
    jit.SetPC(0);
    jit.SetRegister(0, 0);
    second.ticks_left = 6;
    jit.Run();
    CHECK(jit.GetRegister(0) == 5);
    CHECK(second.on_demand == 0);
}

TEST_CASE("The JIT block journal survives a restart at another code address", "[dynarmic][jit-ahead]") {
    const JournalFile file;
    const auto source = [&file] { return file.path; };
    constexpr u64 Fpcr = u64{0x40} << 56;
    {
        Core::JitBlockJournal journal{0x8000, 0x1000, source};
        journal.Note(0x8010, 1);
        journal.Note(0x8010, 1);
        journal.Note(Fpcr | 0x8010, 1);
        journal.Note(0x7ffc, 2);
        journal.Note(0x9000, 3);
        CHECK(journal.Size() == 2);
        CHECK(journal.LoadedFromDisk() == 0);
        journal.Flush();
        journal.Note(0x8ffc, 4);
    }
    {
        Core::JitBlockJournal journal{0x20000, 0x1000, source};
        std::size_t cursor{};
        CHECK_FALSE(journal.Next(cursor));
        journal.Note(0x20020, 5);
        CHECK(journal.LoadedFromDisk() == 3);
        REQUIRE(journal.Size() == 4);
        CHECK(journal.Next(cursor)->descriptor == 0x20010);
        CHECK(journal.Next(cursor)->descriptor == (Fpcr | 0x20010));
        const auto third = journal.Next(cursor);
        CHECK(third->descriptor == 0x20ffc);
        CHECK(third->first_word == 4);
        CHECK(journal.Next(cursor)->descriptor == 0x20020);
        CHECK_FALSE(journal.Next(cursor));
    }
    {
        std::ofstream out{file.path, std::ios::binary | std::ios::app};
        out.write("torn", 4);
    }
    {
        Core::JitBlockJournal journal{0x8000, 0x1000, source};
        journal.Note(0x8030, 6);
        CHECK(journal.LoadedFromDisk() == 4);
    }
    Core::JitBlockJournal journal{0x8000, 0x1000, source};
    journal.Note(0x8030, 6);
    CHECK(journal.LoadedFromDisk() == 5);
    CHECK(journal.Size() == 5);
}
