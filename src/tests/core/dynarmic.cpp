// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <random>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/arm/dynarmic/jit_block_journal.h"
#include "core/arm/stall_gate.h"
#include "dynarmic/interface/jit_stats.h"
#include "dynarmic/tests/A32/testenv.h"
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

TEST_CASE("Dynarmic compiles short blocks after long ones", "[dynarmic]") {
    A64TestEnv env;
    Dynarmic::A64::UserConfig config{};
    config.callbacks = &env;
    config.code_cache_size = 8 * 1024 * 1024;
    Dynarmic::A64::Jit jit{config};

    u64 sum = 0;
    u64 bits = 0;
    for (const u32 length : {700u, 1u, 90u, 9u, 1200u, 40u, 3u}) {
        for (u32 i = 0; i < length; ++i) {
            const u32 immediate = (i * 7 + length) % 4096;
            env.code_mem.push_back(0x91000000 | (immediate << 10));
            env.code_mem.push_back(0xca000421);
            sum += immediate;
            bits ^= sum << 1;
        }
        env.code_mem.push_back(0x14000001);
    }
    env.code_mem.push_back(0x14000000);
    env.ticks_left = env.code_mem.size();
    jit.Run();
    CHECK(jit.GetRegister(0) == sum);
    CHECK(jit.GetRegister(1) == bits);
    CHECK(jit.GetPC() == (env.code_mem.size() - 1) * sizeof(u32));
}

namespace {
constexpr std::size_t AheadCodeCacheSize = 32 * 1024 * 1024;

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
    config.code_cache_size = AheadCodeCacheSize;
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
        CHECK_FALSE(journal.Latest());
        journal.Note(0x20020, 5);
        CHECK(journal.Latest()->descriptor == 0x20020);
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

namespace {
class GateEnv final : public A64TestEnv {
public:
    explicit GateEnv(Core::StallGate& gate_, std::atomic<bool>& helping_)
        : gate{gate_}, helping{helping_} {}

    void CompileBegin() override {
        gate.Close();
        while (!helping) {
            std::this_thread::yield();
        }
    }
    void CompileEnd() override {
        gate.Open();
    }

private:
    Core::StallGate& gate;
    std::atomic<bool>& helping;
};
}

TEST_CASE("A helping core compiles the block another core is compiling into its own cache",
          "[dynarmic][jit-ahead]") {
    for (u32 round = 0; round < 50; ++round) {
        Core::StallGate gate;
        std::atomic<bool> helping{};
        GateEnv compiling{gate, helping};
        JournalEnv waiting;
        PushProgram(compiling);
        PushProgram(waiting);
        Dynarmic::A64::UserConfig config{};
        config.code_cache_size = AheadCodeCacheSize;
        config.callbacks = &compiling;
        Dynarmic::A64::Jit compiler{config};
        config.callbacks = &waiting;
        Dynarmic::A64::Jit helper{config};
        const u64 descriptor = 0;

        bool compiled = false;
        std::thread helping_core{[&] {
            while (!gate.BeginHelp()) {
                std::this_thread::yield();
            }
            helping = true;
            compiled = helper.CompileAhead(descriptor);
            gate.EndHelp();
            while (gate.IsClosed()) {
                std::this_thread::yield();
            }
            waiting.ticks_left = 6;
            helper.Run();
        }};
        compiling.ticks_left = 6;
        compiler.Run();
        helping_core.join();

        REQUIRE(compiled);
        REQUIRE(helper.HasBlock(descriptor));
        REQUIRE(compiler.HasBlock(descriptor));
        REQUIRE(compiler.GetRegister(0) == 3);
        REQUIRE(helper.GetRegister(0) == 3);
        REQUIRE(helper.GetPC() == compiler.GetPC());
        REQUIRE_FALSE(gate.IsClosed());
    }
}

namespace {
class HaltingEnv final : public A64TestEnv {
public:
    void CallSVC(u32) override {
        jit->HaltExecution();
    }

