// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/format.h>

#include "common/common_types.h"
#include "common/log_ring.h"

namespace Common::Log {

inline constexpr u32 SharedLogSlotCount = 1024;
inline constexpr u32 SharedLogPacketBytes = 4096;

struct alignas(64) SharedLogState {
    u64 write_sequence;
    u64 released_sequence;
    u64 reserved[6];
};

struct alignas(8) SharedLogSlot {
    alignas(8) u64 sequence;
    u32 length;
    u32 reserved;
    alignas(8) char data[SharedLogPacketBytes];
};

inline constexpr u64 SharedLogSlotsOffset =
    ((sizeof(SharedLogState) + 63) / 64) * 64;
inline constexpr u64 SharedLogTotalSize =
    SharedLogSlotsOffset + u64(SharedLogSlotCount) * sizeof(SharedLogSlot);

struct SharedLogLineView {
    const SharedLogSlot* slot = nullptr;
    u32 length = 0;
};

struct SharedLogBatch {
    u64 newest_sequence = 0;
    std::vector<SharedLogLineView> lines;
};

class SharedLogWriter {
public:
    SharedLogWriter() = default;
    ~SharedLogWriter();

    SharedLogWriter(const SharedLogWriter&) = delete;
    SharedLogWriter& operator=(const SharedLogWriter&) = delete;
    SharedLogWriter(SharedLogWriter&&) = delete;
    SharedLogWriter& operator=(SharedLogWriter&&) = delete;

    [[nodiscard]] bool Create(std::string name);
    void Close();
    [[nodiscard]] bool IsOpen() const;
    [[nodiscard]] bool IsShared() const;
    [[nodiscard]] const std::string& Name() const;
    [[nodiscard]] u64 NewestSequence() const;
    [[nodiscard]] u64 ReleasedSequence() const;

    [[nodiscard]] bool WriteLine(fmt::string_view format, fmt::format_args args);
    void SetConsumerActive(bool active);
    [[nodiscard]] u64 StopAccepting();
    [[nodiscard]] bool WaitReleased(u64 target, std::chrono::milliseconds timeout);
    [[nodiscard]] bool BeginBatch(u64 after_sequence, SharedLogBatch& batch);
    void Release(u64 sequence);
    [[nodiscard]] bool SaveSnapshot(const char* path) const;
#ifdef _WIN32
    [[nodiscard]] bool SaveSnapshot(const wchar_t* path) const;
#endif

private:
    void WaitForSpace(std::unique_lock<std::mutex>& lock);

    std::string name;
    void* mapping = nullptr;
    u64 mapping_size = 0;
    SharedLogState* state = nullptr;
    bool shared = false;
    bool accepting = true;
#ifdef _WIN32
    void* mapping_handle = nullptr;
#endif
    std::mutex producer_mutex;
    std::condition_variable space_cv;
    std::condition_variable drain_cv;
    bool consumer_active = false;
};

class SharedLogReader {
public:
    SharedLogReader() = default;
    ~SharedLogReader();

    SharedLogReader(const SharedLogReader&) = delete;
    SharedLogReader& operator=(const SharedLogReader&) = delete;
    SharedLogReader(SharedLogReader&&) = delete;
    SharedLogReader& operator=(SharedLogReader&&) = delete;

    [[nodiscard]] bool Open(std::string name);
    void Close();
    [[nodiscard]] bool IsOpen() const;
    [[nodiscard]] u64 NewestSequence() const;
    [[nodiscard]] std::vector<RingLine> Read(u64 after_sequence = 0) const;

private:
    std::string name;
    void* mapping = nullptr;
    u64 mapping_size = 0;
    const SharedLogState* state = nullptr;
    const SharedLogSlot* slots = nullptr;
#ifdef _WIN32
    void* mapping_handle = nullptr;
#endif
};

}
