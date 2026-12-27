// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2026 Lichii Project
// SPDX-License-Identifier: GPL-3.0-or-later
// Adapted from https://github.com/zortos293/Lichii/blob/main/src/common/crash_record.cpp

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/mman.h>
#include <sys/prctl.h>
#include <ucontext.h>
#endif
#if defined(__linux__) && defined(__GLIBC__)
#include <dlfcn.h>
#include <execinfo.h>
#define EGLANTINE_CRASH_HAS_BACKTRACE
#endif

#include "common/common_types.h"
#include "common/crash_record.h"

namespace Common::CrashRecord {
namespace {

constexpr size_t MaxFrames = 64;
constexpr size_t MaxPath = 1024;

#ifdef _WIN32
using PathChar = wchar_t;
#else
using PathChar = char;
#endif

std::array<std::array<PathChar, MaxPath>, 2> record_paths{};
std::atomic<int> active_path{0};
std::atomic<bool> enabled{};
std::atomic<int> written_kind{0};
std::atomic<u32> session_sequence{};
std::atomic<const std::string*> context{};
thread_local bool memory_error{};

class File {
public:
    explicit File(const PathChar* path) {
#ifdef _WIN32
        file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
#else
        file = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
#endif
    }

    ~File() {
        Flush();
#ifdef _WIN32
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
        }
#else
        if (file >= 0) {
            close(file);
        }
#endif
    }

    File& operator<<(std::string_view text) {
        while (!text.empty()) {
            if (used == buffer.size()) {
                Flush();
            }
            const size_t count = std::min(text.size(), buffer.size() - used);
            std::memcpy(buffer.data() + used, text.data(), count);
            used += count;
            text.remove_prefix(count);
        }
        return *this;
    }

    File& Int(int value) {
        std::array<char, 16> text;
        size_t at = text.size();
        const bool negative = value < 0;
        unsigned int magnitude = negative ? 0u - static_cast<unsigned int>(value)
                                          : static_cast<unsigned int>(value);
        do {
            text[--at] = static_cast<char>('0' + magnitude % 10);
            magnitude /= 10;
        } while (magnitude != 0);
        if (negative) {
            text[--at] = '-';
        }
        return *this << std::string_view{text.data() + at, text.size() - at};
    }

    File& Hex(u64 value) {
        std::array<char, 18> text;
        size_t at = text.size();
        do {
            text[--at] = "0123456789abcdef"[value & 15];
            value >>= 4;
        } while (value != 0);
        text[--at] = 'x';
        text[--at] = '0';
        return *this << std::string_view{text.data() + at, text.size() - at};
    }

    void Flush() {
#ifdef _WIN32
        DWORD done = 0;
        if (file != INVALID_HANDLE_VALUE) {
            WriteFile(file, buffer.data(), static_cast<DWORD>(used), &done, nullptr);
        }
#else
        size_t done = 0;
        while (file >= 0 && done < used) {
            const ssize_t count = write(file, buffer.data() + done, used - done);
            if (count <= 0) {
                break;
            }
            done += static_cast<size_t>(count);
        }
#endif
        used = 0;
    }

private:
#ifdef _WIN32
    HANDLE file = INVALID_HANDLE_VALUE;
#else
    int file = -1;
#endif
    std::array<char, 1024> buffer{};
    size_t used{};
};

std::string_view FileName(std::string_view path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

struct Module {
    std::uintptr_t base{};
    std::array<char, 260> path{};
};

Module ModuleAt(const void* address) {
    Module module;
#ifdef _WIN32
    HMODULE handle{};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(address), &handle)) {
        module.base = reinterpret_cast<std::uintptr_t>(handle);
        GetModuleFileNameA(handle, module.path.data(), static_cast<DWORD>(module.path.size() - 1));
    }
#elif defined(EGLANTINE_CRASH_HAS_BACKTRACE)
    Dl_info info{};
    if (dladdr(address, &info) != 0 && info.dli_fname != nullptr) {
        module.base = reinterpret_cast<std::uintptr_t>(info.dli_fbase);
        const std::string_view name = FileName(info.dli_fname);
        std::memcpy(module.path.data(), name.data(),
                    std::min(name.size(), module.path.size() - 1));
    }
#endif
    return module;
}

