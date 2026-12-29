// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/log_shm.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <new>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifndef __OPENORBIS__

static_assert(sizeof(Common::Log::SharedLogState) == 64);
static_assert(sizeof(Common::Log::SharedLogSlot) == 4112);
#if defined(__cpp_lib_atomic_ref)
static_assert(std::atomic_ref<u64>::is_always_lock_free);
static_assert(std::atomic_ref<u32>::is_always_lock_free);
#else
static_assert(__atomic_always_lock_free(sizeof(u64), nullptr));
static_assert(__atomic_always_lock_free(sizeof(u32), nullptr));
#endif
static_assert(offsetof(Common::Log::SharedLogSlot, sequence) % alignof(u64) == 0);
static_assert(offsetof(Common::Log::SharedLogSlot, length) % alignof(u32) == 0);
static_assert(offsetof(Common::Log::SharedLogSlot, data) % alignof(u64) == 0);

namespace Common::Log {

namespace {

#if defined(__cpp_lib_atomic_ref)
u64 LoadAtomic(const u64& value, std::memory_order order) {
    return std::atomic_ref<u64>(const_cast<u64&>(value)).load(order);
}

void StoreAtomic(u64& value, u64 new_value, std::memory_order order) {
    std::atomic_ref<u64>(value).store(new_value, order);
}

u64 LoadU64Relaxed(const u64& value) {
    return LoadAtomic(value, std::memory_order_relaxed);
}

void StoreU64Relaxed(u64& value, u64 new_value) {
    StoreAtomic(value, new_value, std::memory_order_relaxed);
}

u32 LoadU32Relaxed(const u32& value) {
    return std::atomic_ref<u32>(const_cast<u32&>(value)).load(std::memory_order_relaxed);
}

void StoreU32Relaxed(u32& value, u32 new_value) {
    std::atomic_ref<u32>(value).store(new_value, std::memory_order_relaxed);
}
#else
int BuiltinOrder(std::memory_order order) {
    switch (order) {
    case std::memory_order_relaxed:
        return __ATOMIC_RELAXED;
    case std::memory_order_consume:
        return __ATOMIC_CONSUME;
    case std::memory_order_acquire:
        return __ATOMIC_ACQUIRE;
    case std::memory_order_release:
        return __ATOMIC_RELEASE;
    case std::memory_order_acq_rel:
        return __ATOMIC_ACQ_REL;
    case std::memory_order_seq_cst:
        return __ATOMIC_SEQ_CST;
    }
    return __ATOMIC_RELAXED;
}

u64 LoadAtomic(const u64& value, std::memory_order order) {
    return __atomic_load_n(&value, BuiltinOrder(order));
}

void StoreAtomic(u64& value, u64 new_value, std::memory_order order) {
    __atomic_store_n(&value, new_value, BuiltinOrder(order));
}

u64 LoadU64Relaxed(const u64& value) {
    return __atomic_load_n(&value, __ATOMIC_RELAXED);
}

void StoreU64Relaxed(u64& value, u64 new_value) {
    __atomic_store_n(&value, new_value, __ATOMIC_RELAXED);
}

u32 LoadU32Relaxed(const u32& value) {
    return __atomic_load_n(&value, __ATOMIC_RELAXED);
}

void StoreU32Relaxed(u32& value, u32 new_value) {
    __atomic_store_n(&value, new_value, __ATOMIC_RELAXED);
}
#endif

u64 LoadSlotSequence(const SharedLogSlot& slot, std::memory_order order) {
    return LoadAtomic(slot.sequence, order);
}

void StoreSlotSequence(SharedLogSlot& slot, u64 value, std::memory_order order) {
    StoreAtomic(slot.sequence, value, order);
}

u32 LoadSlotLength(const SharedLogSlot& slot) {
    return LoadU32Relaxed(slot.length);
}

void StoreSlotLength(SharedLogSlot& slot, u32 value) {
    StoreU32Relaxed(slot.length, value);
}

void StoreSlotData(SharedLogSlot& slot, const char* data, std::size_t padded_length) {
    const std::size_t chunks = padded_length / sizeof(u64);
    const auto* source = reinterpret_cast<const u64*>(data);
    auto* destination = reinterpret_cast<u64*>(slot.data);
    for (std::size_t i = 0; i < chunks; ++i) {
        StoreU64Relaxed(destination[i], source[i]);
    }
}

void LoadSlotData(const SharedLogSlot& slot, char* destination_data, std::size_t padded_length) {
    const std::size_t chunks = padded_length / sizeof(u64);
    const auto* source = reinterpret_cast<const u64*>(slot.data);
    auto* destination = reinterpret_cast<u64*>(destination_data);
    for (std::size_t i = 0; i < chunks; ++i) {
        destination[i] = LoadU64Relaxed(source[i]);
    }
}

std::size_t PaddedLength(std::size_t length) {
    return (length + sizeof(u64) - 1) & ~(sizeof(u64) - 1);
}

constexpr std::size_t SnapshotMaxBytes = 256 * 1024;

#ifdef _WIN32
bool WriteSnapshotBytes(void* handle, const char* data, std::size_t length) {
    std::size_t written = 0;
    while (written < length) {
        DWORD count = 0;
        const DWORD chunk = static_cast<DWORD>(
            std::min<std::size_t>(length - written, 0x7fffffffu));
        if (!WriteFile(static_cast<HANDLE>(handle), data + written, chunk, &count, nullptr) ||
            count == 0) {
            return false;
        }
        written += count;
    }
    return true;
}
#else
bool WriteSnapshotBytes(int fd, const char* data, std::size_t length) {
    std::size_t written = 0;
    while (written < length) {
        const ssize_t count = ::write(fd, data + written, length - written);
        if (count <= 0) {
            return false;
        }
        written += static_cast<std::size_t>(count);
    }
    return true;
}
#endif

template <typename Handle>
bool SaveRingSnapshot(const SharedLogState* state, const SharedLogSlot* slots, Handle handle) {
    if (state == nullptr || slots == nullptr) {
        return false;
    }
    const u64 newest = LoadAtomic(state->write_sequence, std::memory_order_acquire);
    if (newest == 0) {
        return false;
    }
    const u64 oldest = newest >= SharedLogSlotCount ? newest - SharedLogSlotCount + 1 : 1;
    u64 start = newest + 1;
    std::size_t total = 0;
    const u64 count = newest - oldest + 1;
    for (u64 i = 0; i < count; ++i) {
        const u64 sequence = newest - i;
        const SharedLogSlot& slot = slots[(sequence - 1) & (SharedLogSlotCount - 1)];
        if (LoadSlotSequence(slot, std::memory_order_acquire) != sequence) {
            continue;
        }
        const u32 length = LoadSlotLength(slot);
        if (length > SharedLogPacketBytes) {
            continue;
        }
        if (total + length > SnapshotMaxBytes) {
            break;
        }
        total += length;
        start = sequence;
    }
    if (start > newest) {
        return false;
    }
    alignas(8) std::array<char, SharedLogPacketBytes> copy;
    for (u64 sequence = start; sequence <= newest; ++sequence) {
        const SharedLogSlot& slot = slots[(sequence - 1) & (SharedLogSlotCount - 1)];
        for (int attempt = 0; attempt < 4; ++attempt) {
            if (LoadSlotSequence(slot, std::memory_order_acquire) != sequence) {
                break;
            }
            const u32 length = LoadSlotLength(slot);
            if (length > SharedLogPacketBytes) {
                break;
            }
            LoadSlotData(slot, copy.data(), PaddedLength(length));
            std::atomic_thread_fence(std::memory_order_acquire);
            if (LoadSlotSequence(slot, std::memory_order_acquire) != sequence) {
                continue;
            }
            if (length != 0 && !WriteSnapshotBytes(handle, copy.data(), length)) {
                return false;
            }
            break;
        }
    }
    return true;
}

SharedLogSlot* SlotsFrom(void* base) {
    return reinterpret_cast<SharedLogSlot*>(static_cast<std::byte*>(base) +
                                            SharedLogSlotsOffset);
}

const SharedLogSlot* SlotsFrom(const void* base) {
    return reinterpret_cast<const SharedLogSlot*>(static_cast<const std::byte*>(base) +
                                                  SharedLogSlotsOffset);
}

SharedLogSlot& SlotFor(SharedLogSlot* slots, u64 sequence) {
    return slots[(sequence - 1) & (SharedLogSlotCount - 1)];
}

const SharedLogSlot& SlotFor(const SharedLogSlot* slots, u64 sequence) {
    return slots[(sequence - 1) & (SharedLogSlotCount - 1)];
}

#ifdef _WIN32
std::wstring WidenName(std::string_view name) {
    return std::wstring{name.begin(), name.end()};
}
#else
void UnlinkSharedObject(const std::string& name) {
#ifdef __ANDROID__
    ::unlink(name.c_str());
#else
    shm_unlink(name.c_str());
#endif
}
#endif

}

SharedLogWriter::~SharedLogWriter() {
    Close();
}

bool SharedLogWriter::Create(std::string object_name) {
    Close();
    if (object_name.empty()) {
        return false;
    }
#ifndef _WIN32
    if (object_name.front() != '/') {
        object_name.insert(object_name.begin(), '/');
    }
#endif

    for (int attempt = 0; attempt < 8; ++attempt) {
        std::string candidate = object_name;
        if (attempt > 0) {
            candidate += '_';
            candidate += std::to_string(attempt);
        }
#ifdef _WIN32
        const auto wide_name = WidenName(candidate);
        SetLastError(ERROR_SUCCESS);
        HANDLE handle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                           static_cast<DWORD>(SharedLogTotalSize >> 32),
                                           static_cast<DWORD>(SharedLogTotalSize & 0xffffffffu),
                                           wide_name.c_str());
        if (handle == nullptr) {
            continue;
        }
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(handle);
            continue;
        }
        void* view =
            MapViewOfFile(handle, FILE_MAP_ALL_ACCESS, 0, 0, static_cast<SIZE_T>(SharedLogTotalSize));
        if (view == nullptr) {
            CloseHandle(handle);
            continue;
        }
        mapping_handle = handle;
        mapping = view;
#else
#ifdef __ANDROID__
        const int fd = ::open(candidate.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
#else
        const int fd = shm_open(candidate.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
#endif
        if (fd == -1) {
            continue;
        }
        if (ftruncate(fd, static_cast<off_t>(SharedLogTotalSize)) != 0) {
            ::close(fd);
            UnlinkSharedObject(candidate);
            continue;
        }
        void* view = mmap(nullptr, SharedLogTotalSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        ::close(fd);
        if (view == MAP_FAILED) {
            UnlinkSharedObject(candidate);
            continue;
        }
        mapping = view;
#endif
        mapping_size = SharedLogTotalSize;
        shared = true;
        name = std::move(candidate);
        std::memset(mapping, 0, mapping_size);
        state = static_cast<SharedLogState*>(mapping);
        consumer_active = false;
        accepting = true;
        return true;
    }

    mapping = ::operator new(static_cast<std::size_t>(SharedLogTotalSize), std::align_val_t{64});
    mapping_size = SharedLogTotalSize;
    shared = false;
    name.clear();
    std::memset(mapping, 0, mapping_size);
    state = static_cast<SharedLogState*>(mapping);
    consumer_active = false;
    accepting = true;
    return true;
}

void SharedLogWriter::Close() {
    if (mapping == nullptr) {
        return;
    }
#ifdef _WIN32
    if (shared) {
        UnmapViewOfFile(mapping);
        if (mapping_handle != nullptr) {
            CloseHandle(static_cast<HANDLE>(mapping_handle));
            mapping_handle = nullptr;
        }
    } else {
        ::operator delete(mapping, std::align_val_t{64});
    }
#else
    if (shared && !name.empty()) {
        UnlinkSharedObject(name);
    }
    if (shared) {
        munmap(mapping, mapping_size);
    } else {
        ::operator delete(mapping, std::align_val_t{64});
    }
#endif
    mapping = nullptr;
    mapping_size = 0;
    state = nullptr;
    shared = false;
    accepting = false;
    name.clear();
    consumer_active = false;
}

bool SharedLogWriter::IsOpen() const {
    return state != nullptr;
}

bool SharedLogWriter::IsShared() const {
    return shared;
}

const std::string& SharedLogWriter::Name() const {
    return name;
}

u64 SharedLogWriter::NewestSequence() const {
    if (state == nullptr) {
        return 0;
    }
    return LoadAtomic(state->write_sequence, std::memory_order_acquire);
}

u64 SharedLogWriter::ReleasedSequence() const {
    if (state == nullptr) {
        return 0;
    }
    return LoadAtomic(state->released_sequence, std::memory_order_acquire);
}

void SharedLogWriter::WaitForSpace(std::unique_lock<std::mutex>& lock) {
    while (consumer_active && accepting) {
        const u64 written = LoadAtomic(state->write_sequence, std::memory_order_relaxed);
        const u64 released = LoadAtomic(state->released_sequence, std::memory_order_relaxed);
        if (written - released < SharedLogSlotCount) {
            return;
        }
        space_cv.wait(lock);
    }
}

bool SharedLogWriter::WriteLine(fmt::string_view format, fmt::format_args args) {
    if (state == nullptr) {
        return false;
    }

    std::unique_lock lock{producer_mutex};
    if (!accepting) {
        return false;
    }
    WaitForSpace(lock);
    if (!accepting) {
        return false;
    }

    const u64 sequence = LoadAtomic(state->write_sequence, std::memory_order_relaxed) + 1;
    SharedLogSlot& slot = SlotFor(SlotsFrom(mapping), sequence);
    StoreSlotSequence(slot, 0, std::memory_order_release);

    alignas(8) std::array<char, SharedLogPacketBytes> scratch;
    std::size_t length = 0;
    const auto result = fmt::vformat_to_n(scratch.data(), SharedLogPacketBytes, format, args);
    if (result.size <= SharedLogPacketBytes) {
        length = result.size;
    } else {
        std::string text = fmt::vformat(format, args);
        if (text.size() > SharedLogPacketBytes) {
            text.resize(SharedLogPacketBytes);
            text.back() = '\n';
        }
        std::memcpy(scratch.data(), text.data(), text.size());
        length = text.size();
    }
    const std::size_t padded = PaddedLength(length);
    if (length < padded) {
        std::memset(scratch.data() + length, 0, padded - length);
    }
    StoreSlotLength(slot, static_cast<u32>(length));
    StoreSlotData(slot, scratch.data(), padded);
    StoreSlotSequence(slot, sequence, std::memory_order_release);
    StoreAtomic(state->write_sequence, sequence, std::memory_order_release);
    return true;
}

bool SharedLogWriter::SaveSnapshot(const char* path) const {
#ifndef _WIN32
    if (state == nullptr || path == nullptr) {
        return false;
    }
    const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        return false;
    }
    const bool ok = SaveRingSnapshot(state, SlotsFrom(static_cast<const void*>(mapping)), fd);
    ::close(fd);
    if (!ok) {
        ::unlink(path);
    }
    return ok;
#else
    (void)path;
    return false;
#endif
}

#ifdef _WIN32
bool SharedLogWriter::SaveSnapshot(const wchar_t* path) const {
    if (state == nullptr || path == nullptr) {
        return false;
    }
    const HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    const bool ok = SaveRingSnapshot(state, SlotsFrom(static_cast<const void*>(mapping)), file);
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(path);
    }
    return ok;
}
#endif

