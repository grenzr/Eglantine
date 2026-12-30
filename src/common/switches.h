// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/common_types.h"

namespace Common::Switch {

enum class Type : u8 { presence, toggle, integer, float_, string, path };

struct Info {
    std::string_view name;
    Type type;
    std::string_view category;
    std::string_view default_value;
};

inline constexpr std::array Declared{
#include "common/settings_switches.inc"
};

[[nodiscard]] constexpr std::optional<size_t> IndexOf(std::string_view name) {
    size_t first = 0;
    size_t last = Declared.size();
    while (first < last) {
        const size_t middle = first + (last - first) / 2;
        if (Declared[middle].name < name) {
            first = middle + 1;
        } else {
            last = middle;
        }
    }
    if (first < Declared.size() && Declared[first].name == name) {
        return first;
    }
    return std::nullopt;
}

struct Name {
    consteval Name(const char* literal) : index{IndexOf(literal).value()} {}
    size_t index;
};

enum class Source : u8 { Config, File, CommandLine };

[[nodiscard]] const char* Get(Name name);

[[nodiscard]] const char* Find(std::string_view name);

bool Set(std::string_view name, std::optional<std::string_view> value,
         Source source = Source::CommandLine);

void Clear(Source source);

[[nodiscard]] bool FromCommandLine(std::string_view name);

bool ApplyArguments(int argc, const char* const* argv);

bool TakeArguments(int& argc, char** argv);

[[nodiscard]] std::vector<std::pair<std::string_view, std::string>> Active();

class Latch {
public:
    explicit Latch(void (*function)());
};

}
