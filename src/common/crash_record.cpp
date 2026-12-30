// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2026 Lichii Project
// SPDX-License-Identifier: GPL-3.0-or-later
// Adapted from https://github.com/zortos293/Lichii/blob/main/src/common/crash_record.cpp

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#else
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <dirent.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <ucontext.h>
#endif
#if defined(__linux__) && defined(__GLIBC__)
#include <dlfcn.h>
#include <execinfo.h>
#define EGLANTINE_CRASH_HAS_BACKTRACE
#endif

#include "common/common_types.h"
#include "common/crash_diagnostics.h"
#include "common/crash_record.h"
#include "common/logging.h"

namespace Common::CrashRecord {
namespace {

constexpr size_t MaxFrames = 64;
constexpr size_t MaxPath = 1024;
constexpr size_t MaxThreadFrames = 32;
constexpr size_t MaxExtraThreads = 15;
constexpr size_t MaxSessionEvents = 24;
constexpr s64 MaxEventSeconds = 86400;

enum class SessionEvent : u8 {
    Launch = 1,
    ShutdownRequested,
    ForceStop,
    ShutdownComplete,
    Abandoned,
};

const char* SessionEventName(u8 code) {
    switch (static_cast<SessionEvent>(code)) {
    case SessionEvent::Launch:
        return "launch";
    case SessionEvent::ShutdownRequested:
        return "shutdown_requested";
    case SessionEvent::ForceStop:
        return "force_stop";
    case SessionEvent::ShutdownComplete:
        return "shutdown_complete";
    case SessionEvent::Abandoned:
        return "abandoned";
    }
    return nullptr;
}

struct CapturedThread {
    std::array<char, 17> name{};
    std::array<void*, MaxThreadFrames> frames{};
    size_t count = 0;
};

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
std::atomic<u64> session_id{};
std::atomic<s64> session_start_ns{};
std::atomic<u32> session_event_count{};
std::array<std::atomic<u64>, MaxSessionEvents> session_events{};
std::atomic<bool> session_shutdown_begun{};
std::atomic<bool> session_force_stopped{};
std::atomic<bool> session_complete{};
std::atomic<const std::string*> context{};
thread_local bool memory_error{};

s64 NowNanoseconds() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

u32 SessionElapsedSeconds() {
    const s64 start = session_start_ns.load(std::memory_order_relaxed);
    if (start == 0) {
        return 0;
    }
    const s64 elapsed = NowNanoseconds() - start;
    if (elapsed <= 0) {
        return 0;
    }
    return static_cast<u32>(
        std::min<s64>(elapsed / 1'000'000'000LL, MaxEventSeconds));
}

void AppendSessionEvent(SessionEvent event) {
    if (!enabled.load(std::memory_order_acquire)) {
        return;
    }
    const u64 packed = (static_cast<u64>(SessionElapsedSeconds()) << 8) |
                       static_cast<u64>(event);
    const u32 index = session_event_count.fetch_add(1, std::memory_order_acq_rel);
    if (index < MaxSessionEvents) {
        session_events[index].store(packed, std::memory_order_release);
    }
}

u64 NewSessionId(u32 sequence) {
#ifdef _WIN32
    const u64 process = GetCurrentProcessId();
#else
    const u64 process = static_cast<u64>(getpid());
#endif
    u64 value = static_cast<u64>(NowNanoseconds()) ^ (process << 32) ^
                (static_cast<u64>(sequence) * 0x9E3779B97F4A7C15ULL);
    value ^= value >> 30;
    value *= 0xBF58476D1CE4E5B9ULL;
    value ^= value >> 27;
    value *= 0x94D049BB133111EBULL;
    value ^= value >> 31;
    return value != 0 ? value : 1;
}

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

    File& U64(u64 value) {
        std::array<char, 24> text;
        size_t at = text.size();
        do {
            text[--at] = static_cast<char>('0' + value % 10);
            value /= 10;
        } while (value != 0);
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

void CurrentThreadName(std::array<char, 17>& out);

struct FirstFailureData {
    std::atomic<bool> claimed{};
    std::atomic<bool> valid{};
    Kind kind{};
    std::array<char, 32> code{};
    std::array<char, 65> where{};
    std::array<char, 33> thread{};
    std::array<char, 33> access{};
    std::array<char, 33> error{};
    std::array<char, 33> gpu_fault{};
    u32 at_s{};
};

FirstFailureData first_failure{};

void CopyFailureText(std::span<char> out, const char* text) {
    if (out.empty()) {
        return;
    }
    if (text == nullptr) {
        text = "";
    }
    size_t at = 0;
    while (text[at] != '\0' && at + 1 < out.size()) {
        const char c = text[at];
        out[at] = c == '\n' || c == '\r' ? ' ' : c;
        ++at;
    }
    out[at] = '\0';
}

void CaptureFirstFailure(Kind kind, const Failure& failure) {
    if (first_failure.valid.load(std::memory_order_acquire)) {
        return;
    }
    if (first_failure.claimed.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    first_failure.kind = kind;
    CopyFailureText(first_failure.code, failure.code);
    CopyFailureText(first_failure.where, failure.where);
    std::array<char, 17> current{};
    const char* const thread =
        failure.thread != nullptr && failure.thread[0] != '\0' ? failure.thread
                                                                : (CurrentThreadName(current),
                                                                   current.data());
    CopyFailureText(first_failure.thread, thread);
    CopyFailureText(first_failure.access, failure.access);
    CopyFailureText(first_failure.error, failure.error);
    CopyFailureText(first_failure.gpu_fault, failure.gpu_fault);
    first_failure.at_s = SessionElapsedSeconds();
    first_failure.valid.store(true, std::memory_order_release);
}

#ifdef _WIN32
std::atomic<u64> main_thread_id{};
#endif

void CurrentThreadName(std::array<char, 17>& out) {
#ifdef _WIN32
    if (const u64 id = GetCurrentThreadId(); main_thread_id.load(std::memory_order_relaxed) == id) {
        std::memcpy(out.data(), "main", 5);
        return;
    }
    using GetThreadDescriptionFn = HRESULT(WINAPI*)(HANDLE, PWSTR*);
    static const auto get_description = reinterpret_cast<GetThreadDescriptionFn>(
        GetProcAddress(GetModuleHandleW(L"KernelBase.dll"), "GetThreadDescription"));
    if (get_description != nullptr) {
        PWSTR description = nullptr;
        if (SUCCEEDED(get_description(GetCurrentThread(), &description)) &&
            description != nullptr) {
            size_t at = 0;
            for (; description[at] != 0 && at + 1 < out.size(); ++at) {
                const wchar_t c = description[at];
                out[at] = c >= 0x20 && c < 0x7f ? static_cast<char>(c) : '_';
            }
            out[at] = 0;
            LocalFree(description);
            if (at != 0) {
                return;
            }
        }
    }
    std::memcpy(out.data(), "other", 6);
#else
    std::memcpy(out.data(), "main", 5);
#ifdef __linux__
    prctl(PR_GET_NAME, out.data());
#endif
#endif
}

#if defined(__linux__) && defined(__GLIBC__)
int CaptureSignal() {
    static const int signal = SIGRTMIN + 2;
    return signal;
}

struct ThreadCaptureSlot {
    std::atomic<pid_t> target{0};
    std::atomic<int> state{0};
    std::atomic<size_t> count{0};
    std::array<char, 17> name{};
    std::array<void*, MaxThreadFrames> frames{};
};

std::array<ThreadCaptureSlot, MaxExtraThreads> thread_capture_slots{};

void OnCaptureSignal(int, siginfo_t*, void*) {
    const pid_t self = gettid();
    for (ThreadCaptureSlot& slot : thread_capture_slots) {
        if (slot.state.load(std::memory_order_acquire) != 1 ||
            slot.target.load(std::memory_order_relaxed) != self) {
            continue;
        }
        slot.name.fill(0);
        prctl(PR_GET_NAME, slot.name.data());
        for (char& c : slot.name) {
            const auto byte = static_cast<unsigned char>(c);
            if (byte < 0x20 || byte > 0x7e) {
                c = c == 0 ? 0 : '_';
            }
        }
        slot.name.back() = 0;
        const int count =
            backtrace(slot.frames.data(), static_cast<int>(slot.frames.size()));
        slot.count.store(count > 0 ? static_cast<size_t>(count) : 0,
                         std::memory_order_relaxed);
        slot.state.store(2, std::memory_order_release);
        break;
    }
}

std::vector<CapturedThread> CaptureOtherThreads() {
    std::vector<CapturedThread> captured;
    for (ThreadCaptureSlot& slot : thread_capture_slots) {
        slot.state.store(0, std::memory_order_release);
        slot.target.store(0, std::memory_order_relaxed);
    }
    DIR* dir = opendir("/proc/self/task");
    if (dir == nullptr) {
        return captured;
    }
    const pid_t self = gettid();
    size_t used = 0;
    while (dirent* entry = readdir(dir)) {
        if (used >= MaxExtraThreads) {
            break;
        }
        char* end = nullptr;
        const long tid = std::strtol(entry->d_name, &end, 10);
        if (end == entry->d_name || (end != nullptr && *end != '\0') || tid <= 0 ||
            tid == self) {
            continue;
        }
        ThreadCaptureSlot& slot = thread_capture_slots[used];
        slot.target.store(static_cast<pid_t>(tid), std::memory_order_relaxed);
        slot.count.store(0, std::memory_order_relaxed);
        slot.state.store(1, std::memory_order_release);
        if (syscall(SYS_tgkill, getpid(), static_cast<pid_t>(tid), CaptureSignal()) != 0) {
            slot.state.store(0, std::memory_order_release);
            continue;
        }
        ++used;
    }
    closedir(dir);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    for (;;) {
        bool pending = false;
        for (size_t i = 0; i < used; ++i) {
            if (thread_capture_slots[i].state.load(std::memory_order_acquire) == 1) {
                pending = true;
                break;
            }
        }
        if (!pending || std::chrono::steady_clock::now() >= deadline) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    for (size_t i = 0; i < used; ++i) {
        ThreadCaptureSlot& slot = thread_capture_slots[i];
        if (slot.state.load(std::memory_order_acquire) != 2) {
            continue;
        }
        CapturedThread item;
        item.name = slot.name;
        item.count = std::min(slot.count.load(std::memory_order_relaxed),
                              MaxThreadFrames);
        std::copy_n(slot.frames.begin(), item.count, item.frames.begin());
        slot.state.store(0, std::memory_order_release);
        captured.push_back(item);
    }
    return captured;
}

#elif defined(_WIN32)
#if defined(_M_X64) || defined(__x86_64__)
size_t UnwindContext(CONTEXT unwind_context, void** out, size_t maximum) {
    size_t count = 0;
    while (count < maximum && unwind_context.Rip != 0) {
        out[count++] = reinterpret_cast<void*>(static_cast<uintptr_t>(unwind_context.Rip));
        DWORD64 image_base = 0;
        const PRUNTIME_FUNCTION function =
            RtlLookupFunctionEntry(unwind_context.Rip, &image_base, nullptr);
        if (function != nullptr) {
            PVOID handler_data = nullptr;
            ULONG64 establisher_frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, unwind_context.Rip, function,
                             &unwind_context, &handler_data, &establisher_frame, nullptr);
        } else {
            uintptr_t return_address = 0;
            if (!ReadProcessMemory(GetCurrentProcess(),
                                   reinterpret_cast<LPCVOID>(
                                       static_cast<uintptr_t>(unwind_context.Rsp)),
                                   &return_address, sizeof(return_address), nullptr)) {
                break;
            }
            unwind_context.Rip = return_address;
            unwind_context.Rsp += sizeof(return_address);
        }
    }
    return count;
}
#endif

std::vector<CapturedThread> CaptureOtherThreads() {
    std::vector<CapturedThread> captured;
    using GetThreadDescriptionFn = HRESULT(WINAPI*)(HANDLE, PWSTR*);
    static const auto get_description = reinterpret_cast<GetThreadDescriptionFn>(
        GetProcAddress(GetModuleHandleW(L"KernelBase.dll"), "GetThreadDescription"));
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return captured;
    }
    const DWORD process = GetCurrentProcessId();
    const DWORD self = GetCurrentThreadId();
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    if (Thread32First(snapshot, &entry)) {
        do {
            if (entry.th32OwnerProcessID != process || entry.th32ThreadID == self) {
                continue;
            }
            if (captured.size() >= MaxExtraThreads) {
                break;
            }
            const HANDLE thread = OpenThread(
                THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION,
                FALSE, entry.th32ThreadID);
            if (thread == nullptr) {
                continue;
            }
            CapturedThread item;
            if (get_description != nullptr) {
                PWSTR description = nullptr;
                if (SUCCEEDED(get_description(thread, &description)) && description != nullptr) {
                    size_t at = 0;
                    for (; description[at] != 0 && at + 1 < item.name.size(); ++at) {
                        const wchar_t c = description[at];
                        item.name[at] =
                            c >= 0x20 && c < 0x7f ? static_cast<char>(c) : '_';
                    }
                    item.name[at] = 0;
                    LocalFree(description);
                }
            }
            if (item.name[0] == 0) {
                std::memcpy(item.name.data(), "other", 6);
            }
            if (SuspendThread(thread) == static_cast<DWORD>(-1)) {
                CloseHandle(thread);
                continue;
            }
#if defined(_M_X64) || defined(__x86_64__)
            CONTEXT thread_context{};
            thread_context.ContextFlags = CONTEXT_FULL;
            if (GetThreadContext(thread, &thread_context)) {
                item.count = UnwindContext(thread_context, item.frames.data(), MaxThreadFrames);
            }
#endif
            ResumeThread(thread);
            CloseHandle(thread);
            if (item.count != 0) {
                captured.push_back(item);
            }
        } while (Thread32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return captured;
}
#else
std::vector<CapturedThread> CaptureOtherThreads() {
    return {};
}
#endif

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

const char* SignalError(int number) {
    switch (number) {
    case SIGSEGV:
        return "access_violation";
    case SIGBUS:
        return "bus_error";
    case SIGILL:
        return "illegal_instruction";
    case SIGFPE:
        return "arithmetic";
    case SIGTRAP:
        return "breakpoint";
    case SIGABRT:
        return "abort";
    default:
        return "other";
    }
}

const char* SignalAccess(int number, const void* raw_context) {
#if defined(__x86_64__)
    if (number == SIGSEGV || number == SIGBUS) {
        const auto& machine = static_cast<const ucontext_t*>(raw_context)->uc_mcontext;
        const auto error = machine.gregs[REG_ERR];
        if ((error & 0x10) != 0) {
            return "execute";
        }
        if ((error & 0x2) != 0) {
            return "write";
        }
        return "read";
    }
#else
    static_cast<void>(number);
    static_cast<void>(raw_context);
#endif
    return "unknown";
}

std::atomic<pid_t> crashed_thread{};
std::array<struct sigaction, Signals.size()> previous_actions{};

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
               .access = SignalAccess(number, raw_context),
               .error = SignalError(number),
               .frames = std::span<void* const>{frames.data(), count}});
        alarm(0);
    }
    if (const auto found =
            std::ranges::find(Signals, number, &std::pair<int, const char*>::first);
        found != Signals.end()) {
        const struct sigaction& old = previous_actions[static_cast<size_t>(
            std::distance(Signals.begin(), found))];
        if ((old.sa_flags & SA_SIGINFO) != 0 && old.sa_sigaction != nullptr) {
            old.sa_sigaction(number, info, raw_context);
        } else if (old.sa_handler != nullptr && old.sa_handler != SIG_DFL &&
                   old.sa_handler != SIG_IGN) {
            old.sa_handler(number);
        }
        raise(number);
    }
    if (info == nullptr || info->si_code <= 0 || number == SIGTRAP) {
        raise(number);
    }
}

#endif

#ifdef _WIN32
struct ExceptionFault {
    std::array<char, 32> code{};
    const char* access{"unknown"};
    const char* error{"other"};
};

ExceptionFault DescribeException(const EXCEPTION_RECORD* record) {
    ExceptionFault fault;
    const DWORD exception_code = record != nullptr ? record->ExceptionCode : 0;
    std::snprintf(fault.code.data(), fault.code.size(), "0x%08lx",
                  static_cast<unsigned long>(exception_code));
    if (record != nullptr &&
        (exception_code == EXCEPTION_ACCESS_VIOLATION ||
         exception_code == EXCEPTION_IN_PAGE_ERROR) &&
        record->NumberParameters >= 2) {
        switch (record->ExceptionInformation[0]) {
        case 0:
            fault.access = "read";
            break;
        case 1:
            fault.access = "write";
            break;
        case 8:
            fault.access = "execute";
            break;
        default:
            break;
        }
    }
    switch (exception_code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_IN_PAGE_ERROR:
        fault.error = "access_violation";
        break;
    case EXCEPTION_STACK_OVERFLOW:
        fault.error = "stack_overflow";
        break;
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_INT_OVERFLOW:
        fault.error = "arithmetic";
        break;
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
        fault.error = "illegal_instruction";
        break;
    case EXCEPTION_BREAKPOINT:
    case EXCEPTION_SINGLE_STEP:
        fault.error = "breakpoint";
        break;
    default:
        break;
    }
    return fault;
}

std::array<void*, MaxFrames> ExceptionFrames(const EXCEPTION_POINTERS* exception, size_t& count) {
    std::array<void*, MaxFrames> frames{};
#if defined(_M_X64) || defined(__x86_64__)
    if (exception != nullptr && exception->ContextRecord != nullptr) {
        count = UnwindContext(*exception->ContextRecord, frames.data(), MaxFrames);
        return frames;
    }
#endif
    count = RtlCaptureStackBackTrace(0, static_cast<DWORD>(MaxFrames), frames.data(), nullptr);
    return frames;
}

void WriteExceptionDetails(Kind kind, const EXCEPTION_POINTERS* exception, const char* code) {
    size_t count = 0;
    std::array<void*, MaxFrames> frames = ExceptionFrames(exception, count);
    const EXCEPTION_RECORD* const record =
        exception != nullptr ? exception->ExceptionRecord : nullptr;
    const ExceptionFault fault = DescribeException(record);
    std::array<char, 17> thread{};
    CurrentThreadName(thread);
    Write({.kind = kind,
           .code = code != nullptr && code[0] != '\0' ? code : fault.code.data(),
           .thread = thread.data(),
           .access = fault.access,
           .error = fault.error,
           .frames = std::span<void* const>{frames.data(), count}});
}

using ExceptionFilter = LPTOP_LEVEL_EXCEPTION_FILTER;
ExceptionFilter previous_filter{};

LONG WINAPI OnException(EXCEPTION_POINTERS* exception) {
    WriteExceptionDetails(Kind::Crash, exception, "");
    if (previous_filter != nullptr && previous_filter != OnException) {
        return previous_filter(exception);
    }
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
        for (size_t i = 0; i < Signals.size(); ++i) {
            const auto& [number, name] = Signals[i];
            struct sigaction action {};
            action.sa_sigaction = OnSignal;
            action.sa_flags = SA_SIGINFO | SA_ONSTACK;
            sigemptyset(&action.sa_mask);
            sigaction(number, &action, &previous_actions[i]);
        }
        struct sigaction capture {};
        capture.sa_sigaction = OnCaptureSignal;
        capture.sa_flags = SA_SIGINFO | SA_RESTART;
        sigemptyset(&capture.sa_mask);
        sigaction(CaptureSignal(), &capture, nullptr);
    });
#elif defined(_WIN32)
    static std::once_flag once;
    std::call_once(once, [] {
        main_thread_id.store(GetCurrentThreadId(), std::memory_order_relaxed);
        previous_filter = SetUnhandledExceptionFilter(OnException);
    });
#endif
}

#ifdef _WIN32
void WriteException(Kind kind, const void* exception_pointers, const char* code) {
    WriteExceptionDetails(kind, static_cast<const EXCEPTION_POINTERS*>(exception_pointers), code);
}
#else
void WriteException(Kind kind, const void* exception_pointers, const char* code) {
    static_cast<void>(exception_pointers);
    WriteHere(kind, std::source_location::current(), code);
}
#endif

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
    const u32 sequence = session_sequence.fetch_add(1) + 1;
    const auto name = "crash-" + std::to_string(process) + "-" +
                      std::to_string(sequence) + ".txt";
    const auto path = (directory / name).native();
    const int slot = 1 - active_path.load(std::memory_order_relaxed);
    if (path.size() >= MaxPath) {
        return;
    }
    for (std::atomic<u64>& event : session_events) {
        event.store(0, std::memory_order_relaxed);
    }
    session_event_count.store(0, std::memory_order_relaxed);
    session_shutdown_begun.store(false, std::memory_order_relaxed);
    session_force_stopped.store(false, std::memory_order_relaxed);
    session_complete.store(false, std::memory_order_relaxed);
    session_start_ns.store(NowNanoseconds(), std::memory_order_relaxed);
    session_id.store(NewSessionId(sequence), std::memory_order_relaxed);
    first_failure.valid.store(false, std::memory_order_relaxed);
    first_failure.claimed.store(false, std::memory_order_relaxed);
    CrashDiagnostics::Reset();
    std::ranges::copy(path, record_paths[slot].begin());
    record_paths[slot][path.size()] = 0;
    active_path.store(slot, std::memory_order_release);
    written_kind.store(0, std::memory_order_release);
    enabled.store(true, std::memory_order_release);
    AppendSessionEvent(SessionEvent::Launch);
}