void SharedLogWriter::SetConsumerActive(bool active) {
    std::scoped_lock lock{producer_mutex};
    consumer_active = active;
    if (!active) {
        space_cv.notify_all();
        drain_cv.notify_all();
    }
}

u64 SharedLogWriter::StopAccepting() {
    std::scoped_lock lock{producer_mutex};
    accepting = false;
    space_cv.notify_all();
    drain_cv.notify_all();
    if (state == nullptr) {
        return 0;
    }
    return LoadAtomic(state->write_sequence, std::memory_order_acquire);
}

bool SharedLogWriter::WaitReleased(u64 target, std::chrono::milliseconds timeout) {
    std::unique_lock lock{producer_mutex};
    if (target == 0) {
        return true;
    }
    return drain_cv.wait_for(lock, timeout, [&] {
        if (state == nullptr) {
            return true;
        }
        return LoadAtomic(state->released_sequence, std::memory_order_acquire) >= target ||
               !consumer_active;
    });
}

bool SharedLogWriter::BeginBatch(u64 after_sequence, SharedLogBatch& batch) {
    batch = {};
    if (state == nullptr) {
        return false;
    }

    std::scoped_lock lock{producer_mutex};
    const u64 newest = LoadAtomic(state->write_sequence, std::memory_order_relaxed);
    batch.newest_sequence = newest;
    if (newest <= after_sequence) {
        return false;
    }

    const u64 oldest =
        newest >= SharedLogSlotCount ? newest - SharedLogSlotCount + 1 : 1;
    const u64 begin = (std::max)(after_sequence + 1, oldest);
    const SharedLogSlot* slots = SlotsFrom(static_cast<const void*>(mapping));
    for (u64 sequence = begin; sequence <= newest; ++sequence) {
        const SharedLogSlot& slot = SlotFor(slots, sequence);
        if (LoadSlotSequence(slot, std::memory_order_acquire) != sequence) {
            continue;
        }
        const u32 length = LoadSlotLength(slot);
        if (length > SharedLogPacketBytes) {
            continue;
        }
        batch.lines.push_back({&slot, length});
    }
    return true;
}

