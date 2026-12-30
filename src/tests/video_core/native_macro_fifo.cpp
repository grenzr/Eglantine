// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <span>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>

#ifdef ARCHITECTURE_x86_64
#include "video_core/macro_turing_jit.h"

namespace {
std::array<u32, 3> FifoInstruction(u32 method, bool end, u32 predicate = 0, u32 second_emit = 0) {
    std::array<u32, 3> bits{};
    const auto field = [&](u32 offset, u32 count, u32 value) {
        for (u32 bit = 0; bit < count; ++bit) {
            bits[(offset + bit) / 32] |= ((value >> bit) & 1) << ((offset + bit) % 32);
        }
    };
    field(0, 1, end);
    field(1, 4, predicate);
    field(5, 5, predicate ? 28 : 0);
    for (u32 lane = 0; lane < 2; ++lane) {
        field(15 + lane * 36, 5, 24);
        field(20 + lane * 36, 5, 24);
        field(25 + lane * 36, 5, 24);
    }
    field(30, 16, method);
    field(82, 3, 5);
    field(85, 4, 3);
    field(92, 4, second_emit);
    return {bits[2], bits[1], bits[0]};
}

void SetField(std::array<u32, 3>& bits, u32 offset, u32 count, u32 value) {
    for (u32 bit = 0; bit < count; ++bit) {
        bits[(offset + bit) / 32] |= ((value >> bit) & 1) << ((offset + bit) % 32);
    }
}

void AppendEndDelay(std::vector<u32>& code) {
    code.insert(code.end(), {0, 0, 0});
}

std::array<u32, 3> ReadEmitInstruction(u32 method, bool end) {
    std::array<u32, 3> bits{};
    SetField(bits, 0, 1, end ? 1U : 0U);
    SetField(bits, 10, 5, 22);
    SetField(bits, 15, 5, 24);
    SetField(bits, 20, 5, 28);
    SetField(bits, 25, 5, 24);
    SetField(bits, 30, 16, method);
    SetField(bits, 82, 3, 5);
    SetField(bits, 85, 4, 1);
    return {bits[2], bits[1], bits[0]};
}

std::array<u32, 3> EmitConstantInstruction(u32 method, u32 value, bool end) {
    std::array<u32, 3> bits{};
    SetField(bits, 0, 1, end ? 1U : 0U);
    SetField(bits, 30, 16, method);
    SetField(bits, 66, 16, value);
    SetField(bits, 82, 3, 5);
    SetField(bits, 85, 4, 6);
    return {bits[2], bits[1], bits[0]};
}
}

TEST_CASE("Predicated native macro pairs consume both loads before the delay slot",
          "[video_core][native_macro]") {
    std::vector<u32> code;
    for (const auto instruction : {FifoInstruction(0x2100, true, 1, 4),
                                   FifoInstruction(0x202, false)}) {
        code.insert(code.end(), instruction.begin(), instruction.end());
    }

    Tegra::TuringMacroInterpreter interpreter;
    std::array<u32, 0xc00> ram{};
    const auto read = [](u32) { return 0U; };
    using Writes = std::vector<std::pair<u32, u32>>;
    for (const bool batch : {false, true}) {
        Tegra::TuringMacroJit jit;
        jit.Prepare(code, 1, batch);
        for (u32 predicate : {0U, 1U}) {
            for (size_t count = 0; count <= 3; ++count) {
                CAPTURE(batch, predicate, count);
                std::vector<u32> fifo{predicate, 7, 9};
                fifo.resize(count);
                Writes expected;
                const auto reference =
                    interpreter.Execute(code, 0, fifo, read, [&](u32 method, u32 value) {
                        expected.emplace_back(method, value);
                        return true;
                    });
                Writes writes;
                const auto result = jit.Execute(
                    0, fifo, {}, ram, read,
                    [&](u32 method, u32 value) {
                        writes.emplace_back(method, value);
                        return true;
                    },
                    {.batch_emits = batch, .keep_state = batch});
                CHECK(result.success == (count == 3));
                CHECK(result.consumed == count);
                CHECK(result.error == reference.error);
                CHECK(writes == expected);
                if (count == 3 && !predicate) {
                    CHECK(writes == Writes{{0x100, 0}, {0x102, 7}, {0x202, 9}});
                }
            }
        }
    }
}