    Dynarmic::A64::Jit* jit{};
};

struct FlagResult {
    u64 value;
    u32 nzcv;
};

FlagResult AddFlags(u64 a, u64 b, bool carry, u32 bits) {
    const u64 mask = bits == 64 ? ~u64{0} : (u64{1} << bits) - 1;
    a &= mask;
    b &= mask;
    const u64 value = (a + b + (carry ? 1 : 0)) & mask;
    const bool n = (value >> (bits - 1)) != 0;
    const bool z = value == 0;
    const bool c = value < a || (carry && value == a);
    const bool v = (((a ^ value) & (b ^ value)) >> (bits - 1)) != 0;
    return {value, (u32{n} << 31) | (u32{z} << 30) | (u32{c} << 29) | (u32{v} << 28)};
}

FlagResult SubFlags(u64 a, u64 b, bool, u32 bits) {
    return AddFlags(a, ~b, true, bits);
}

FlagResult SubOneFlags(u64 a, u64, bool, u32 bits) {
    return AddFlags(a, ~u64{1}, true, bits);
}

FlagResult AddNoCarryFlags(u64 a, u64 b, bool, u32 bits) {
    return AddFlags(a, b, false, bits);
}

FlagResult SubCarryFlags(u64 a, u64 b, bool carry, u32 bits) {
    return AddFlags(a, ~b, carry, bits);
}

FlagResult AndFlags(u64 a, u64 b, bool, u32 bits) {
    const u64 value = bits == 64 ? a & b : (a & b) & 0xffffffff;
    return {value, (u32((value >> (bits - 1)) & 1) << 31) | (u32{value == 0} << 30)};
}

bool Passes(u32 cond, u32 nzcv) {
    const bool n = ((nzcv >> 31) & 1) != 0;
    const bool z = ((nzcv >> 30) & 1) != 0;
    const bool c = ((nzcv >> 29) & 1) != 0;
    const bool v = ((nzcv >> 28) & 1) != 0;
    const std::array<bool, 7> base{z, c, n, v, c && !z, n == v, n == v && !z};
    return base[cond >> 1] != ((cond & 1) != 0);
}

struct FlagOp {
    u32 code;
    u32 bits;
    bool writes;
    FlagResult (*model)(u64 a, u64 b, bool carry, u32 bits);
};

Dynarmic::A64::UserConfig HaltingConfig(HaltingEnv& env) {
    Dynarmic::A64::UserConfig config{};
    config.callbacks = &env;
    config.code_cache_size = 8 * 1024 * 1024;
    config.wall_clock_cntpct = true;
    config.enable_cycle_counting = false;
    return config;
}
}

TEST_CASE("Dynarmic takes the right branch after every flag setting instruction",
          "[dynarmic][jit-flags]") {
    constexpr std::array<FlagOp, 14> ops{{
        {0xeb01001f, 64, false, SubFlags},
        {0x6b01001f, 32, false, SubFlags},
        {0xeb010002, 64, true, SubFlags},
        {0x6b010002, 32, true, SubFlags},
        {0xf100041f, 64, false, SubOneFlags},
        {0x7100041f, 32, false, SubOneFlags},
        {0xab010002, 64, true, AddNoCarryFlags},
        {0x2b010002, 32, true, AddNoCarryFlags},
        {0xba010002, 64, true, AddFlags},
        {0x3a010002, 32, true, AddFlags},
        {0xfa010002, 64, true, SubCarryFlags},
        {0x7a010002, 32, true, SubCarryFlags},
        {0xea010002, 64, true, AndFlags},
        {0x6a01001f, 32, false, AndFlags},
    }};
    constexpr std::array<u64, 9> values{0,
                                        1,
                                        2,
                                        0x7fffffff,
                                        0x80000000,
                                        0xffffffff,
                                        0x7fffffffffffffff,
                                        0x8000000000000000,
                                        0xffffffffffffffff};
    HaltingEnv env;
    Dynarmic::A64::Jit jit{HaltingConfig(env)};
    env.jit = &jit;

    for (const FlagOp& op : ops) {
        for (u32 cond = 0; cond < 14; ++cond) {
            env.code_mem = {op.code,    0x54000060 | cond, 0xd2800025, 0x14000002,
                            0xd2800045, 0xd53b4206,        0xd4000001, 0x14000000};
            jit.InvalidateCacheRange(0, env.code_mem.size() * sizeof(u32));
            u32 wrong{};
            for (const u64 a : values) {
                for (const u64 b : values) {
                    for (const bool carry : {false, true}) {
                        const FlagResult expected = op.model(a, b, carry, op.bits);
                        jit.SetPC(0);
                        jit.SetRegister(0, a);
                        jit.SetRegister(1, b);
                        jit.SetRegister(2, 0x55);
                        jit.SetPstate(carry ? 0x20000000 : 0);
                        jit.Run();
                        wrong += jit.GetRegister(5) != (Passes(cond, expected.nzcv) ? 2u : 1u);
                        wrong += jit.GetRegister(6) != expected.nzcv;
                        wrong += jit.GetRegister(2) != (op.writes ? expected.value : 0x55u);
                    }
                }
            }
            INFO("instruction " << std::hex << op.code << " condition " << cond);
            CHECK(wrong == 0);
        }
    }
}

TEST_CASE("Dynarmic takes the right branch after a register or bit test",
          "[dynarmic][jit-flags]") {
    HaltingEnv env;
    Dynarmic::A64::Jit jit{HaltingConfig(env)};
    env.jit = &jit;
    constexpr std::array<u32, 6> branches{0xb4000060, 0xb5000060, 0x34000060,
                                          0x35000060, 0xb6f80060, 0xb7f80060};
    for (std::size_t k = 0; k < branches.size(); ++k) {
        env.code_mem = {0xaa0103e0, branches[k], 0xd2800025, 0x14000002,
                        0xd2800045, 0xd4000001,  0x14000000};
        jit.InvalidateCacheRange(0, env.code_mem.size() * sizeof(u32));
        for (const u64 value :
             {u64{0}, u64{1}, u64{0x100}, u64{1} << 32, u64{1} << 63, ~u64{0}}) {
            const std::array<bool, 6> taken{value == 0,      value != 0,       u32(value) == 0,
                                            u32(value) != 0, value >> 63 == 0, value >> 63 != 0};
            jit.SetPC(0);
            jit.SetRegister(1, value);
            jit.Run();
            INFO("branch " << k << " value " << value);
            CHECK(jit.GetRegister(5) == (taken[k] ? 2u : 1u));
            CHECK(jit.GetRegister(0) == value);
        }
    }
}


TEST_CASE("Dynarmic keeps scalar floats right in every register", "[core][dynarmic][jit-floats]") {
    struct Model {
        std::array<std::array<u32, 4>, 8> v;
        std::array<u64, 8> x;
        std::array<u64, 8> mem;
    };
    const auto s_of = [](const std::array<u32, 4>& q) { return std::bit_cast<float>(q[0]); };
    const auto d_of = [](const std::array<u32, 4>& q) {
        return std::bit_cast<double>(u64{q[0]} | u64{q[1]} << 32);
    };
    const auto from_s = [](float f) { return std::array<u32, 4>{std::bit_cast<u32>(f), 0, 0, 0}; };
    const auto from_x = [](u64 u) { return std::array<u32, 4>{u32(u), u32(u >> 32), 0, 0}; };
    const auto from_d = [&](double d) { return from_x(std::bit_cast<u64>(d)); };

    std::mt19937_64 random{20261226};
    const auto pick = [&](u32 count) { return u32(random() % count); };
    for (u32 program = 0; program < 4000; ++program) {
        A64TestEnv env{};
        Dynarmic::A64::UserConfig config{};
        config.callbacks = &env;
        if (program % 2 != 0) {
            config.unsafe_optimizations = true;
            config.optimizations |= Dynarmic::OptimizationFlag::Unsafe_InaccurateNaN;
        }
        Dynarmic::A64::Jit jit{config};
        Model m{};
        for (u32 i = 0; i < 8; ++i) {
            for (auto& lane : m.v[i])
                lane = std::bit_cast<u32>(float(int(pick(4001)) - 2000) / 16.0f);
            m.x[i] = random();
            jit.SetVector(i, {u64{m.v[i][0]} | u64{m.v[i][1]} << 32, u64{m.v[i][2]} | u64{m.v[i][3]} << 32});
            jit.SetRegister(i, m.x[i]);
        }
        jit.SetRegister(20, 0x10000);
        std::array<bool, 8> stored{};
        const u32 length = 4 + pick(60);
        while (env.code_mem.size() < length) {
            const u32 d = pick(8), n = pick(8), r = pick(8), a = pick(8), i = pick(4), j = pick(4);
            const u32 rd = d | n << 5, rm = r << 16;
            const auto &vn = m.v[n], &vm = m.v[r], &va = m.v[a];
            const auto out_s = [&](float f, u32 word) {
                if (std::isfinite(f) && std::isfinite(s_of(vn)) && std::isfinite(s_of(vm)) && std::isfinite(s_of(va))) {
                    m.v[d] = from_s(f);
                    env.code_mem.push_back(word);
                }
            };
            const auto out_d = [&](double f, u32 word) {
                if (std::isfinite(f) && std::isfinite(d_of(vn)) && std::isfinite(d_of(vm)) && std::isfinite(d_of(va))) {
                    m.v[d] = from_d(f);
                    env.code_mem.push_back(word);
                }
            };
            const auto out = [&](std::array<u32, 4> q, u32 word) {
                m.v[d] = q;
                env.code_mem.push_back(word);
            };
            switch (pick(30)) {
            case 0: out_s(s_of(vn) + s_of(vm), 0x1E202800 | rm | rd); break;
            case 1: out_s(s_of(vn) - s_of(vm), 0x1E203800 | rm | rd); break;
            case 2: out_s(s_of(vn) * s_of(vm), 0x1E200800 | rm | rd); break;
            case 3:
            case 4: out_s(std::fma(s_of(vn), s_of(vm), s_of(va)), 0x1F000000 | rm | a << 10 | rd); break;
            case 5: out_d(d_of(vn) + d_of(vm), 0x1E602800 | rm | rd); break;
            case 6: out_d(d_of(vn) - d_of(vm), 0x1E603800 | rm | rd); break;
            case 7: out_d(d_of(vn) * d_of(vm), 0x1E600800 | rm | rd); break;
            case 8: out_d(std::fma(d_of(vn), d_of(vm), d_of(va)), 0x1F400000 | rm | a << 10 | rd); break;
            case 9: out({vn[0] & 0x7fffffff, 0, 0, 0}, 0x1E20C000 | rd); break;
            case 10: out({vn[0] ^ 0x80000000, 0, 0, 0}, 0x1E214000 | rd); break;
            case 11: out({vn[0], vn[1] & 0x7fffffff, 0, 0}, 0x1E60C000 | rd); break;
            case 12: out({vn[0], vn[1] ^ 0x80000000, 0, 0}, 0x1E614000 | rd); break;
            case 13: out({vn[0], 0, 0, 0}, 0x1E204000 | rd); break;
            case 14: out({vn[0], vn[1], 0, 0}, 0x1E604000 | rd); break;
            case 15: m.x[d] = vn[0]; env.code_mem.push_back(0x1E260000 | rd); break;
            case 16: out({u32(m.x[n]), 0, 0, 0}, 0x1E270000 | rd); break;
            case 17: m.x[d] = u64{vn[0]} | u64{vn[1]} << 32; env.code_mem.push_back(0x9E660000 | rd); break;
            case 18: out(from_x(m.x[n]), 0x9E670000 | rd); break;
            case 19: if (std::isfinite(s_of(vn))) out(from_d(double(s_of(vn))), 0x1E22C000 | rd); break;
            case 20: if (std::isfinite(d_of(vn))) out_s(float(d_of(vn)), 0x1E624000 | rd); break;
            case 21: {
                std::array<u32, 4> q;
                bool fine = true;
                for (u32 k = 0; k < 4; ++k) {
                    const float f = std::bit_cast<float>(vn[k]) + std::bit_cast<float>(vm[k]);
                    fine = fine && std::isfinite(f);
                    q[k] = std::bit_cast<u32>(f);
                }
                if (fine) out(q, 0x4E20D400 | rm | rd);
                break;
            }
            case 22: {
                auto q = m.v[d];
                q[i] = vn[j];
                out(q, 0x6E000400 | (i << 3 | 4) << 16 | (j << 2) << 11 | rd);
                break;
            }
            case 23: out({vn[i], 0, 0, 0}, 0x5E000400 | (i << 3 | 4) << 16 | rd); break;
            case 24: out({vn[i], vn[i], vn[i], vn[i]}, 0x4E000400 | (i << 3 | 4) << 16 | rd); break;
            case 25: m.x[d] = vn[i]; env.code_mem.push_back(0x0E003C00 | (i << 3 | 4) << 16 | rd); break;
            case 26:
                m.mem[a] = u64{m.v[d][0]} | u64{m.v[d][1]} << 32;
                stored[a] = true;
                env.code_mem.push_back(0xFD000000 | a << 10 | 20 << 5 | d);
                break;
            case 27:
                if (stored[a]) {
                    m.mem[a] = (m.mem[a] & 0xffffffff00000000) | m.v[d][0];
                    env.code_mem.push_back(0xBD000000 | (a * 2) << 10 | 20 << 5 | d);
                }
                break;
            case 28: if (stored[a]) out({u32(m.mem[a]), 0, 0, 0}, 0xBD400000 | (a * 2) << 10 | 20 << 5 | d); break;
            case 29: if (stored[a]) out(from_x(m.mem[a]), 0xFD400000 | a << 10 | 20 << 5 | d); break;
            }
        }
        env.code_mem.push_back(0x14000000);
        env.ticks_left = env.code_mem.size();
        jit.SetPC(0);
        jit.Run();
        INFO("program " << program);
        for (u32 i = 0; i < 8; ++i) {
            const auto q = jit.GetVector(i);
            INFO("register " << i);
            REQUIRE(q[0] == (u64{m.v[i][0]} | u64{m.v[i][1]} << 32));
            REQUIRE(q[1] == (u64{m.v[i][2]} | u64{m.v[i][3]} << 32));
            REQUIRE(jit.GetRegister(i) == m.x[i]);
            if (stored[i])
                REQUIRE(env.MemoryRead(0x10000 + i * 8, 8) == m.mem[i]);
        }
    }
}

TEST_CASE("Dynarmic drops the unused bits of a flags write", "[core][dynarmic][jit-flags]") {
    A64TestEnv env{};
    Dynarmic::A64::UserConfig config{};
    config.callbacks = &env;
    Dynarmic::A64::Jit jit{config};
    env.code_mem = {0xD51B4200, 0xD53B4201, 0x14000000};
    jit.SetPC(0);
    jit.SetRegister(0, 0xFFFFFFFFA1234567);
    env.ticks_left = 3;
    jit.Run();
    REQUIRE(jit.GetRegister(1) == 0xA0000000);
}

TEST_CASE("Dynarmic stops any loop when another thread asks", "[dynarmic][jit-halt]") {
    struct Loop {
        const char* name;
        std::vector<u32> tail;
    };
    const std::vector<Loop> loops{
        {"backward jump", {0x17FFFFFD}},
        {"backward condition", {0xB5FFFFA9, 0xD4000001}},
        {"indirect jump", {0xD61F0020}},
        {"return", {0xD65F03C0}},
        {"indirect call", {0xD63F0020}},
        {"backward call", {0x97FFFFFD}},
        {"call and return", {0x94000003, 0xD61F0020, 0xD503201F, 0xD65F03C0}},
        {"forward hops", {0x14000001, 0x36000040, 0xD503201F, 0x17FFFFFA}},
    };
    HaltingEnv env;
    Dynarmic::A64::Jit jit{HaltingConfig(env)};
    env.jit = &jit;
    for (const Loop& loop : loops) {
        INFO(loop.name);
        env.code_mem = {0x91000400, 0xD1000529, 0};
        env.code_mem.insert(env.code_mem.end(), loop.tail.begin(), loop.tail.end());
        env.code_mem[2] = 0xB4000009 | (u32(env.code_mem.size() - 2) << 5);
        env.code_mem.push_back(0xD4000001);
        jit.InvalidateCacheRange(0, 0x1000);
        jit.SetPC(0);
        jit.SetRegister(0, 0);
        jit.SetRegister(1, 0);
        jit.SetRegister(9, 1'000'000'000);
        for (u32 round = 0; round < 20; ++round) {
            if (round != 0 && loop.tail.front() == 0xD65F03C0) {
                REQUIRE(jit.GetRegister(30) == 0);
            }
            const u64 before = jit.GetRegister(0);
            if (loop.tail.front() == 0xD65F03C0) {
                jit.SetRegister(30, 0);
            }
            std::jthread stopper{[&] {
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
                jit.HaltExecution();
            }};
            jit.Run();
            stopper.join();
            REQUIRE(jit.GetRegister(9) != 0);
            REQUIRE(jit.GetRegister(0) >= before);
            const u64 difference = jit.GetRegister(0) + jit.GetRegister(9) - 1'000'000'000;
            REQUIRE(difference <= 1);
            REQUIRE(jit.GetPC() < env.code_mem.size() * sizeof(u32));
        }
        REQUIRE(jit.GetRegister(0) > 1000);
    }
}

TEST_CASE("Dynarmic keeps live vectors when an instruction calls a helper", "[dynarmic][jit-spill]") {
    constexpr std::array<u32, 3> ops{0x6E604800, 0x6E604400 | (30 << 16), 0x6F186400};
    const auto lanes = [](const Vector& value, auto&& change) {
        Vector result{};
        for (u32 lane = 0; lane < 8; ++lane) {
            const u16 before = u16(value[lane / 4] >> (lane % 4 * 16));
            result[lane / 4] |= u64{u16(change(before, lane))} << (lane % 4 * 16);
        }
        return result;
    };
    HaltingEnv env;
    Dynarmic::A64::Jit jit{HaltingConfig(env)};
    env.jit = &jit;
    for (u32 program = 0; program < 64; ++program) {
        const u32 count = 4 + program % 21;
        std::vector<u32> kinds(count);
        u32 random = program * 7919 + 1;
        for (u32& kind : kinds) {
            random = random * 1103515245 + 12345;
            kind = (random >> 16) % 3;
        }
        env.code_mem.clear();
        for (u32 i = 0; i < count; ++i) {
            env.code_mem.push_back(0x4EE08400 | (31 << 16) | (i << 5) | i);
        }
        for (u32 i = 0; i < count; ++i) {
            env.code_mem.push_back(ops[kinds[i]] | (i << 5) | i);
        }
        env.code_mem.push_back(0xD4000001);
        jit.InvalidateCacheRange(0, env.code_mem.size() * sizeof(u32));
        auto vectors = jit.GetVectors();
        for (u32 i = 0; i < 32; ++i) {
            vectors[i] = {u64{i + 1} * 0x9e3779b97f4a7c15, u64{i + 7} * 0xbf58476d1ce4e5b9};
        }
        vectors[30] = {0x0001fffe0003fffc, 0x0005fffa0007fff8};
        auto expected = vectors;
        for (u32 i = 0; i < count; ++i) {
            Vector& value = expected[i];
            value = {value[0] + vectors[31][0], value[1] + vectors[31][1]};
            switch (kinds[i]) {
            case 0:
                value = lanes(value, [](u16 a, u32) { return std::countl_zero(a); });
                break;
            case 1:
                value = lanes(value, [&](u16 a, u32 lane) {
                    const s32 shift = s8(vectors[30][lane / 4] >> (lane % 4 * 16));
                    return shift < 0 ? a >> -shift : a << shift;
                });
                break;
            default:
                value = lanes(value, [](u16 a, u32) {
                    return s16(a) < 0 ? 0 : std::min(s32{s16(a)} << 8, 0xffff);
                });
                break;
            }
        }
        jit.SetVectors(vectors);
        jit.SetPC(0);
        jit.Run();
        CHECK(jit.GetVectors() == expected);
    }
}

TEST_CASE("Dynarmic preserves carry when folding shifted ARM32 adds", "[dynarmic][jit-carry]") {
    for (const u32 operand : {0u, 0xbf7dd5fdu}) {
        ArmTestEnv env;
        Dynarmic::A32::UserConfig config{};
        config.callbacks = &env;
        config.code_cache_size = 8 * 1024 * 1024;
        Dynarmic::A32::Jit jit{config};
        env.code_mem = {0xe3a01aad, 0xe0914c41, 0xe0710422, 0xe0b43ac1, 0xe3740e4d, 0xeafffffe};
        env.ticks_left = env.code_mem.size();
        jit.SetCpsr(0x40000010);
        jit.Regs()[2] = operand;
        jit.Run();
        const u32 shifted = operand >> 8;
        const u32 expected_carry = shifted >= 0xad000;
        CHECK(jit.Regs()[0] == shifted - 0xad000);
        CHECK(jit.Regs()[4] == 0xad000);
        CHECK(jit.Regs()[3] == 0xad000 + expected_carry);
        CHECK((jit.Cpsr() & 0xf0000000) == 0);
        CHECK(jit.Regs()[15] == 20);
    }
}

TEST_CASE("Dynarmic preserves carry when adjacent add constants cancel", "[dynarmic][jit-carry]") {
    for (const bool wide : {false, true}) {
        for (const u64 carry : {0u, 1u}) {
            A64TestEnv env;
            Dynarmic::A64::UserConfig config{};
            config.callbacks = &env;
            config.code_cache_size = 8 * 1024 * 1024;
            Dynarmic::A64::Jit jit{config};
            env.code_mem = {0x11000404, 0x12800005, 0x6b02003f, 0x1a050083};
            if (wide) {
                for (auto& instruction : env.code_mem) {
                    instruction |= 0x80000000;
                }
            }
            env.code_mem.push_back(0x14000000);
            env.ticks_left = env.code_mem.size();
            const u64 initial = wide ? 0x1234567812345678ull : 0x12345678ull;
            jit.SetRegister(0, initial);
            jit.SetRegister(1, carry);
            jit.SetRegister(2, 1);
            jit.Run();
            INFO("64-bit: " << wide << ", carry: " << carry);
            CHECK(jit.GetRegister(3) == initial + carry);
            CHECK(jit.GetRegister(4) == initial + 1);
            CHECK(jit.GetRegister(5) == (wide ? ~u64{0} : u64{0xffffffff}));
            CHECK((jit.GetPstate() & 0xf0000000) == (carry ? 0x60000000 : 0x80000000));
            CHECK(jit.GetPC() == 16);
        }
    }
}
