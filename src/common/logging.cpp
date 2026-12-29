// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2014 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <climits>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <regex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(__ANDROID__)
#include <android/log.h>
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

#include <boost/algorithm/string/replace.hpp>
#include <fmt/ranges.h>

#include "common/exception_boundary.h"
#include "common/fs/file.h"
#include "common/fs/fs.h"
#include "common/fs/fs_paths.h"
#include "common/fs/path_util.h"
#include "common/literals.h"
#include "common/log_ring.h"
#include "common/log_shm.h"
#include "common/polyfill_thread.h"
#include "common/terminate_handler.h"
#include "common/thread.h"

#include "common/logging.h"
#include "common/settings.h"
#include "common/string_util.h"
#include "common/bounded_threadsafe_queue.h"

namespace Common::Log {

struct Entry {
    char const* message = nullptr;
    size_t message_len = 0;
    std::chrono::microseconds timestamp;
    Class log_class{};
    Level log_level{};
    const char* filename = nullptr;
    const char* function = nullptr;
    uint32_t line_num = 0;
};

namespace {

const char* GetLogClassName(Class log_class) {
    switch (log_class) {
#define CLS(x) case Class::x: return #x;
#define SUB(x, y) case Class::x##_##y: return #x "." #y;
#include "common/log_classes.inc"
#undef CLS
#undef SUB
    default: return "?";
    }
}

const char* GetLevelName(Level log_level) {
    switch (log_level) {
#define LVL(x) case Level::x: return #x;
    LVL(Trace)
    LVL(Debug)
    LVL(Info)
    LVL(Warning)
    LVL(Error)
    LVL(Critical)
#undef LVL
    default: return "?";
    }
}

constexpr char LogLineFormat[] = "[{:4d}.{:06d}] {} <{}> {}:{}:{}: {}\n";

std::string FormatLogMessage(const Entry& entry) {
    if (!entry.filename) return "";
    auto const time_seconds = uint32_t(entry.timestamp.count() / 1000000);
    auto const time_fractional = uint32_t(entry.timestamp.count() % 1000000);
    auto const class_name = GetLogClassName(entry.log_class);
    auto const level_name = GetLevelName(entry.log_level);
    return fmt::format(LogLineFormat, time_seconds, time_fractional, class_name, level_name, entry.filename, entry.line_num, entry.function, entry.message);
}

const std::string& CensorUsername() {
#ifdef __ANDROID__
    static const std::string empty;
    return empty;
#else
    static const std::string username = []() -> std::string {
        for (const auto var : {"LOGNAME", "USERNAME", "USER"}) {
            if (const char* const value = ::getenv(var); value != nullptr && value[0] != '\0') {
                return std::string{value};
            }
        }
        return {};
    }();
    return username;
#endif
}

template <typename It>
Level GetLevelByName(const It begin, const It end) {
    for (u32 i = 0; i < u32(Level::Count); ++i) {
        const char* level_name = GetLevelName(Level(i));
        if (Common::ComparePartialString(begin, end, level_name))
            return Level(i);
    }
    return Level::Count;
}

template <typename It>
Class GetClassByName(const It begin, const It end) {
    for (u32 i = 0; i < u32(Class::Count); ++i) {
        const char* level_name = GetLogClassName(Class(i));
        if (Common::ComparePartialString(begin, end, level_name))
            return Class(i);
    }
    return Class::Count;
}

template <typename Iterator>
bool ParseFilterRule(Filter& instance, Iterator begin, Iterator end) {
    auto level_separator = std::find(begin, end, ':');
    if (level_separator == end) {
        LOG_ERROR(Log, "Invalid log filter. Must specify a log level after `:`: {}", std::string(begin, end));
        return false;
    }
    const Level level = GetLevelByName(level_separator + 1, end);
    if (level == Level::Count) {
        LOG_ERROR(Log, "Unknown log level in filter: {}", std::string(begin, end));
        return false;
    }
    if (Common::ComparePartialString(begin, level_separator, "*")) {
        instance.class_levels.fill(level);
        return true;
    }
    const Class log_class = GetClassByName(begin, level_separator);
    if (log_class == Class::Count) {
        LOG_ERROR(Log, "Unknown log class in filter: {}", std::string(begin, end));
        return false;
    }
    instance.SetClassLevel(log_class, level);
    return true;
}

constexpr const char* TrimSourcePath(std::string_view source) noexcept {
    const auto rfind = [source](const std::string_view match) {
        return source.rfind(match) == source.npos ? 0 : (source.rfind(match) + match.size());
    };
    auto idx = (std::max)({rfind("src/"), rfind("src\\"), rfind("../"), rfind("..\\")});
    return source.data() + idx;
}

struct Backend {
    virtual ~Backend() noexcept = default;
    virtual void Write(const Entry& entry) noexcept = 0;
    virtual void Flush() noexcept = 0;
};

struct DirectFormatArgs {
    const char *class_name;
    const char *level_name;
    uint32_t time_seconds;
    uint32_t time_fractional;
};
[[nodiscard]] inline DirectFormatArgs GetDirectFormatArgs(Entry const& entry) noexcept {
    return {
        .class_name = GetLogClassName(entry.log_class),
        .level_name = GetLevelName(entry.log_level),
        .time_seconds = uint32_t(entry.timestamp.count() / 1000000),
        .time_fractional = uint32_t(entry.timestamp.count() % 1000000),
    };
}

struct ColorConsoleBackend final : public Backend {
#ifdef _WIN32
    explicit ColorConsoleBackend() noexcept {
        console_handle = GetStdHandle(STD_ERROR_HANDLE);
        GetConsoleScreenBufferInfo(console_handle, &original_info);
    }
    ~ColorConsoleBackend() noexcept override = default;
    void Restore() noexcept {
        SetConsoleTextAttribute(console_handle, original_info.wAttributes);
    }
    void Write(const Entry& entry) noexcept override {
        if (enabled && console_handle != INVALID_HANDLE_VALUE) {
            WORD color = WORD([&entry]() {
                switch (entry.log_level) {
                case Level::Debug: return FOREGROUND_GREEN | FOREGROUND_BLUE;
                case Level::Info: return FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
                case Level::Warning: return FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
                case Level::Error: return FOREGROUND_RED | FOREGROUND_INTENSITY;
                case Level::Critical: return FOREGROUND_RED | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
                default: break;
                }
                return FOREGROUND_INTENSITY;
            }());
            SetConsoleTextAttribute(console_handle, color);
            auto const df = GetDirectFormatArgs(entry);
            fmt::memory_buffer line;
            fmt::format_to(fmt::appender(line), "[{:4d}.{:06d}] {} <{}> {}:{}:{}: ", df.time_seconds, df.time_fractional, df.class_name, df.level_name, entry.filename, entry.line_num, entry.function);
            line.append(entry.message, entry.message + entry.message_len);
            line.push_back('\n');
            std::fwrite(line.data(), 1, line.size(), stdout);
        }
    }
    void Flush() noexcept override {}
    CONSOLE_SCREEN_BUFFER_INFO original_info = {};
    HANDLE console_handle = INVALID_HANDLE_VALUE;
    std::atomic_bool enabled = false;
#else
    explicit ColorConsoleBackend() noexcept {}
    ~ColorConsoleBackend() noexcept override = default;
    void Restore() noexcept {}
    void Write(const Entry& entry) noexcept override {
        if (enabled) {
            auto const color_str = [&entry]() -> const char* {
                switch (entry.log_level) {
                case Level::Debug: return "[0;36m";
                case Level::Info: return "[0;37m";
                case Level::Warning: return "[1;33m";
                case Level::Error: return "[1;31m";
                case Level::Critical: return "[1;35m";
                default: return "[1;30m";
                }
            }();
            auto const df = GetDirectFormatArgs(entry);
            char buffer[256];
            auto result = fmt::format_to_n(buffer, sizeof(buffer) - 1, "\x1b{}[{:4d}.{:06d}] {} <{}> {}:{}:{}: ", color_str, df.time_seconds, df.time_fractional, df.class_name, df.level_name, entry.filename, entry.line_num, entry.function, entry.message);
            std::fwrite(buffer, 1, (std::min)(sizeof(buffer) - 1, result.size), stdout);
            std::fwrite(entry.message, 1, entry.message_len, stdout);
            std::fwrite("\x1b[0m\n", 1, sizeof("\x1b[0m\n"), stdout);
        }
    }
    void Flush() noexcept override {}
    std::atomic_bool enabled = false;
#endif
};

#ifndef __OPENORBIS__
constexpr std::string_view SharedLogMetadataPrefix = "eglantine_log_";
constexpr std::string_view SharedLogMetadataSuffix = ".meta";

std::filesystem::path SharedLogMetadataPath(const std::filesystem::path& log_dir, u64 pid) {
    return log_dir / (std::string{SharedLogMetadataPrefix} + std::to_string(pid) +
                      std::string{SharedLogMetadataSuffix});
}

std::string SharedLogObjectName(const std::filesystem::path& log_dir, u64 pid) {
#ifdef _WIN32
    (void)log_dir;
    return "Local\\EglantineLog_" + std::to_string(pid);
#elif defined(__ANDROID__)
    return Common::FS::PathToUTF8String(log_dir /
                                         ("eglantine_log_" + std::to_string(pid) + ".shm"));
#else
    (void)log_dir;
    return "/eglantine_log_" + std::to_string(pid);
#endif
}

u64 CurrentProcessId() {
#ifdef _WIN32
    return static_cast<u64>(GetCurrentProcessId());
#else
    return static_cast<u64>(getpid());
#endif
}

bool ProcessAlive(u64 pid) {
    if (pid == 0) {
        return false;
    }
#ifdef _WIN32
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (handle != nullptr) {
        CloseHandle(handle);
        return true;
    }
    return GetLastError() == ERROR_ACCESS_DENIED;
#else
    return kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
#endif
}

void CleanupStaleSharedLogs(const std::filesystem::path& log_dir, u64 current_pid) {
    std::error_code error;
    for (std::filesystem::directory_iterator it{log_dir, error}, end; !error && it != end;
         it.increment(error)) {
        std::error_code entry_error;
        if (!it->is_regular_file(entry_error)) {
            continue;
        }
        const std::string filename = it->path().filename().string();
        if (!filename.starts_with(SharedLogMetadataPrefix) ||
            !filename.ends_with(SharedLogMetadataSuffix)) {
            continue;
        }
        std::ifstream input{it->path(), std::ios::binary};
        if (!input) {
            continue;
        }
        std::string tag;
        std::string object_name;
        u64 old_pid = 0;
        u64 old_size = 0;
        if (!(input >> tag >> object_name >> old_pid >> old_size) || tag != "v1") {
            continue;
        }
        if (old_pid != current_pid && old_pid != 0 && ProcessAlive(old_pid)) {
            continue;
        }
#ifndef _WIN32
#ifdef __ANDROID__
        const std::string log_prefix = Common::FS::PathToUTF8String(log_dir);
        if (!object_name.empty() && object_name.starts_with(log_prefix)) {
            ::unlink(object_name.c_str());
        }
#else
        if (object_name.starts_with("/eglantine_log_")) {
            shm_unlink(object_name.c_str());
        }
#endif
#endif
        std::error_code remove_error;
        std::filesystem::remove(it->path(), remove_error);
    }
}

void WriteSharedLogMetadata(const std::filesystem::path& metadata_path, const SharedLogWriter& writer,
                            u64 pid) {
    if (!writer.IsShared()) {
        return;
    }
    std::ofstream output{metadata_path, std::ios::binary | std::ios::trunc};
    if (!output) {
        return;
    }
    output << "v1 " << writer.Name() << ' ' << pid << ' ' << SharedLogTotalSize << '\n';
}

void RemoveSharedLogMetadata(const std::filesystem::path& metadata_path,
                             const SharedLogWriter& writer) {
    if (!writer.IsShared()) {
        return;
    }
    std::ifstream input{metadata_path, std::ios::binary};
    if (!input) {
        return;
    }
    std::string tag;
    std::string name;
    u64 pid = 0;
    u64 size = 0;
    if (!(input >> tag >> name >> pid >> size) || tag != "v1" || name != writer.Name()) {
        return;
    }
    input.close();
    std::error_code error;
    std::filesystem::remove(metadata_path, error);
}

struct SharedLogBackend final : public Backend {
    SharedLogWriter* writer = nullptr;