TEST_CASE("A native macro ADD with the zero register still clears carry for ADDC",
          "[video_core][native_macro]") {
    auto overflow = FifoInstruction(0x1100, true, 0, 2);
    auto zero = FifoInstruction(0x1200, false, 0, 2);
    overflow[2] |= (4U << 20) | (5U << 25);
    overflow[1] |= 1U << 14;
    zero[1] |= 1U << 14;
    std::vector<u32> code(overflow.begin(), overflow.end());
    code.insert(code.end(), zero.begin(), zero.end());
    Tegra::TuringMacroJit jit;
    jit.Prepare(code, 1);
    std::array<u32, 0xc00> ram{};
    std::vector<u32> fifo{~0U, 1, 7};
    std::vector<std::pair<u32, u32>> writes;
    const auto result = jit.Execute(
        0, fifo, ram, [](u32) { return 0U; },
        [&](u32 method, u32 value) {
            writes.emplace_back(method, value);
            return true;
        });
    REQUIRE(result.success);
    CHECK(writes == std::vector<std::pair<u32, u32>>{{0x100, ~0U}, {0x101, 1}, {0x200, 7},
                                                    {0x201, 0}});
}

TEST_CASE("Owned native macro FIFOs preserve loads across DMA appends and repeated calls",
          "[video_core][native_macro]") {
    std::vector<u32> code;
    for (const auto instruction : {FifoInstruction(0x158, false), FifoInstruction(0x200, true),
                                   FifoInstruction(0x201, false)}) {
        code.insert(code.end(), instruction.begin(), instruction.end());
    }
    Tegra::TuringMacroJit jit;
    jit.Prepare(code, 1);
    std::array<u32, 0xc00> ram{};
    std::vector<u32> parameters;
    std::vector<u32> reference;
    for (u32 invocation = 0; invocation < 1000; ++invocation) {
        const u32 count = 2 + invocation % 127;
        parameters.push_back(count);
        reference.assign(parameters.begin(), parameters.end());
        const auto run = [&](std::vector<u32>& input) {
            std::vector<std::pair<u32, u32>> writes;
            const auto result = jit.Execute(
                0, input, ram, [](u32) { return 0U; },
                [&](u32 method, u32 value) {
                    writes.emplace_back(method, value);
                    if (method == 0x158) {
                        for (u32 word = 0; word < value; ++word) {
                            input.push_back(invocation * 256 + word);
                        }
                    }
                    return true;
                });
            CHECK(result.success);
            CHECK(result.consumed == 3);
            return writes;
        };
        const auto expected = run(reference);
        const auto actual = run(parameters);
        REQUIRE(actual.size() == 3);
        CHECK(actual == expected);
        CHECK(parameters == reference);
        CHECK(actual[1] == std::pair<u32, u32>{0x200, invocation * 256});
        CHECK(actual[2] == std::pair<u32, u32>{0x201, invocation * 256 + 1});
        parameters.clear();
    }
}

