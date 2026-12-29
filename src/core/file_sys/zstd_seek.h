// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <condition_variable>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <stop_token>
#include <unordered_map>
#include <vector>

#include "common/common_types.h"

namespace FileSys {

class ZstdSeekReader {
public:
    using ReadFn = std::function<bool(u64 position, std::span<u8> out)>;

    enum class State : u8 {
        Indexing,
        Ready,
        Unsuitable,
        Stopped,
    };

    struct Stats {
        u64 blocks{};
        u64 compressed_blocks{};
        u64 compressed_bytes{};
        u64 decoded_blocks{};
        u64 largest_closure{};
    };

    static constexpr std::size_t DefaultCacheBytes = 128 * 1024 * 1024;

    ZstdSeekReader(ReadFn read_, u64 extent_size_, u64 size_,
                   std::size_t cache_bytes_ = DefaultCacheBytes);
    ~ZstdSeekReader();

    State BuildIndex(std::stop_token stop, std::size_t threads, bool limit_compressed = true);

    void Cancel();

    std::optional<std::size_t> Read(u64 offset, std::span<u8> out);

    std::vector<u8> SaveIndex() const;
    bool LoadIndex(std::span<const u8> data);

    State GetState() const;
    u64 IndexedBytes() const;
    Stats GetStats() const;

private:
    enum class BlockType : u8 {
        Raw = 0,
        Rle = 1,
        Compressed = 2,
        Chunk = 3,
    };

    struct Block {
        u64 position{};
        u64 output{};
        u32 stored{};
        u32 size{};
        u32 compressed_index{};
        BlockType type{};
    };

    struct CompressedInfo {
        u32 block{};
        std::array<u32, 3> repeats{};
        std::array<u32, 4> tables{};
    };

    struct ShiftedChunks {
        std::vector<Block> parts;
        u32 count{};
    };

    struct Tables;
    struct TableSet;
    struct Parsed;
    struct Checkpoint;
    class Walker;
    enum class WalkResult : u8;
    using Bytes = std::shared_ptr<const std::vector<u8>>;
    using LocalBlocks = std::unordered_map<u32, Bytes>;

    bool ParseFrameHeader();
    bool AppendBlock(BlockType type, u64 position, u32 field, bool last,
                     std::span<const u8> payload);
    void AppendChunks(u64 position, u64 stride, std::size_t count);
    bool MayProbe() const;
    void SaveCheckpoint(u64 position);
    void RestoreCheckpoint();
    void Finish(State result);

    bool Parse(std::span<const u8> payload, const std::array<u32, 3>& repeats,
               const TableSet* inherited, Parsed& out, bool want_literals) const;
    std::shared_ptr<const Tables> GetTables(u32 compressed_index);
    bool ParseStored(u32 compressed_index, Parsed& out, bool want_literals);

    Block BlockAt(u32 index) const;
    CompressedInfo InfoAt(u32 index) const;
    u32 FindBlock(u64 output) const;

    Bytes CachedBlock(u32 index);
    void InsertBlock(u32 index, const Bytes& data);
    Bytes GetBlock(u32 index);
    Bytes LoadPlain(u32 index);
    Bytes LoadShifted(u32 index);
    std::shared_ptr<const ShiftedChunks> FindShifted(u32 index);
    std::shared_ptr<const ShiftedChunks> WalkShifted(u32 first, u32 index);
    std::optional<std::size_t> ReadChunks(u32 index, u64 offset, std::span<u8> out);
    Bytes DecodeCompressed(u32 index, const LocalBlocks& local);

    ReadFn read;
    u64 extent_size;
    u64 size;
    std::size_t cache_bytes;

    u64 window_size{};
    u32 block_limit{};
    u32 header_size{};

    mutable std::shared_mutex index_mutex;
    std::condition_variable_any index_changed;
    std::vector<Block> blocks;
    std::vector<CompressedInfo> compressed;
    std::array<u32, 3> next_repeats{1, 4, 8};
    std::array<u32, 4> next_tables{};
    std::unique_ptr<TableSet> index_tables;
    std::unique_ptr<Checkpoint> checkpoint;
    u64 indexed{};
    u64 confirmed{};
    u64 wanted{};
    bool dense{};
    u64 compressed_total{};
    State state{State::Indexing};

    std::mutex cache_mutex;
    std::list<std::pair<u32, Bytes>> lru;
    std::unordered_map<u32, std::list<std::pair<u32, Bytes>>::iterator> cached;
    std::size_t cached_bytes{};
    std::list<std::pair<u32, std::shared_ptr<const Tables>>> table_lru;
    u64 decoded_blocks{};
    u64 largest_closure{};
    std::map<u32, std::shared_ptr<const ShiftedChunks>> shifted;
};

}