bool ShouldWrite(Kind kind) {
    int expected = written_kind.load(std::memory_order_acquire);
    for (;;) {
        if (expected != 0 &&
            !(expected == static_cast<int>(Kind::Freeze) && kind == Kind::Crash)) {
            return false;
        }
        if (written_kind.compare_exchange_weak(expected, static_cast<int>(kind),
                                               std::memory_order_acq_rel)) {
            return true;
        }
    }
}

std::string_view KindName(Kind kind) {
    switch (kind) {
    case Kind::Crash:
        return "crash";
    case Kind::DeviceLost:
        return "device_lost";
    case Kind::OutOfMemory:
        return "out_of_memory";
    case Kind::Freeze:
        return "freeze";
    case Kind::LaunchFailed:
        return "launch_failed";
    }
    return "crash";
}

void CurrentThreadName(std::array<char, 17>& out) {
    std::memcpy(out.data(), "main", 5);
#ifdef __linux__
    prctl(PR_GET_NAME, out.data());
#endif
}

#if defined(__linux__) && defined(__GLIBC__)

constexpr std::array<std::pair<int, const char*>, 6> Signals{{{SIGSEGV, "SIGSEGV"},
                                                              {SIGBUS, "SIGBUS"},
                                                              {SIGILL, "SIGILL"},
                                                              {SIGFPE, "SIGFPE"},
                                                              {SIGTRAP, "SIGTRAP"},
                                                              {SIGABRT, "SIGABRT"}}};

void* ProgramCounter(const void* raw_context) {
    const auto& machine = static_cast<const ucontext_t*>(raw_context)->uc_mcontext;
#if defined(__x86_64__)
    return reinterpret_cast<void*>(machine.gregs[REG_RIP]);
#elif defined(__aarch64__)
    return reinterpret_cast<void*>(machine.pc);
#elif defined(__riscv)
    return reinterpret_cast<void*>(machine.__gregs[REG_PC]);
#elif defined(__loongarch__)
    return reinterpret_cast<void*>(machine.__pc);
#else
    static_cast<void>(machine);
    return nullptr;
#endif
}

bool IsMapped(const void* address) {
    const auto page = static_cast<std::uintptr_t>(getpagesize());
    unsigned char resident;
    return mincore(reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(address) & ~(page - 1)),
                   1, &resident) == 0;
}

void* ReturnAddress(const void* raw_context) {
    const auto& machine = static_cast<const ucontext_t*>(raw_context)->uc_mcontext;
#if defined(__x86_64__)
    void* const* const stack = reinterpret_cast<void**>(machine.gregs[REG_RSP]);
    return IsMapped(stack) ? *stack : nullptr;
#elif defined(__aarch64__)
    return reinterpret_cast<void*>(machine.regs[30]);
#else
    static_cast<void>(machine);
    return nullptr;
#endif
}

size_t CrashedStack(const void* raw_context, std::span<void*, MaxFrames> frames) {
    void* const pc = ProgramCounter(raw_context);
    if (!IsMapped(pc)) {
        void* const caller = ReturnAddress(raw_context);
        frames[0] = caller != nullptr ? caller : pc;
        return 1;
    }
    const auto end = frames.begin() + backtrace(frames.data(), static_cast<int>(frames.size()));
    const auto first = std::find(frames.begin(), end, pc);
    if (first == end) {
        frames[0] = pc;
        return 1;
    }
    return static_cast<size_t>(std::copy(first, end, frames.begin()) - frames.begin());
}

std::atomic<pid_t> crashed_thread{};

