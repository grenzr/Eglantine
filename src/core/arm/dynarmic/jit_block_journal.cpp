// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <system_error>
#include <vector>

#include "common/cityhash.h"
#include "common/logging.h"
#include "common/thread.h"
#include "core/arm/dynarmic/jit_block_journal.h"
#include "core/arm/stall_gate.h"
#include "dynarmic/interface/jit_stats.h"

namespace Core {

namespace {
constexpr std::array<char, 8> Magic{'E', 'G', 'L', 'J', 'I', 'T', 'B', '1'};
constexpr u64 PcMask = (u64{1} << 56) - 1;
constexpr auto WriteInterval = std::chrono::seconds{10};

struct Record {
    u64 descriptor;
    u32 first_word;
    u32 check;
};
static_assert(sizeof(Record) == 16);

u32 Check(const Record& record) {
    std::array<char, 12> bytes;
    std::memcpy(bytes.data(), &record.descriptor, 8);
    std::memcpy(bytes.data() + 8, &record.first_word, 4);
    return static_cast<u32>(Common::CityHash64(bytes.data(), bytes.size()));
}
}

JitBlockJournal::JitBlockJournal(u64 code_base, u64 code_size, PathSource path_source)
    : m_code_base{code_base}, m_code_size{code_size}, m_path_source{std::move(path_source)} {}

JitBlockJournal::~JitBlockJournal() {
    if (m_writer.joinable()) {
        m_writer.request_stop();
        m_writer.join();
    }
    Flush();
}

void JitBlockJournal::Note(u64 descriptor, u32 first_word) {
    const u64 pc = descriptor & PcMask;
    if (pc < m_code_base || pc - m_code_base >= m_code_size) {
        return;
    }
    std::call_once(m_open_once, [this] { Open(); });
    std::scoped_lock lock{m_mutex};
    Append({descriptor, first_word});
}

std::optional<JitBlockJournal::Block> JitBlockJournal::Next(std::size_t& cursor) const {
    if (cursor >= Size()) {
        return std::nullopt;
    }
    return At(cursor++);
}

std::optional<JitBlockJournal::Block> JitBlockJournal::Latest() const {
    const std::size_t size = Size();
    if (size == 0) {
        return std::nullopt;
    }
    return At(size - 1);
}

bool JitBlockJournal::Append(Block block) {
    const std::size_t index = m_size.load(std::memory_order_relaxed);
    if (index >= MaxBlocks) {
        return false;
    }
    auto& part = m_parts[index / PartBlocks];
    if (!part) {
        part = std::make_unique_for_overwrite<Block[]>(PartBlocks);
    }
    if (!m_known.insert(block.descriptor).second) {
        return false;
    }
    part[index % PartBlocks] = block;
    m_size.store(index + 1, std::memory_order_release);
    return true;
}

void JitBlockJournal::Open() {
    m_path = m_path_source ? m_path_source() : std::filesystem::path{};
    if (m_path.empty()) {
        return;
    }
    Load();
    m_writer = std::jthread{[this](std::stop_token token) { WriterLoop(token); }};
}

void JitBlockJournal::Load() {
    std::scoped_lock file_lock{m_file_mutex};
    std::ifstream in{m_path, std::ios::binary};
    if (!in) {
        m_rewrite = true;
        return;
    }
    std::array<char, 8> magic{};
    in.read(magic.data(), magic.size());
    m_rewrite = !in || magic != Magic;
    std::scoped_lock lock{m_mutex};
    while (!m_rewrite && Size() < MaxBlocks) {
        Record record{};
        in.read(reinterpret_cast<char*>(&record), sizeof(record));
        if (in.gcount() == 0) {
            break;
        }
        const u64 offset = record.descriptor & PcMask;
        if (in.gcount() != sizeof(record) || record.check != Check(record) ||
            offset >= m_code_size) {
            m_rewrite = true;
            break;
        }
        Append({(record.descriptor & ~PcMask) | (m_code_base + offset), record.first_word});
    }
    m_written = m_rewrite ? 0 : Size();
    m_loaded.store(Size(), std::memory_order_release);
    LOG_INFO(Core_ARM, "JIT journal: {} blocks known from earlier sessions", Size());
}

void JitBlockJournal::Flush() {
    std::scoped_lock file_lock{m_file_mutex};
    if (m_path.empty()) {
        return;
    }
    const std::size_t size = Size();
    std::vector<Record> records;
    records.reserve(size - m_written);
    for (std::size_t i = m_written; i < size; ++i) {
        const Block& block = At(i);
        Record record{(block.descriptor & ~PcMask) | ((block.descriptor & PcMask) - m_code_base),
                      block.first_word, 0};
        record.check = Check(record);
        records.push_back(record);
    }
    if (records.empty()) {
        return;
    }
    std::error_code error;
    std::filesystem::create_directories(m_path.parent_path(), error);
    std::ofstream out{m_path, std::ios::binary | (m_rewrite ? std::ios::trunc : std::ios::app)};
    if (m_rewrite) {
        out.write(Magic.data(), Magic.size());
    }
    out.write(reinterpret_cast<const char*>(records.data()),
              static_cast<std::streamsize>(records.size() * sizeof(Record)));
    out.close();
    if (!out) {
        LOG_WARNING(Core_ARM, "JIT journal: could not write the block list");
        m_rewrite = true;
        m_written = 0;
        return;
    }
    m_rewrite = false;
    m_written += records.size();
    const auto& stats = Dynarmic::g_jit_stats;
    LOG_INFO(Core_ARM,
             "JIT journal: {} blocks known, {} compiled on demand ({} ms), {} compiled ahead on "
             "idle cores ({} ms); {} of them while waiting for another core's compile, which held "
             "{} gate openings for {} us, {} past the limit",
             m_written, stats.blocks_compiled.load(std::memory_order_relaxed),
             stats.compile_ns.load(std::memory_order_relaxed) / 1'000'000,
             stats.blocks_compiled_ahead.load(std::memory_order_relaxed),
             stats.compile_ahead_ns.load(std::memory_order_relaxed) / 1'000'000,
             g_stall_gate_stats.blocks_helped.load(std::memory_order_relaxed),
             g_stall_gate_stats.held_opens.load(std::memory_order_relaxed),
             g_stall_gate_stats.held_ns.load(std::memory_order_relaxed) / 1'000,
             g_stall_gate_stats.late_opens.load(std::memory_order_relaxed));
}

void JitBlockJournal::WriterLoop(std::stop_token token) {
    Common::SetCurrentThreadName("JitJournal");
    while (!token.stop_requested()) {
        {
            std::unique_lock lock{m_wait_mutex};
            m_wait.wait_for(lock, token, WriteInterval, [] { return false; });
        }
        Flush();
    }
}

}