void SharedLogWriter::Release(u64 sequence) {
    std::scoped_lock lock{producer_mutex};
    if (state == nullptr) {
        return;
    }
    const u64 written = LoadAtomic(state->write_sequence, std::memory_order_relaxed);
    const u64 target = (std::min)(sequence, written);
    if (target > LoadAtomic(state->released_sequence, std::memory_order_relaxed)) {
        StoreAtomic(state->released_sequence, target, std::memory_order_release);
        space_cv.notify_all();
        drain_cv.notify_all();
    }
}

SharedLogReader::~SharedLogReader() {
    Close();
}

bool SharedLogReader::Open(std::string object_name) {
    Close();
    if (object_name.empty()) {
        return false;
    }
#ifdef _WIN32
    const auto wide_name = WidenName(object_name);
    HANDLE handle = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, wide_name.c_str());
    if (handle == nullptr) {
        return false;
    }
    void* view =
        MapViewOfFile(handle, FILE_MAP_ALL_ACCESS, 0, 0, static_cast<SIZE_T>(SharedLogTotalSize));
    if (view == nullptr) {
        CloseHandle(handle);
        return false;
    }
    mapping_handle = handle;
    mapping = view;
#else
#ifdef __ANDROID__
    const int fd = ::open(object_name.c_str(), O_RDWR);
