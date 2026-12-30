// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#include "common/assert.h"
#include "common/common_types.h"

namespace Core {

class ScarletNxStack {
public:
    static constexpr std::size_t Size = 32 * 1024 * 1024;
    static constexpr std::size_t GuardSize = 64 * 1024;
    static constexpr std::size_t Usable = Size - GuardSize;

    ScarletNxStack() {
#ifdef _WIN32
        m_base = static_cast<u8*>(VirtualAlloc(nullptr, Size, MEM_RESERVE, PAGE_NOACCESS));
        const auto stack = m_base ? VirtualAlloc(m_base + GuardSize, Usable, MEM_COMMIT,
                                                 PAGE_READWRITE)
                                  : nullptr;
        ASSERT_MSG(stack, "cannot allocate a guest stack");
#else
        void* const stack =
            mmap(nullptr, Size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        ASSERT_MSG(stack != MAP_FAILED, "cannot allocate a guest stack");
        m_base = static_cast<u8*>(stack);
        mprotect(m_base, GuardSize, PROT_NONE);
#endif
    }

    ~ScarletNxStack() {
#ifdef _WIN32
        VirtualFree(m_base, 0, MEM_RELEASE);
#else
        munmap(m_base, Size);
#endif
    }

    ScarletNxStack(const ScarletNxStack&) = delete;
    ScarletNxStack& operator=(const ScarletNxStack&) = delete;

    u8* Top() const {
        return m_base + Size;
    }

private:
    u8* m_base{};
};

}