TEST_CASE("Batched native macro emits and borrowed parameters match the plain path",
          "[video_core][native_macro]") {
    std::vector<u32> code;
    for (const auto instruction : {FifoInstruction(0x158, false), FifoInstruction(0x200, true),
                                   FifoInstruction(0x201, false)}) {
        code.insert(code.end(), instruction.begin(), instruction.end());
    }
    Tegra::TuringMacroJit plain;
    Tegra::TuringMacroJit batched;
    plain.Prepare(code, 1);
    batched.Prepare(code, 1, true);
    std::array<u32, 0xc00> ram{};
    for (u32 invocation = 0; invocation < 200; ++invocation) {
        const std::array<u32, 1> words{2 + invocation % 127};
        const auto run = [&](Tegra::TuringMacroJit& jit, bool batch, bool borrow) {
            std::vector<u32> fifo;
            if (!borrow) {
                fifo.assign(words.begin(), words.end());
            }
            std::vector<std::pair<u32, u32>> writes;
            const auto result = jit.Execute(
                0, fifo, borrow ? std::span<const u32>{words} : std::span<const u32>{}, ram,
                [](u32) { return 0U; },
                [&](u32 method, u32 value) {
                    writes.emplace_back(method, value);
                    if (method == 0x158) {
                        if (fifo.empty()) {
                            fifo.assign(words.begin(), words.end());
                        }
                        for (u32 word = 0; word < value; ++word) {
                            fifo.push_back(invocation * 256 + word);
                        }
                    }
                    return true;
                },
                {.batch_emits = batch, .keep_state = batch});
            CHECK(result.success);
            CHECK(result.consumed == 3);
            return writes;
        };
        const auto expected = run(plain, false, false);
        REQUIRE(expected.size() == 3);
        CHECK(run(batched, true, false) == expected);
        CHECK(run(batched, true, true) == expected);
        CHECK(run(plain, false, true) == expected);
    }
}
TEST_CASE("Native macro FastAccess direct register reads fall back by mask and limit",
          "[video_core][native_macro]") {
    const auto instruction = ReadEmitInstruction(0x201, true);
    std::vector<u32> code(instruction.begin(), instruction.end());
    AppendEndDelay(code);
    Tegra::TuringMacroJit jit;
    jit.Prepare(code, 1);
    std::array<u32, 0x800> regs{};
    regs[0x200] = 0xabc;
    std::array<u8, 0x800> read_mask{};
    read_mask[0x200] = 1;
    std::array<u32, 0xc00> ram{};
    std::vector<u32> parameters{0x200};
    std::vector<std::pair<u32, u32>> writes;
    u32 read_calls{};
    const auto read = [&](u32) -> u32 {
        ++read_calls;
        return 0xdead;
    };
    const auto emit = [&](u32 method, u32 value) {
        writes.emplace_back(method, value);
        return true;
    };
    Tegra::TuringMacroJit::FastAccess fast{};
    fast.regs = regs.data();
    fast.read_mask = read_mask.data();
    fast.regs_limit = static_cast<u32>(regs.size());
    auto result = jit.Execute(0, parameters, ram, read, emit, fast);
    REQUIRE(result.success);
    CHECK(writes == std::vector<std::pair<u32, u32>>{{0x201, 0xabc}});
    CHECK(read_calls == 0);

    writes.clear();
    read_mask[0x200] = 0;
    result = jit.Execute(0, parameters, ram, read, emit, fast);
    REQUIRE(result.success);
    CHECK(writes == std::vector<std::pair<u32, u32>>{{0x201, 0xdead}});
    CHECK(read_calls == 1);

    writes.clear();
    read_mask[0x200] = 1;
    fast.regs_limit = 0x200;
    result = jit.Execute(0, parameters, ram, read, emit, fast);
    REQUIRE(result.success);
    CHECK(writes == std::vector<std::pair<u32, u32>>{{0x201, 0xdead}});
    CHECK(read_calls == 2);
}

