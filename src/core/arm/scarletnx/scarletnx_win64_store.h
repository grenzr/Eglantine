// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstring>
#include <windows.h>

#include "common/common_types.h"
#include "core/arm/scarletnx/scarletnx_x64_store.h"

namespace Core::ScarletNxWin64 {

template <size_t PageSize, typename Write>
bool TryStore(CONTEXT& context, uintptr_t arena, u64 fault_address, Write write) {
    const auto* code = reinterpret_cast<const u8*>(context.Rip);
    if (code == nullptr) {
        return false;
    }
    const std::array<u64, 16> regs{context.Rax, context.Rcx, context.Rdx, context.Rbx,
                                   context.Rsp, context.Rbp, context.Rsi, context.Rdi,
                                   context.R8,  context.R9,  context.R10, context.R11,
                                   context.R12, context.R13, context.R14, context.R15};
    ScarletNxX64::Store store;
    if (!ScarletNxX64::DecodeStore(code, regs, arena, fault_address, PageSize, store)) {
        return false;
    }
    const void* data{};
    if (store.source == ScarletNxX64::Store::Source::Register) {
        data = &regs[store.index];
    } else if (store.source == ScarletNxX64::Store::Source::Xmm) {
        if (store.index >= 16) {
            return false;
        }
        data = reinterpret_cast<const u8*>(&context.FltSave.XmmRegisters[store.index]) +
               store.source_offset;
    } else {
        data = store.immediate.data();
    }
    if (!write(store.address, data, store.size)) {
        return false;
    }
    context.Rip += store.length;
    return true;
}

}