#else
    const int fd = shm_open(object_name.c_str(), O_RDWR, 0);
#endif
    if (fd == -1) {
        return false;
    }
    struct stat info {};
    if (fstat(fd, &info) != 0 || static_cast<u64>(info.st_size) < SharedLogTotalSize) {
        ::close(fd);
        return false;
    }
    void* view =
        mmap(nullptr, SharedLogTotalSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ::close(fd);
    if (view == MAP_FAILED) {
        return false;
    }
    mapping = view;
#endif
    mapping_size = SharedLogTotalSize;
    state = static_cast<const SharedLogState*>(mapping);
    slots = SlotsFrom(static_cast<const void*>(mapping));
    name = std::move(object_name);
    return true;
}

void SharedLogReader::Close() {
    if (mapping != nullptr) {
#ifdef _WIN32
        UnmapViewOfFile(mapping);
        if (mapping_handle != nullptr) {
            CloseHandle(static_cast<HANDLE>(mapping_handle));
            mapping_handle = nullptr;
        }
#else
        munmap(mapping, mapping_size);
#endif
    }
    mapping = nullptr;
    mapping_size = 0;
    state = nullptr;
    slots = nullptr;
    name.clear();
}

bool SharedLogReader::IsOpen() const {
    return state != nullptr;
}