TEST_CASE("Native macro FastAccess skip masks follow shadow and control semantics",
          "[video_core][native_macro]") {
    const auto instruction = FifoInstruction(0x200, true);
    std::vector<u32> code(instruction.begin(), instruction.end());
    AppendEndDelay(code);
    Tegra::TuringMacroJit jit;
    jit.Prepare(code, 1);
    std::array<u32, 0x800> regs{};
    std::array<u32, 0x800> shadow{};
    std::array<u8, 0x800> skip_mask{};
    regs[0x200] = 5;
    shadow[0x200] = 5;
    skip_mask[0x200] = 1;
    std::array<u32, 0xc00> ram{};
    const auto run = [&](u32 value, bool use_shadow, u32& calls) {
        std::vector<u32> fifo{value};
        std::vector<std::pair<u32, u32>> writes;
        Tegra::TuringMacroJit::FastAccess fast{};
        fast.regs = regs.data();
        fast.shadow = use_shadow ? shadow.data() : nullptr;
        fast.skip_mask = skip_mask.data();
        fast.regs_limit = static_cast<u32>(regs.size());
        const auto result = jit.Execute(
            0, fifo, ram, [](u32) { return 0U; },
            [&](u32 method, u32 argument) {
                ++calls;
                writes.emplace_back(method, argument);
                return true;
            },
            fast);
        REQUIRE(result.success);
        return writes;
    };
    u32 calls{};
    CHECK(run(5, true, calls).empty());
    CHECK(calls == 0);
    CHECK(run(4, true, calls) == std::vector<std::pair<u32, u32>>{{0x200, 4}});
    CHECK(calls == 1);
    shadow[0x200] = 4;
    CHECK(run(5, true, calls) == std::vector<std::pair<u32, u32>>{{0x200, 5}});
    CHECK(calls == 2);
    CHECK(run(5, false, calls).empty());
    CHECK(calls == 2);
    regs[0x200] = 4;
    CHECK(run(5, false, calls) == std::vector<std::pair<u32, u32>>{{0x200, 5}});
    CHECK(calls == 3);
    skip_mask[0x200] = 0;
    CHECK(run(4, false, calls) == std::vector<std::pair<u32, u32>>{{0x200, 4}});
    CHECK(calls == 4);

    const std::array<u32, 3> control = FifoInstruction(0x124, false);
    const std::array<u32, 3> target = FifoInstruction(0x200, true);
    std::vector<u32> control_code(control.begin(), control.end());
    control_code.insert(control_code.end(), target.begin(), target.end());
    AppendEndDelay(control_code);
    jit.Prepare(control_code, 2);
    std::vector<u32> fifo{1, 4};
    std::vector<std::pair<u32, u32>> control_writes;
    regs[0x200] = 4;
    skip_mask[0x200] = 1;
    skip_mask[0x124] = 0;
    Tegra::TuringMacroJit::FastAccess fast{};
    fast.regs = regs.data();
    fast.shadow = nullptr;
    fast.skip_mask = skip_mask.data();
    fast.regs_limit = static_cast<u32>(regs.size());
    fast.control_method = 0x124;
    const auto control_result = jit.Execute(
        0, fifo, ram, [](u32) { return 0U; },
        [&](u32 method, u32 argument) {
            control_writes.emplace_back(method, argument);
            return true;
        },
        fast);
    REQUIRE(control_result.success);
    CHECK(control_writes ==
          std::vector<std::pair<u32, u32>>{{0x124, 1}, {0x200, 4}});
}

TEST_CASE("Native macro batched emits do not skip against stale registers",
          "[video_core][native_macro]") {
    const std::array<u32, 3> first = FifoInstruction(0x200, false);
    const std::array<u32, 3> second = FifoInstruction(0x200, true);
    std::vector<u32> code(first.begin(), first.end());
    code.insert(code.end(), second.begin(), second.end());
    AppendEndDelay(code);
    Tegra::TuringMacroJit jit;
    jit.Prepare(code, 1, true);
    std::array<u32, 0x800> regs{};
    std::array<u32, 0x800> shadow{};
    std::array<u8, 0x800> skip_mask{};
    regs[0x200] = 3;
    shadow[0x200] = 3;
    skip_mask[0x200] = 1;
    std::array<u32, 0xc00> ram{};
    std::vector<u32> fifo{5, 3};
    std::vector<std::pair<u32, u32>> pairs;
    const auto batch = [](Tegra::TuringMacroJit::State* state, const u32* data, u32 count) {
        auto* out = static_cast<std::vector<std::pair<u32, u32>>*>(state->user);
        for (u32 i = 0; i < count; ++i) {
            out->emplace_back(data[i * 2], data[i * 2 + 1]);
        }
    };
    const auto scalar = +[](Tegra::TuringMacroJit::State*, u32, u32) { return true; };
    const auto read = +[](Tegra::TuringMacroJit::State*, u32) -> u32 { return 0U; };
    Tegra::TuringMacroJit::FastAccess fast{};
    fast.regs = regs.data();
    fast.shadow = shadow.data();
    fast.skip_mask = skip_mask.data();
    fast.regs_limit = static_cast<u32>(regs.size());
    const auto result = jit.ExecuteRaw(
        0, fifo, {}, ram, &pairs, scalar, read, batch, fast,
        Tegra::TuringMacroJit::Options{.batch_emits = true, .keep_state = true});
    REQUIRE(result.success);
    CHECK(pairs == std::vector<std::pair<u32, u32>>{{0x200, 5}, {0x200, 3}});
}

