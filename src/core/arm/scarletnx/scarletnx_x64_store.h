// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <cstring>

#include "common/common_types.h"

namespace Core::ScarletNxX64 {

struct Store {
    enum class Source {
        Register,
        Xmm,
        Immediate,
    };

    u64 address{};
    std::size_t size{};
    std::size_t length{};
    Source source{Source::Register};
    unsigned index{};
    std::size_t source_offset{};
    std::array<u8, 8> immediate{};
};

inline bool DecodeStore(const u8* code, const std::array<u64, 16>& regs, u64 arena, u64 fault_address,
                        std::size_t page_size, Store& result) {
    if (code == nullptr || page_size == 0) {
        return false;
    }
    std::size_t pos = 0;
    u8 operand_size = 0;
    u8 rep = 0;
    for (unsigned prefixes = 0; prefixes < 4; ++prefixes) {
        const u8 prefix = code[pos];
        if (prefix == 0x66) {
            operand_size = prefix;
            ++pos;
        } else if (prefix == 0xf2 || prefix == 0xf3) {
            rep = prefix;
            ++pos;
        } else {
            break;
        }
    }
    const u8 rex = (code[pos] & 0xf0) == 0x40 ? code[pos++] : 0;
    const u8 op = code[pos++];
    bool vector = false;
    bool immediate = false;
    bool immediate_sign_extend = false;
    std::size_t immediate_size = 0;
    std::size_t size = 0;
    std::size_t source_offset = 0;
    if (op == 0x0f) {
        vector = true;
        const u8 second = code[pos++];
        if (second == 0x7f && (rep == 0xf3 || operand_size == 0x66)) {
            size = 16;
        } else if (second == 0x11 && (operand_size == 0 || operand_size == 0x66)) {
            size = rep == 0xf3 ? 4 : rep == 0xf2 ? 8 : 16;
        } else if (second == 0x7e && operand_size == 0x66 && rep == 0) {
            size = (rex & 8) != 0 ? 8 : 4;
        } else if (second == 0xd6 && operand_size == 0x66 && rep == 0) {
            size = 8;
        } else if ((second == 0x29 || second == 0x2b) &&
                   (operand_size == 0 || operand_size == 0x66) && rep == 0) {
            size = 16;
        } else if (second == 0xe7 && operand_size == 0x66 && rep == 0) {
            size = 16;
        } else if ((second == 0x13 || second == 0x17) && (operand_size == 0 || operand_size == 0x66) &&
                   rep == 0) {
            size = 8;
            source_offset = second == 0x17 ? 8 : 0;
        } else if (second == 0xc3 && operand_size == 0 && rep == 0) {
            vector = false;
            size = (rex & 8) != 0 ? 8 : 4;
        } else {
            return false;
        }
    } else if (op == 0x88 || op == 0x89) {
        if (rep != 0 || (operand_size != 0 && operand_size != 0x66)) {
            return false;
        }
        if (op == 0x88) {
            size = 1;
        } else if ((rex & 8) != 0) {
            size = 8;
        } else {
            size = operand_size == 0x66 ? 2 : 4;
        }
    } else if (op == 0xc6) {
        immediate = true;
        size = 1;
        immediate_size = 1;
    } else if (op == 0xc7) {
        immediate = true;
        if ((rex & 8) != 0) {
            size = 8;
            immediate_size = 4;
            immediate_sign_extend = true;
        } else if (operand_size == 0x66) {
            size = 2;
            immediate_size = 2;
        } else {
            size = 4;
            immediate_size = 4;
        }
    } else {
        return false;
    }

    const u8 modrm = code[pos++];
    const u8 mod = modrm >> 6;
    const unsigned reg = ((modrm >> 3) & 7) | ((rex & 4) << 1);
    if (mod == 3 || (size == 1 && rex == 0 && reg >= 4) || (immediate && reg != 0)) {
        return false;
    }
    unsigned rm = (modrm & 7) | ((rex & 1) << 3);
    unsigned index = 4;
    unsigned scale = 0;
    if ((modrm & 7) == 4) {
        const u8 sib = code[pos++];
        rm = (sib & 7) | ((rex & 1) << 3);
        index = ((sib >> 3) & 7) | ((rex & 2) << 2);
        scale = sib >> 6;
        if (mod == 0 && (rm & 7) == 5) {
            return false;
        }
    } else if (mod == 0 && (modrm & 7) == 5) {
        return false;
    }
    s32 displacement = 0;
    if (mod == 1) {
        displacement = static_cast<s8>(code[pos++]);
    } else if (mod == 2) {
        std::memcpy(&displacement, code + pos, sizeof(displacement));
        pos += sizeof(displacement);
    }
    u64 address = regs[rm];
    if (index != 4) {
        address += regs[index] << scale;
    }
    address += static_cast<u64>(static_cast<s64>(displacement));
    address -= arena;
    if (address != fault_address || size > page_size - (address % page_size)) {
        return false;
    }

    result = {};
    result.address = address;
    result.size = size;
    result.source = immediate ? Store::Source::Immediate
                              : vector ? Store::Source::Xmm
                                       : Store::Source::Register;
    result.index = immediate ? 0 : reg;
    result.source_offset = source_offset;
    if (immediate) {
        if (immediate_sign_extend) {
            s32 value{};
            std::memcpy(&value, code + pos, sizeof(value));
            const s64 extended = value;
            std::memcpy(result.immediate.data(), &extended, sizeof(extended));
        } else {
            std::memcpy(result.immediate.data(), code + pos, immediate_size);
        }
        pos += immediate_size;
    }
    result.length = pos;
    return true;
}

}