void OnSignal(int number, siginfo_t* info, void* raw_context) {
    pid_t none = 0;
    const pid_t self = gettid();
    if (!crashed_thread.compare_exchange_strong(none, self) && none != self) {
        for (;;) {
            pause();
        }
    }
    std::signal(number, SIG_DFL);
    if (none == 0) {
        std::signal(SIGALRM, SIG_DFL);
        sigset_t alarms;
        sigemptyset(&alarms);
        sigaddset(&alarms, SIGALRM);
        pthread_sigmask(SIG_UNBLOCK, &alarms, nullptr);
        alarm(10);

        std::array<void*, MaxFrames> frames{};
        const size_t count = CrashedStack(raw_context, frames);
        std::array<char, 17> thread{};
        if (self == getpid()) {
            std::memcpy(thread.data(), "main", 5);
        } else {
            prctl(PR_GET_NAME, thread.data());
        }
        const auto name = std::ranges::find(Signals, number, &std::pair<int, const char*>::first);
        Write({.kind = Kind::Crash,
               .code = name != Signals.end() ? name->second : "SIGNAL",
               .thread = thread.data(),
               .frames = std::span<void* const>{frames.data(), count}});
        alarm(0);
    }
    if (info->si_code <= 0 || number == SIGTRAP) {
        raise(number);
    }
}

#endif

#ifdef _WIN32
LONG WINAPI OnException(EXCEPTION_POINTERS* exception) {
    std::array<void*, MaxFrames> frames{};
    const USHORT count =
        RtlCaptureStackBackTrace(0, static_cast<DWORD>(MaxFrames), frames.data(), nullptr);
    std::array<char, 32> code{};
    std::snprintf(code.data(), code.size(), "0x%08lx",
                  exception != nullptr && exception->ExceptionRecord != nullptr
                      ? exception->ExceptionRecord->ExceptionCode
                      : 0ul);
    std::array<char, 17> thread{};
    CurrentThreadName(thread);
    Write({.kind = Kind::Crash,
           .code = code.data(),
           .thread = thread.data(),
           .frames = std::span<void* const>{frames.data(), count}});
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

}

void InstallHandlers() {
#if defined(__linux__) && defined(__GLIBC__)
    static std::once_flag once;
    std::call_once(once, [] {
        void* frame = nullptr;
        backtrace(&frame, 1);
        for (const auto& [number, name] : Signals) {
            struct sigaction action {};
            action.sa_sigaction = OnSignal;
            action.sa_flags = SA_SIGINFO | SA_ONSTACK;
            sigemptyset(&action.sa_mask);
            sigaction(number, &action, nullptr);
        }
    });
#elif defined(_WIN32)
    static std::once_flag once;
    std::call_once(once, [] { SetUnhandledExceptionFilter(OnException); });
#endif
}

void Enable(const std::filesystem::path& directory) {
    std::error_code error;
    std::filesystem::create_directories(directory, error);
#ifndef _WIN32
    std::filesystem::permissions(directory,
                                 std::filesystem::perms::owner_all,
                                 std::filesystem::perm_options::replace, error);
#endif
    enabled.store(false, std::memory_order_release);
#ifdef _WIN32
    const auto process = GetCurrentProcessId();
#else
    const auto process = getpid();
#endif
    const auto name = "crash-" + std::to_string(process) + "-" +
                      std::to_string(session_sequence.fetch_add(1) + 1) + ".txt";
    const auto path = (directory / name).native();
    const int slot = 1 - active_path.load(std::memory_order_relaxed);
    if (path.size() >= MaxPath) {
        return;
    }
    std::ranges::copy(path, record_paths[slot].begin());
    record_paths[slot][path.size()] = 0;
    active_path.store(slot, std::memory_order_release);
    written_kind.store(0, std::memory_order_release);
    enabled.store(true, std::memory_order_release);
}

void Disable() {
    enabled.store(false, std::memory_order_release);
}

void Clear() {
    if (!enabled.load(std::memory_order_acquire)) {
        return;
    }
    const auto& path = record_paths[active_path.load(std::memory_order_acquire)];
    std::error_code error;
    const std::filesystem::path record_path{path.data()};
    std::filesystem::remove(record_path, error);
    auto log_path = record_path;
    log_path.replace_extension(".log.txt");
    std::filesystem::remove(log_path, error);
    written_kind.store(0, std::memory_order_release);
}