TEST_CASE("Native macro ExecuteRaw uses a raw context and flushes before reads",
          "[video_core][native_macro]") {
    struct RawContext {
        std::array<u32, 0x800> regs{};
        std::vector<u32> reads;
        std::vector<std::pair<u32, u32>> writes;
    };
    const auto raw_emit = +[](Tegra::TuringMacroJit::State* state, u32 method, u32 value) {
        auto* ctx = static_cast<RawContext*>(state->user);
        ctx->writes.emplace_back(method, value);
        if (method < ctx->regs.size()) {
            ctx->regs[method] = value;
        }
        return true;
    };
    const auto raw_read = +[](Tegra::TuringMacroJit::State* state, u32 address) -> u32 {
        auto* ctx = static_cast<RawContext*>(state->user);
        ctx->reads.push_back(address);
        return address < ctx->regs.size() ? ctx->regs[address] : 0U;
    };
    const auto raw_batch = +[](Tegra::TuringMacroJit::State* state, const u32* pairs,
                               u32 count) {
        auto* ctx = static_cast<RawContext*>(state->user);
        for (u32 i = 0; i < count; ++i) {
            const u32 method = pairs[i * 2];
            const u32 value = pairs[i * 2 + 1];
            ctx->writes.emplace_back(method, value);
            if (method < ctx->regs.size()) {
                ctx->regs[method] = value;
            }
        }
    };
    const auto read_instruction = ReadEmitInstruction(0x201, true);
    std::vector<u32> read_code(read_instruction.begin(), read_instruction.end());
    AppendEndDelay(read_code);
    Tegra::TuringMacroJit jit;
    jit.Prepare(read_code, 1);
    std::array<u32, 0xc00> ram{};
    std::array<u8, 0x800> read_mask{};
    read_mask[0x200] = 1;
    RawContext ctx;
    ctx.regs[0x200] = 0x55;
    const std::array<u32, 1> initial{0x200};
    std::vector<u32> fifo;
    Tegra::TuringMacroJit::FastAccess fast{};
    fast.regs = ctx.regs.data();
    fast.read_mask = read_mask.data();
    fast.regs_limit = static_cast<u32>(ctx.regs.size());
    auto result = jit.ExecuteRaw(0, std::span<const u32>{initial}, fifo, ram, &ctx, raw_emit,
                                 raw_read, fast);
    REQUIRE(result.success);
    CHECK(ctx.reads.empty());
    CHECK(ctx.writes == std::vector<std::pair<u32, u32>>{{0x201, 0x55}});

    const std::array<u32, 3> emit_instruction = EmitConstantInstruction(0x200, 7, false);
    std::vector<u32> code(emit_instruction.begin(), emit_instruction.end());
    code.insert(code.end(), read_instruction.begin(), read_instruction.end());
    AppendEndDelay(code);
    jit.Prepare(code, 2, true);
    ctx = {};
    ctx.regs[0x200] = 3;
    std::vector<u32> batch_fifo{0x200};
    fast.regs = ctx.regs.data();
    fast.read_mask = read_mask.data();
    fast.regs_limit = static_cast<u32>(ctx.regs.size());
    result = jit.ExecuteRaw(
        0, batch_fifo, {}, ram, &ctx, raw_emit, raw_read, raw_batch, fast,
        Tegra::TuringMacroJit::Options{.batch_emits = true, .keep_state = true});
    REQUIRE(result.success);
    CHECK(ctx.reads == std::vector<u32>{0x200});
    CHECK(ctx.writes == std::vector<std::pair<u32, u32>>{{0x200, 7}, {0x201, 7}});
}

#endif
