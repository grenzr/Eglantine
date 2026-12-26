// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#if defined(_MSC_VER) && _MSC_VER <= 1944 && defined(_M_X64)

#include <cstdint>

namespace {

void ReverseBytes(uint8_t* first, uint8_t* last) noexcept {
    while (first < last) {
        --last;
        const uint8_t tmp = *first;
        *first = *last;
        *last = tmp;
        ++first;
    }
}

template <typename T>
void* UniqueTrivial(void* first_ptr, void* last_ptr) noexcept {
    auto* first = static_cast<T*>(first_ptr);
    auto* last = static_cast<T*>(last_ptr);
    if (first == last) {
        return last;
    }
    T* result = first;
    while (++first != last) {
        if (!(*result == *first)) {
            ++result;
            if (result != first) {
                *result = *first;
            }
        }
    }
    return ++result;
}

template <typename T>
void* ReplaceCopyTrivial(const void* first_ptr, const void* last_ptr, void* dest_ptr, T old_val,
                         T new_val) noexcept {
    const auto* first = static_cast<const T*>(first_ptr);
    const auto* last = static_cast<const T*>(last_ptr);
    auto* dest = static_cast<T*>(dest_ptr);
    for (; first != last; ++first, ++dest) {
        const T value = *first;
        *dest = (value == old_val) ? new_val : value;
    }
    return dest;
}

}

extern "C" {

struct StlCompatMinMaxElementResult {
    const void* min_elem;
    const void* max_elem;
};

void* __stdcall __std_rotate(void* first_ptr, void* mid_ptr, void* last_ptr) noexcept {
    auto* first = static_cast<uint8_t*>(first_ptr);
    auto* mid = static_cast<uint8_t*>(mid_ptr);
    auto* last = static_cast<uint8_t*>(last_ptr);
    if (first == mid) {
        return last;
    }
    if (mid == last) {
        return first;
    }
    ReverseBytes(first, mid);
    ReverseBytes(mid, last);
    ReverseBytes(first, last);
    return first + (last - mid);
}

void* __stdcall __std_unique_4(void* first, void* last) noexcept {
    return UniqueTrivial<uint32_t>(first, last);
}

void* __stdcall __std_unique_8(void* first, void* last) noexcept {
    return UniqueTrivial<uint64_t>(first, last);
}

void* __stdcall __std_replace_copy_1(const void* first, const void* last, void* dest,
                                     uint8_t old_val, uint8_t new_val) noexcept {
    return ReplaceCopyTrivial<uint8_t>(first, last, dest, old_val, new_val);
}

void* __stdcall __std_replace_copy_2(const void* first, const void* last, void* dest,
                                     uint16_t old_val, uint16_t new_val) noexcept {
    return ReplaceCopyTrivial<uint16_t>(first, last, dest, old_val, new_val);
}

StlCompatMinMaxElementResult __stdcall __std_minmax_element_2u(const void* first_ptr,
                                                               const void* last_ptr) noexcept {
    const auto* first = static_cast<const uint16_t*>(first_ptr);
    const auto* last = static_cast<const uint16_t*>(last_ptr);
    if (first == last) {
        return {first, first};
    }
    const uint16_t* min_elem = first;
    const uint16_t* max_elem = first;
    uint16_t min_val = *first;
    uint16_t max_val = min_val;
    for (const uint16_t* it = first + 1; it != last; ++it) {
        const uint16_t value = *it;
        if (value < min_val) {
            min_val = value;
            min_elem = it;
        }
        if (value >= max_val) {
            max_val = value;
            max_elem = it;
        }
    }
    return {min_elem, max_elem};
}

}

#endif
