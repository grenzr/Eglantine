// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <bit>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

#include "common/common_types.h"

namespace Vulkan::Streamline {

[[nodiscard]] constexpr std::string_view MessageBody(std::string_view text) {
    while (text.starts_with('[')) {
        const size_t end = text.find(']');
        if (end == std::string_view::npos) {
            break;
        }
        text.remove_prefix(end + 1);
    }
    return text;
}

class RepeatedMessages {
public:
    static constexpr size_t MaxMessages = 256;

    [[nodiscard]] u64 Note(std::string_view text) {
        const std::string_view body = MessageBody(text);
        std::scoped_lock lock{mutex};
        auto it = counts.find(body);
        if (it == counts.end()) {
            if (counts.size() >= MaxMessages) {
                return 1;
            }
            it = counts.emplace(std::string{body}, 0).first;
        }
        const u64 count = ++it->second;
        return std::has_single_bit(count) ? count : 0;
    }

private:
    std::mutex mutex;
    std::map<std::string, u64, std::less<>> counts;
};

}
