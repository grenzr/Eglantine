// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>

#include "common/assert.h"
#include "common/common_types.h"
#include "shader_recompiler/frontend/maxwell/decode.h"
#include "shader_recompiler/frontend/maxwell/opcodes.h"

namespace Shader::Maxwell {
namespace {
#include "shader_recompiler/frontend/maxwell/sm53_decode.inc"
}

Opcode Decode(u64 insn) {
    const u16 top16 = static_cast<u16>(insn >> 48);
    const Sm53DecodeBucket bucket = SM53_DECODE_BUCKETS[top16 >> 8];
    const u32 end = static_cast<u32>(bucket.offset) + bucket.count;
    for (u32 i = bucket.offset; i < end; ++i) {
        const Sm53DecodeEntry entry = SM53_DECODE_ENTRIES[i];
        if ((top16 & entry.mask) == entry.value) {
            return entry.opcode;
        }
    }
    ASSERT_MSG(false, "Invalid insn {:#016x}", insn);
    return Opcode::NOP;
}

}