std::filesystem::path CurrentPath() {
    if (!enabled.load(std::memory_order_acquire)) {
        return {};
    }
    const auto& path = record_paths[active_path.load(std::memory_order_acquire)];
    return std::filesystem::path{path.data()};
}

void SetContext(std::string text) {
    static std::mutex mutex;
    static std::vector<std::unique_ptr<const std::string>> kept;
    std::ranges::replace(text, '\n', ' ');
    std::ranges::replace(text, '\r', ' ');
    std::scoped_lock lock{mutex};
    kept.push_back(std::make_unique<const std::string>(std::move(text)));
    context.store(kept.back().get(), std::memory_order_release);
}

void Write(const Failure& failure) {
    if (!enabled.load(std::memory_order_acquire)) {
        return;
    }
    Kind kind = failure.kind;
    if (kind == Kind::Crash && memory_error) {
        kind = Kind::OutOfMemory;
    }
    if (!ShouldWrite(kind)) {
        return;
    }
    const auto& record_path = record_paths[active_path.load(std::memory_order_acquire)];
    File file(record_path.data());
    file << "eglantine-crash-record 1\n";
    if (const std::string* const line = context.load(std::memory_order_acquire)) {
        file << "context " << *line << "\n";
    }
    std::array<char, 17> thread_name{};
    if (failure.thread == nullptr || failure.thread[0] == '\0') {
        CurrentThreadName(thread_name);
    }
    const char* const thread =
        failure.thread != nullptr && failure.thread[0] != '\0' ? failure.thread : thread_name.data();
    file << "kind " << KindName(kind) << "\ncode " << (failure.code != nullptr ? failure.code : "")
         << "\nwhere " << (failure.where != nullptr ? failure.where : "") << "\nthread " << thread
         << "\n";
    if (failure.elapsed_s > 0) {
        file << "elapsed_s ";
        file.Int(failure.elapsed_s);
        file << "\n";
    }
    if (failure.still_s > 0) {
        file << "still_s ";
        file.Int(failure.still_s);
        file << "\n";
    }
    if (failure.ever_presented) {
        file << "presented\n";
    }
    file.Flush();
    const std::uintptr_t main =
        ModuleAt(reinterpret_cast<const void*>(&Enable)).base;
    for (void* const frame : failure.frames.first(std::min(failure.frames.size(), MaxFrames))) {
        const Module module = ModuleAt(frame);
        if (module.base == 0) {
            file << (reinterpret_cast<std::uintptr_t>(frame) < 0x10000 ? "frame other 0x0\n"
                                                                       : "frame guest 0x0\n");
            continue;
        }
        file << "frame "
             << (module.base == main ? std::string_view{"eglantine"}
                                     : FileName(module.path.data()))
             << " ";
        file.Hex(reinterpret_cast<std::uintptr_t>(frame) - module.base);
        file << "\n";
    }
    file << "end\n";
}

bool SetOutOfMemory(bool out_of_memory) {
    return std::exchange(memory_error, out_of_memory);
}

void WriteHere(Kind kind, std::source_location where, const char* code, int elapsed_s,
               int still_s, bool ever_presented) {
    std::array<void*, MaxFrames> frames{};
#ifdef _WIN32
    const size_t count = RtlCaptureStackBackTrace(0, static_cast<DWORD>(MaxFrames), frames.data(),
                                                  nullptr);
#elif defined(EGLANTINE_CRASH_HAS_BACKTRACE)
    const auto count = static_cast<size_t>(backtrace(frames.data(), static_cast<int>(MaxFrames)));
#else
    const size_t count = 0;
#endif
    const std::string_view where_name = FileName(where.file_name());
    Write({.kind = kind,
           .code = code,
           .where = where_name.data(),
           .frames = std::span<void* const>{frames.data(), count}.subspan(count != 0 ? 1 : 0),
           .elapsed_s = elapsed_s,
           .still_s = still_s,
           .ever_presented = ever_presented});
}

}