void MarkShutdownRequested() {
    if (!enabled.load(std::memory_order_acquire)) {
        return;
    }
    if (!session_shutdown_begun.exchange(true, std::memory_order_acq_rel)) {
        AppendSessionEvent(SessionEvent::ShutdownRequested);
    }
}

void MarkForceStop() {
    if (!enabled.load(std::memory_order_acquire)) {
        return;
    }
    session_shutdown_begun.store(true, std::memory_order_release);
    if (!session_force_stopped.exchange(true, std::memory_order_acq_rel)) {
        AppendSessionEvent(SessionEvent::ForceStop);
    }
}

void MarkShutdownComplete(bool abandoned) {
    if (!enabled.load(std::memory_order_acquire)) {
        return;
    }
    session_shutdown_begun.store(true, std::memory_order_release);
    if (!session_complete.exchange(true, std::memory_order_acq_rel)) {
        AppendSessionEvent(abandoned ? SessionEvent::Abandoned
                                     : SessionEvent::ShutdownComplete);
    }
}

void Disable() {
    enabled.store(false, std::memory_order_release);
}

bool IsEnabled() {
    return enabled.load(std::memory_order_acquire);
}

u32 ElapsedSeconds() {
    return SessionElapsedSeconds();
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
    CaptureFirstFailure(kind, failure);
    if (!ShouldWrite(kind)) {
        return;
    }
    const auto& record_path = record_paths[active_path.load(std::memory_order_acquire)];
#ifndef __OPENORBIS__
    std::array<PathChar, MaxPath> log_path{};
    size_t record_length = 0;
    while (record_length + 1 < MaxPath && record_path[record_length] != 0) {
        ++record_length;
    }
    size_t stem_length = record_length;
    for (size_t i = record_length; i > 0; --i) {
        if (record_path[i - 1] == static_cast<PathChar>('.')) {
            stem_length = i - 1;
            break;
        }
    }
    constexpr PathChar suffix[] = {static_cast<PathChar>('.'), static_cast<PathChar>('l'),
                                   static_cast<PathChar>('o'), static_cast<PathChar>('g'),
                                   static_cast<PathChar>('.'), static_cast<PathChar>('t'),
                                   static_cast<PathChar>('x'), static_cast<PathChar>('t'),
                                   static_cast<PathChar>('\0')};
    if (stem_length + sizeof(suffix) / sizeof(PathChar) <= MaxPath) {
        std::copy_n(record_path.begin(), stem_length, log_path.begin());
        std::copy_n(suffix, sizeof(suffix) / sizeof(PathChar), log_path.begin() + stem_length);
        Common::Log::SaveCrashLog(log_path.data());
    }
#endif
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
    if (failure.access != nullptr && failure.access[0] != '\0') {
        file << "access " << failure.access << "\n";
    }
    if (failure.error != nullptr && failure.error[0] != '\0') {
        file << "error " << failure.error << "\n";
    }
    if (failure.gpu_fault != nullptr && failure.gpu_fault[0] != '\0') {
        file << "gpu_fault " << failure.gpu_fault << "\n";
    }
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
    file << "session ";
    file.Hex(session_id.load(std::memory_order_relaxed));
    file << "\n";
    if (session_force_stopped.load(std::memory_order_acquire)) {
        file << "force_stopped\n";
    }
    if (session_shutdown_begun.load(std::memory_order_acquire)) {
        file << "after_shutdown\n";
    }
    const u32 event_count =
        std::min(session_event_count.load(std::memory_order_acquire),
                 static_cast<u32>(MaxSessionEvents));
    for (u32 i = 0; i < event_count; ++i) {
        const u64 packed = session_events[i].load(std::memory_order_acquire);
        if (packed == 0) {
            continue;
        }
        const u8 code = static_cast<u8>(packed & 0xFF);
        const char* const name = SessionEventName(code);
        if (name == nullptr) {
            continue;
        }
        file << "session_event ";
        file.Int(static_cast<int>(packed >> 8));
        file << " " << name << "\n";
    }
    if (first_failure.valid.load(std::memory_order_acquire)) {
        file << "first_kind " << KindName(first_failure.kind) << "\nfirst_code "
             << first_failure.code.data() << "\nfirst_where " << first_failure.where.data()
             << "\nfirst_thread " << first_failure.thread.data() << "\n";
        if (first_failure.access[0] != '\0') {
            file << "first_access " << first_failure.access.data() << "\n";
        }
        if (first_failure.error[0] != '\0') {
            file << "first_error " << first_failure.error.data() << "\n";
        }
        if (first_failure.gpu_fault[0] != '\0') {
            file << "first_gpu_fault " << first_failure.gpu_fault.data() << "\n";
        }
        file << "first_at_s ";
        file.Int(static_cast<int>(first_failure.at_s));
        file << "\n";
    }
    const std::vector<CrashDiagnostics::IpcCall> ipc_calls =
        CrashDiagnostics::RecentIpcCalls();
    for (const CrashDiagnostics::IpcCall& call : ipc_calls) {
        file << "ipc ";
        file.Int(static_cast<int>(call.at_s));
        file << " " << call.service.data() << " ";
        file.Int(static_cast<int>(call.command));
        file << " ";
        file.Hex(call.result);
        file << " "
             << (call.function[0] != '\0' ? call.function.data() : "-")
             << "\n";
    }
    const std::vector<CrashDiagnostics::GpuBreadcrumb> gpu_breadcrumbs =
        CrashDiagnostics::RecentGpuBreadcrumbs();
    for (const CrashDiagnostics::GpuBreadcrumb& breadcrumb : gpu_breadcrumbs) {
        file << "gpu ";
        file.Int(static_cast<int>(breadcrumb.at_s));
        file << " " << CrashDiagnostics::GpuBreadcrumbKindName(breadcrumb.kind) << " "
             << breadcrumb.api.data() << " " << breadcrumb.result.data() << " ";
        file.Hex(breadcrumb.hash);
        file << " ";
        file.U64(breadcrumb.size_bytes);
        file << " ";
        file.U64(breadcrumb.budget_bytes);
        file << " ";
        file.U64(breadcrumb.tick);
        file << "\n";
    }
    if (const auto api_failure = CrashDiagnostics::LastApiFailure()) {
        file << "api_failure " << api_failure->api.data() << " " << api_failure->result.data() << " ";
        file.U64(api_failure->allocation_bytes);
        file << "\n";
    }
    file.Flush();
    const std::uintptr_t main =
        ModuleAt(reinterpret_cast<const void*>(&Enable)).base;
    const auto write_frames = [&](std::span<void* const> frames, size_t maximum) {
        for (void* const frame : frames.first(std::min(frames.size(), maximum))) {
            const Module module = ModuleAt(frame);
            if (module.base == 0) {
                file << (reinterpret_cast<std::uintptr_t>(frame) < 0x10000
                             ? "frame other 0x0\n"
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
    };
    write_frames(failure.frames, MaxFrames);
    for (const ThreadStack& stack :
         failure.threads.first(std::min<size_t>(failure.threads.size(), MaxExtraThreads))) {
        const char* const name =
            stack.thread != nullptr && stack.thread[0] != '\0' ? stack.thread : "other";
        file << "thread ";
        for (const char* p = name; *p != '\0'; ++p) {
            const char c = *p;
            const std::string_view text{&c, 1};
            file << (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f ? text : "_");
        }
        file << "\n";
        write_frames(stack.frames, MaxThreadFrames);
    }
    file << "end\n";
}

bool SetOutOfMemory(bool out_of_memory) {
    return std::exchange(memory_error, out_of_memory);
}

void WriteHere(Kind kind, std::source_location where, const char* code, int elapsed_s,
               int still_s, bool ever_presented, const char* gpu_fault) {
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
           .ever_presented = ever_presented,
           .gpu_fault = gpu_fault});
}

void WriteFreeze(std::source_location where, const char* code, int elapsed_s, int still_s,
                 bool ever_presented) {
    std::array<void*, MaxFrames> frames{};
#ifdef _WIN32
    const size_t count = RtlCaptureStackBackTrace(0, static_cast<DWORD>(MaxFrames), frames.data(),
                                                  nullptr);
#elif defined(EGLANTINE_CRASH_HAS_BACKTRACE)
    const auto count = static_cast<size_t>(backtrace(frames.data(), static_cast<int>(MaxFrames)));
#else
    const size_t count = 0;
#endif
    std::vector<CapturedThread> captured = CaptureOtherThreads();
    std::vector<ThreadStack> stacks;
    stacks.reserve(captured.size());
    for (CapturedThread& item : captured) {
        stacks.push_back(ThreadStack{
            .thread = item.name.data(),
            .frames = std::span<void* const>{item.frames.data(), item.count},
        });
    }
    const std::string_view where_name = FileName(where.file_name());
    Write({.kind = Kind::Freeze,
           .code = code,
           .where = where_name.data(),
           .frames = std::span<void* const>{frames.data(), count}.subspan(count != 0 ? 1 : 0),
           .elapsed_s = elapsed_s,
           .still_s = still_s,
           .ever_presented = ever_presented,
           .threads = stacks});
}

}