    void Write(const Entry& entry) noexcept override {
        if (writer == nullptr || !writer->IsOpen() || !entry.filename) {
            return;
        }
        auto const df = GetDirectFormatArgs(entry);
        const char* const class_name = df.class_name;
        const char* const level_name = df.level_name;
        const char* const filename = entry.filename;
        const char* const function = entry.function != nullptr ? entry.function : "";
        const char* const message = entry.message != nullptr ? entry.message : "";
        unsigned int line_num = entry.line_num;
        auto args = fmt::make_format_args(df.time_seconds, df.time_fractional, class_name,
                                          level_name, filename, line_num, function, message);
        const std::string& username = CensorUsername();
        if (!username.empty() && Settings::values.censor_username.GetValue()) {
            std::string line = fmt::vformat(
                fmt::string_view{LogLineFormat, sizeof(LogLineFormat) - 1}, args);
            boost::replace_all(line, username, "user");
            (void)writer->WriteLine(fmt::string_view{"{}", 2}, fmt::make_format_args(line));
            return;
        }
        (void)writer->WriteLine(fmt::string_view{LogLineFormat, sizeof(LogLineFormat) - 1}, args);
    }

    void Flush() noexcept override {}
};

struct FileBackend final : public Backend {
    FileBackend(const std::filesystem::path& filename,
                std::chrono::steady_clock::time_point origin, SharedLogWriter& ring_writer) noexcept
        : time_origin{origin}, ring{&ring_writer} {
        auto old_filename = filename;
        old_filename += ".old.txt";
        void(FS::RemoveFile(old_filename));
        std::error_code error;
        if (std::filesystem::exists(filename, error)) {
            void(FS::RenameFile(filename, old_filename));
        }
        file.emplace(filename, FS::FileAccessMode::Write, FS::FileType::TextFile);
        enabled.store(file->IsOpen(), std::memory_order_relaxed);
        if (!enabled.load(std::memory_order_relaxed)) {
            std::fprintf(stderr, "Failed to open log file %s\n",
                         Common::FS::PathToUTF8String(filename).c_str());
        }
        using namespace Common::Literals;
        write_limit.store(Settings::values.extended_logging.GetValue() ? 1_GiB : 100_MiB,
                          std::memory_order_relaxed);
    }

