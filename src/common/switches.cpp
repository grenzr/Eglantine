// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>

#include "common/switches.h"

namespace Common::Switch {
namespace {

constexpr size_t SourceCount = 3;

constinit std::array<std::atomic<const char*>, Declared.size()> effective{};

struct Store {
    std::mutex mutex;
    std::deque<std::string> values;
    std::array<std::array<const char*, Declared.size()>, SourceCount> layers{};
    std::vector<void (*)()> latches;
};

Store& GetStore() {
    static Store store;
    return store;
}

bool Publish(const Store& store, size_t index) {
    const char* value = nullptr;
    for (const auto& layer : store.layers) {
        if (layer[index] != nullptr) {
            value = layer[index];
        }
    }
    return effective[index].exchange(value, std::memory_order_acq_rel) != value;
}

void RunLatches() {
    std::vector<void (*)()> latches;
    {
        Store& store = GetStore();
        std::scoped_lock lock{store.mutex};
        latches = store.latches;
    }
    for (const auto latch : latches) {
        latch();
    }
}

bool Parses(Type type, const std::string& value) {
    if (value.empty()) {
        return true;
    }
    char* end = nullptr;
    switch (type) {
    case Type::toggle:
    case Type::integer:
        static_cast<void>(std::strtoll(value.c_str(), &end, 0));
        break;
    case Type::float_:
        static_cast<void>(std::strtod(value.c_str(), &end));
        break;
    default:
        return true;
    }
    return *end == '\0';
}

bool ApplyOne(std::string_view assignment) {
    const size_t equals = assignment.find('=');
    const std::string_view name = assignment.substr(0, equals);
    const auto index = IndexOf(name);
    if (equals == std::string_view::npos || !index) {
        std::fprintf(stderr, "--set %.*s: expected name=value with a declared switch name\n",
                     static_cast<int>(assignment.size()), assignment.data());
        return false;
    }
    const std::string value{assignment.substr(equals + 1)};
    if (!Parses(Declared[*index].type, value)) {
        std::fprintf(stderr, "--set %.*s: the value is not a number\n",
                     static_cast<int>(assignment.size()), assignment.data());
    }
    return Set(name, value, Source::CommandLine);
}

int Consume(int argc, const char* const* argv, int index, bool& ok) {
    const std::string_view argument{argv[index]};
    if (argument == "--set") {
        if (index + 1 >= argc) {
            std::fprintf(stderr, "--set needs name=value\n");
            ok = false;
            return 1;
        }
        ok &= ApplyOne(argv[index + 1]);
        return 2;
    }
    if (argument.starts_with("--set=")) {
        ok &= ApplyOne(argument.substr(6));
        return 1;
    }
    return 0;
}

}

const char* Get(Name name) {
    return effective[name.index].load(std::memory_order_acquire);
}

const char* Find(std::string_view name) {
    const auto index = IndexOf(name);
    return index ? effective[*index].load(std::memory_order_acquire) : nullptr;
}

bool Set(std::string_view name, std::optional<std::string_view> value, Source source) {
    const auto index = IndexOf(name);
    if (!index) {
        return false;
    }
    bool changed = false;
    {
        Store& store = GetStore();
        std::scoped_lock lock{store.mutex};
        const char* stored = nullptr;
        if (value) {
            const auto found = std::ranges::find(store.values, *value);
            stored = found != store.values.end() ? found->c_str()
                                                 : store.values.emplace_back(*value).c_str();
        }
        store.layers[static_cast<size_t>(source)][*index] = stored;
        changed = Publish(store, *index);
    }
    if (changed) {
        RunLatches();
    }
    return true;
}

void Clear(Source source) {
    bool changed = false;
    {
        Store& store = GetStore();
        std::scoped_lock lock{store.mutex};
        store.layers[static_cast<size_t>(source)].fill(nullptr);
        for (size_t index = 0; index < Declared.size(); ++index) {
            changed |= Publish(store, index);
        }
    }
    if (changed) {
        RunLatches();
    }
}

bool FromCommandLine(std::string_view name) {
    const auto index = IndexOf(name);
    if (!index) {
        return false;
    }
    Store& store = GetStore();
    std::scoped_lock lock{store.mutex};
    return store.layers[static_cast<size_t>(Source::CommandLine)][*index] != nullptr;
}

bool ApplyArguments(int argc, const char* const* argv) {
    bool ok = true;
    for (int i = 1; i < argc && std::string_view{argv[i]} != "--";) {
        const int used = Consume(argc, argv, i, ok);
        i += used == 0 ? 1 : used;
    }
    return ok;
}

bool TakeArguments(int& argc, char** argv) {
    bool ok = true;
    int kept = 1;
    for (int i = 1; i < argc;) {
        const int used = Consume(argc, argv, i, ok);
        if (used == 0) {
            argv[kept++] = argv[i++];
        } else {
            i += used;
        }
    }
    argc = kept;
    argv[argc] = nullptr;
    return ok;
}

std::vector<std::pair<std::string_view, std::string>> Active() {
    std::vector<std::pair<std::string_view, std::string>> active;
    for (size_t index = 0; index < Declared.size(); ++index) {
        if (const char* value = effective[index].load(std::memory_order_acquire)) {
            active.emplace_back(Declared[index].name, value);
        }
    }
    return active;
}

Latch::Latch(void (*function)()) {
    {
        Store& store = GetStore();
        std::scoped_lock lock{store.mutex};
        store.latches.push_back(function);
    }
    function();
}

}
