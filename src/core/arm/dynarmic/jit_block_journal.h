// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_set>

#include "common/common_types.h"

namespace Core {

class JitBlockJournal {
public:
    struct Block {
        u64 descriptor;
        u32 first_word;
    };

    using PathSource = std::function<std::filesystem::path()>;

    static constexpr std::size_t MaxBlocks = std::size_t{1} << 20;

    explicit JitBlockJournal(u64 code_base, u64 code_size, PathSource path_source);
    ~JitBlockJournal();

    JitBlockJournal(const JitBlockJournal&) = delete;
    JitBlockJournal& operator=(const JitBlockJournal&) = delete;

    void Note(u64 descriptor, u32 first_word);

    [[nodiscard]] std::optional<Block> Next(std::size_t& cursor) const;

    [[nodiscard]] std::optional<Block> Latest() const;

    [[nodiscard]] std::size_t Size() const {
        return m_size.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::size_t LoadedFromDisk() const {
        return m_loaded.load(std::memory_order_acquire);
    }

    void Flush();

private:
    static constexpr std::size_t PartBlocks = 4096;

    [[nodiscard]] const Block& At(std::size_t index) const {
        return m_parts[index / PartBlocks][index % PartBlocks];
    }
    void Open();
    void Load();
    void WriterLoop(std::stop_token token);
    bool Append(Block block);

    const u64 m_code_base;
    const u64 m_code_size;
    const PathSource m_path_source;

    std::once_flag m_open_once;
    std::filesystem::path m_path;

    std::mutex m_mutex;
    std::array<std::unique_ptr<Block[]>, MaxBlocks / PartBlocks> m_parts;
    std::unordered_set<u64> m_known;
    std::atomic<std::size_t> m_size{};
    std::atomic<std::size_t> m_loaded{};

    std::mutex m_file_mutex;
    std::size_t m_written{};
    bool m_rewrite{};

    std::mutex m_wait_mutex;
    std::condition_variable_any m_wait;
    std::jthread m_writer;
};

}