u64 SharedLogReader::NewestSequence() const {
    if (state == nullptr) {
        return 0;
    }
    return LoadAtomic(state->write_sequence, std::memory_order_acquire);
}

std::vector<RingLine> SharedLogReader::Read(u64 after_sequence) const {
    std::vector<RingLine> result;
    if (state == nullptr) {
        return result;
    }
    const u64 newest = NewestSequence();
    if (newest <= after_sequence) {
        return result;
    }

    const u64 oldest =
        newest >= SharedLogSlotCount ? newest - SharedLogSlotCount + 1 : 1;
    const u64 begin = (std::max)(after_sequence + 1, oldest);
    alignas(8) std::array<char, SharedLogPacketBytes> copy;
    for (u64 sequence = begin; sequence <= newest; ++sequence) {
        const SharedLogSlot& slot = SlotFor(slots, sequence);
        for (int attempt = 0; attempt < 4; ++attempt) {
            if (LoadSlotSequence(slot, std::memory_order_acquire) != sequence) {
                break;
            }
            const u32 length = LoadSlotLength(slot);
            if (length > SharedLogPacketBytes) {
                break;
            }
            LoadSlotData(slot, copy.data(), PaddedLength(length));
            std::atomic_thread_fence(std::memory_order_acquire);
            if (LoadSlotSequence(slot, std::memory_order_acquire) != sequence) {
                continue;
            }
            std::string text{copy.data(), length};
            if (!text.empty() && text.back() == '\n') {
                text.pop_back();
            }
            result.push_back({sequence, std::move(text)});
            break;
        }
    }
    return result;
}

}

#endif
