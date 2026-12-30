// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

/* This file is part of the dynarmic project.
 * Copyright (c) 2022 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#include <atomic>
#include <immintrin.h>

#include "dynarmic/backend/x64/xbyak.h"
#include "dynarmic/common/spin_lock.h"

namespace Dynarmic {

void EmitSpinLockLock(Xbyak::CodeGenerator& code, Xbyak::Reg64 ptr, Xbyak::Reg32 tmp, bool waitpkg) {
    Xbyak::Label start, loop;
    code.jmp(start, code.T_NEAR);
    code.L(loop);

    if (waitpkg) {
        Xbyak::Label released;
        code.push(Xbyak::util::rax);
        code.push(Xbyak::util::rbx);
        code.push(Xbyak::util::rdx);

        code.db(0xF3);
        if (ptr.getIdx() >= 8) code.db(0x41);
        code.db(0x0F); code.db(0xAE);
        code.db(uint8_t((3 << 6) | ((6 & 7) << 3) | (ptr.getIdx() & 7)));

        code.cmp(code.dword[ptr], 0);
        code.je(released);
        code.mov(Xbyak::util::eax, 0xFFFFFFFF);
        code.mov(Xbyak::util::edx, Xbyak::util::eax);
        code.mov(Xbyak::util::ebx, 1);
        code.umwait(Xbyak::util::ebx);
        code.L(released);
        code.pop(Xbyak::util::rdx);
        code.pop(Xbyak::util::rbx);
        code.pop(Xbyak::util::rax);
    } else {
        code.pause();
    }
    code.L(start);
    code.mov(tmp, 1);
     code.xchg(code.dword[ptr], tmp);
    code.test(tmp, tmp);
    code.jnz(loop, code.T_NEAR);
}

void EmitSpinLockUnlock(Xbyak::CodeGenerator& code, Xbyak::Reg64 ptr, Xbyak::Reg32 tmp) {
    code.xor_(tmp, tmp);
    code.xchg(code.dword[ptr], tmp);
    code.mfence();
}

void SpinLock::Lock() noexcept {
#if defined(__cpp_lib_atomic_ref)
    const std::atomic_ref<int> lock{storage};
    while (lock.exchange(1) != 0) {
        while (lock.load(std::memory_order_relaxed) != 0) {
            _mm_pause();
        }
    }
#else
    while (__atomic_exchange_n(&storage, 1, __ATOMIC_SEQ_CST) != 0) {
        while (__atomic_load_n(&storage, __ATOMIC_RELAXED) != 0) {
            _mm_pause();
        }
    }
#endif
}

void SpinLock::Unlock() noexcept {
#if defined(__cpp_lib_atomic_ref)
    std::atomic_ref<int>{storage}.store(0);
#else
    __atomic_store_n(&storage, 0, __ATOMIC_SEQ_CST);
#endif
}

}