    ~FileBackend() noexcept override {
        Finish();
    }

    void Write(const Entry& entry) noexcept override {
        static_cast<void>(entry);
        using namespace Common::Literals;
        write_limit.store(Settings::values.extended_logging.GetValue() ? 1_GiB : 100_MiB,
                          std::memory_order_relaxed);
    }

    void Start() {
        if (thread.joinable() || finished.load(std::memory_order_acquire)) {
            return;
        }
        if (!enabled.load(std::memory_order_relaxed)) {
            ring->SetConsumerActive(false);
            return;
        }
        stop_requested.store(false, std::memory_order_release);
        running.store(true, std::memory_order_release);
        ring->SetConsumerActive(true);
        thread = std::thread([this] { ThreadMain(); });
    }

    void Flush() noexcept override {
        if (!running.load(std::memory_order_acquire)) {
            return;
        }
        const u64 target = ring->NewestSequence();
        if (target == 0) {
            return;
        }
        Notify();
        (void)ring->WaitReleased(target, FlushLimit);
    }

    void Finish() noexcept {
        if (finished.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        const u64 target = ring->StopAccepting();
        if (thread.joinable()) {
            stop_boundary.store(target, std::memory_order_release);
            stop_requested.store(true, std::memory_order_release);
            {
                std::scoped_lock lock{wake_mutex};
                ++wake_generation;
            }
            wake_cv.notify_all();
            thread.join();
        }
        running.store(false, std::memory_order_release);
        ring->SetConsumerActive(false);
        if (file) {
            void(file->Flush());
            file.reset();
        }
    }

    void Notify() noexcept {
        if (!running.load(std::memory_order_acquire)) {
            return;
        }
        {
            std::scoped_lock lock{wake_mutex};
            ++wake_generation;
        }
        wake_cv.notify_one();
    }

private:
    static constexpr std::chrono::milliseconds FlushLimit{2000};
    static constexpr std::chrono::milliseconds SlowWrite{100};

    void Disable() noexcept {
        if (enabled.exchange(false, std::memory_order_acq_rel)) {
            running.store(false, std::memory_order_release);
            ring->SetConsumerActive(false);
        }
    }

    void WriteBatch(const SharedLogBatch& batch) noexcept {
        if (!enabled.load(std::memory_order_relaxed)) {
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        std::size_t batch_bytes = 0;
        const auto limit = write_limit.load(std::memory_order_relaxed);
        for (const SharedLogLineView& line : batch.lines) {
            if (!enabled.load(std::memory_order_relaxed)) {
                break;
            }
            void(file->WriteSpan(std::span<const char>{line.slot->data, line.length}));
            batch_bytes += line.length;
            bytes_written += line.length;
            if (bytes_written > limit) {
                Disable();
                break;
            }
        }
        void(file->Flush());
        const auto end = std::chrono::steady_clock::now();
        const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
        if (took < SlowWrite) {
            return;
        }
        const std::string note = fmt::format(
            "the disk held a log write of {} bytes for {} ms", batch_bytes, took.count());
        const std::string line = FormatLogMessage(Entry{
            .message = note.c_str(),
            .message_len = note.size(),
            .timestamp =
                std::chrono::duration_cast<std::chrono::microseconds>(end - time_origin),
            .log_class = Class::Log,
            .log_level = Level::Warning,
            .filename = "common/logging.cpp",
            .function = __func__,
            .line_num = __LINE__,
        });
        void(file->WriteSpan(std::span<const char>{line.data(), line.size()}));
        void(file->Flush());
    }

    void ThreadMain() noexcept {
        u64 last = 0;
        for (;;) {
            if (enabled.load(std::memory_order_acquire)) {
                for (;;) {
                    SharedLogBatch batch;
                    if (!ring->BeginBatch(last, batch)) {
                        break;
                    }
                    WriteBatch(batch);
                    last = batch.newest_sequence;
                    ring->Release(last);
                    if (!enabled.load(std::memory_order_acquire)) {
                        break;
                    }
                    if (stop_requested.load(std::memory_order_acquire) &&
                        last >= stop_boundary.load(std::memory_order_acquire)) {
                        break;
                    }
                }
            }
            if (stop_requested.load(std::memory_order_acquire) &&
                (!enabled.load(std::memory_order_acquire) ||
                 last >= stop_boundary.load(std::memory_order_acquire))) {
                break;
            }
            std::unique_lock lock{wake_mutex};
            const u64 seen = wake_generation;
            wake_cv.wait(lock, [this, seen, last] {
                return stop_requested.load(std::memory_order_acquire) ||
                       wake_generation != seen ||
                       (enabled.load(std::memory_order_relaxed) &&
                        ring->NewestSequence() > last);
            });
        }
        running.store(false, std::memory_order_release);
    }

    const std::chrono::steady_clock::time_point time_origin;
    SharedLogWriter* ring = nullptr;
    std::optional<FS::IOFile> file;
    std::atomic<std::size_t> bytes_written{0};
    std::atomic<std::size_t> write_limit{0};
    std::atomic_bool enabled{true};
    std::atomic_bool running{false};
    std::atomic_bool stop_requested{false};
    std::atomic_bool finished{false};
    std::atomic<u64> stop_boundary{0};
    std::mutex wake_mutex;
    std::condition_variable wake_cv;
    u64 wake_generation = 0;
    std::thread thread;
};
#endif
struct RingBackend final : public Backend {
    void Write(const Entry& entry) noexcept override {
        if (capacity.load(std::memory_order_relaxed) == 0) {
            return;
        }
        if (!entry.filename) {
            TryAppendRingLine(mutex, capacity, lines, next_sequence, "", {});
            return;
        }
        const auto format = GetDirectFormatArgs(entry);
        TryAppendRingLine(mutex, capacity, lines, next_sequence, LogLineFormat,
                          fmt::make_format_args(format.time_seconds, format.time_fractional,
                                                format.class_name, format.level_name, entry.filename,
                                                entry.line_num, entry.function, entry.message));
    }
    void Flush() noexcept override {}

    std::atomic<std::size_t> capacity{};
    std::mutex mutex;
    std::deque<RingLine> lines;
    u64 next_sequence = 1;
};
#ifdef _WIN32
struct DebuggerBackend final : public Backend {
    explicit DebuggerBackend() noexcept = default;
    ~DebuggerBackend() noexcept override = default;
    void Write(const Entry& entry) noexcept override {
        if (::IsDebuggerPresent()) {
            ::OutputDebugStringW(UTF8ToUTF16W(FormatLogMessage(entry)).c_str());
        }
    }
    void Flush() noexcept override {}
};
#endif
#ifdef __ANDROID__
struct LogcatBackend : public Backend {
    explicit LogcatBackend() noexcept = default;
    ~LogcatBackend() noexcept override = default;
    void Write(const Entry& entry) noexcept override {
        android_LogPriority android_log_priority = [&]() {
            switch (entry.log_level) {
            case Level::Debug: return ANDROID_LOG_DEBUG;
            case Level::Info: return ANDROID_LOG_INFO;
            case Level::Warning: return ANDROID_LOG_WARN;
            case Level::Error: return ANDROID_LOG_ERROR;
            case Level::Critical: return ANDROID_LOG_FATAL;
            case Level::Count:
            case Level::Trace: return ANDROID_LOG_VERBOSE;
            }
        }();
        auto const df = GetDirectFormatArgs(entry);
        __android_log_print(android_log_priority, "YuzuNative", "%s %s:%u:%s: %s", df.class_name, entry.filename, entry.line_num, entry.function, entry.message);
    }
    void Flush() noexcept override {}
};
#endif

std::atomic<SharedLogWriter*> crash_log_writer{nullptr};

struct Impl {
    explicit Impl() noexcept : filter(Level::Trace) {}

    template<typename F>
    void ForEachBackend(F&& lambda) noexcept {
        lambda(static_cast<Backend&>(color_console_backend));
        lambda(static_cast<Backend&>(ring_backend));
#ifndef __OPENORBIS__
        lambda(static_cast<Backend&>(shared_log_backend));
        if (file_backend)
            lambda(static_cast<Backend&>(*file_backend));
#endif
#ifdef _WIN32
        lambda(static_cast<Backend&>(debugger_backend));
#endif
#ifdef __ANDROID__
        lambda(static_cast<Backend&>(lc_backend));
#endif
    }

    void NotifyFileWriter() noexcept {
#ifndef __OPENORBIS__
        if (file_backend) {
            file_backend->Notify();
        }
#endif
    }

    void Shutdown() noexcept {
#ifndef __OPENORBIS__
        if (file_backend) {
            file_backend->Finish();
        }
        if (shared_log) {
            crash_log_writer.store(nullptr, std::memory_order_release);
            if (shared_metadata_path) {
                RemoveSharedLogMetadata(*shared_metadata_path, *shared_log);
            }
            shared_log_backend.writer = nullptr;
            shared_log->Close();
        }
#endif
    }

    Filter filter;
    ColorConsoleBackend color_console_backend{};
    RingBackend ring_backend{};
#ifndef __OPENORBIS__
    SharedLogBackend shared_log_backend{};
    std::optional<SharedLogWriter> shared_log;
    std::optional<std::filesystem::path> shared_metadata_path;
    std::optional<FileBackend> file_backend;
#endif
#ifdef _WIN32
    DebuggerBackend debugger_backend{};
#endif
#ifdef __ANDROID__
    LogcatBackend lc_backend{};
#endif
    std::chrono::steady_clock::time_point time_origin{std::chrono::steady_clock::now()};
};
}

void Filter::ParseFilterString(std::string_view filter_view) {
    auto clause_begin = filter_view.cbegin();
    while (clause_begin < filter_view.cend()) {
        auto clause_end = std::find(clause_begin, filter_view.cend(), ' ');
        if (clause_end != clause_begin) {
            ParseFilterRule(*this, clause_begin, clause_end);
        }
        if (clause_end != filter_view.cend()) {
            ++clause_end;
        }
        clause_begin = clause_end;
    }
}

static Common::Log::Impl* logging_instance{};
static std::atomic<Common::Log::ExternalSink> external_sink{nullptr};

void SetExternalSink(ExternalSink sink) {
    external_sink.store(sink, std::memory_order_release);
}

struct ExitGuard {
    ~ExitGuard() {
#ifndef __OPENORBIS__
        logging_instance->Shutdown();
#endif
        logging_instance->color_console_backend.Restore();
    }
};

void Initialize() {
    if (logging_instance) {
        LOG_WARNING(Log, "Reinitializing logging backend");
    } else {
        logging_instance = new Impl;
        static ExitGuard exit_guard;
        logging_instance->filter.ParseFilterString(Settings::values.log_filter.GetValue());
#ifndef __OPENORBIS__
        using namespace Common::FS;
        const auto& log_dir = GetEdenPath(EdenPath::LogDir);
        void(CreateDir(log_dir));
        const u64 pid = CurrentProcessId();
        CleanupStaleSharedLogs(log_dir, pid);
        logging_instance->shared_log.emplace();
        (void)logging_instance->shared_log->Create(SharedLogObjectName(log_dir, pid));
        logging_instance->shared_log_backend.writer = &*logging_instance->shared_log;
        crash_log_writer.store(&*logging_instance->shared_log, std::memory_order_release);
        logging_instance->shared_metadata_path = SharedLogMetadataPath(log_dir, pid);
        if (logging_instance->shared_log->IsShared()) {
            WriteSharedLogMetadata(*logging_instance->shared_metadata_path,
                                   *logging_instance->shared_log, pid);
        } else {
            std::error_code error;
            std::filesystem::remove(*logging_instance->shared_metadata_path, error);
        }
        const char* const configured_file = std::getenv("EGLANTINE_LOG_FILE");
        const auto log_path = configured_file != nullptr && *configured_file != '\0'
                                  ? std::filesystem::path{configured_file}
                                  : log_dir / LOG_FILE;
        if (log_path.has_parent_path()) {
            void(CreateDir(log_path.parent_path()));
        }
        logging_instance->file_backend.emplace(log_path, logging_instance->time_origin,
                                               *logging_instance->shared_log);
        logging_instance->file_backend->Start();
#endif
        InstallTerminateHandler();
    }
}

void Start() {
#ifndef __OPENORBIS__
    if (logging_instance && logging_instance->file_backend) {
        logging_instance->file_backend->Start();
    }
#endif
}

void Stop() {
    if (logging_instance)
        logging_instance->ForEachBackend([](Backend& backend) { backend.Flush(); });
}

#ifndef __OPENORBIS__
#ifndef _WIN32
void SaveCrashLog(const char* path) {
    if (SharedLogWriter* const writer = crash_log_writer.load(std::memory_order_acquire)) {
        (void)writer->SaveSnapshot(path);
    }
}
#else
void SaveCrashLog(const wchar_t* path) {
    if (SharedLogWriter* const writer = crash_log_writer.load(std::memory_order_acquire)) {
        (void)writer->SaveSnapshot(path);
    }
}
#endif
#endif

void SetGlobalFilter(const Filter& filter) {
    if (logging_instance)
        logging_instance->filter = filter;
}

void SetColorConsoleBackendEnabled(bool enabled) {
    if (logging_instance)
        logging_instance->color_console_backend.enabled = enabled;
}

void SetRingCapacity(std::size_t capacity) {
    if (!logging_instance)
        return;
    auto& ring = logging_instance->ring_backend;
    std::scoped_lock lock{ring.mutex};
    ring.capacity.store(capacity, std::memory_order_relaxed);
    while (ring.lines.size() > capacity) {
        ring.lines.pop_front();
    }
}

std::size_t RingCapacity() {
    return logging_instance ? logging_instance->ring_backend.capacity.load(std::memory_order_relaxed)
                            : 0;
}

u64 RingNewestSequence() {
    if (!logging_instance)
        return 0;
    auto& ring = logging_instance->ring_backend;
    std::scoped_lock lock{ring.mutex};
    return ring.next_sequence - 1;
}

std::vector<RingLine> ReadRing(u64 after) {
    std::vector<RingLine> result;
    if (!logging_instance)
        return result;
    auto& ring = logging_instance->ring_backend;
    std::scoped_lock lock{ring.mutex};
    for (const RingLine& line : ring.lines) {
        if (line.sequence > after) {
            result.push_back(line);
        }
    }
    return result;
}

bool IsLevelEnabled(Class log_class, Level log_level) {
    return logging_instance && logging_instance->filter.CheckMessage(log_class, log_level);
}

void FmtLogMessageImpl(Class log_class, Level log_level, const char* filename, unsigned int line_num, const char* function, fmt::string_view format, const fmt::format_args& args) {
    if (logging_instance && logging_instance->filter.CheckMessage(log_class, log_level)) {
        auto const flush = ::Settings::values.log_flush_line.GetValue();
        char buffer[BUFSIZ];
        auto result = fmt::vformat_to_n(buffer, sizeof(buffer) - 1, format, args);
        Entry e{
            .message = nullptr,
            .message_len = 0,
            .timestamp = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - logging_instance->time_origin),
            .log_class = log_class,
            .log_level = log_level,
            .filename = TrimSourcePath(filename),
            .function = function,
            .line_num = line_num,
        };
        const auto sink = external_sink.load(std::memory_order_acquire);
        if (result.size <= sizeof(buffer) - 1) {
            buffer[(std::min)(result.size, sizeof(buffer) - 1)] = '\0';
            e.message = buffer;
            e.message_len = (std::min)(result.size, sizeof(buffer) - 1);
            logging_instance->ForEachBackend([=](Backend& backend) {
                backend.Write(e);
                if (flush) backend.Flush();
            });
            logging_instance->NotifyFileWriter();
            if (sink) sink(GetLogClassName(log_class), log_level, {e.message, e.message_len});
        } else {
            std::string s = fmt::vformat(format, args);
            e.message = s.c_str();
            e.message_len = s.size();
            logging_instance->ForEachBackend([=](Backend& backend) {
                backend.Write(e);
                if (flush) backend.Flush();
            });
            logging_instance->NotifyFileWriter();
            if (sink) sink(GetLogClassName(log_class), log_level, s);
        }
    }
}
}
