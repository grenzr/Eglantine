// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "common/common_types.h"

namespace Network {

template <typename List>
class BoundedQuery {
public:
    explicit BoundedQuery(std::function<List()> query)
        : state{std::make_shared<State>(std::move(query))} {}

    void Prefetch() {
        std::scoped_lock lock{state->mutex};
        Start();
    }

    [[nodiscard]] List Get(std::chrono::milliseconds limit) {
        std::unique_lock lock{state->mutex};
        Start();
        const u64 wanted = state->finished + 1;
        const auto ready = [&] { return state->finished >= wanted; };
        if (!state->last || state->last->empty()) {
            state->done.wait(lock, ready);
        } else {
            state->done.wait_for(lock, limit, ready);
        }
        return *state->last;
    }

private:
    struct State {
        explicit State(std::function<List()> query_) : query{std::move(query_)} {}

        std::function<List()> query;
        std::mutex mutex;
        std::condition_variable done;
        std::optional<List> last;
        u64 finished{};
        bool running{};
    };

    void Start() {
        if (state->running) {
            return;
        }
        std::thread{[state = state] {
            auto result = state->query();
            {
                std::scoped_lock lock{state->mutex};
                state->last = std::move(result);
                state->running = false;
                ++state->finished;
            }
            state->done.notify_all();
        }}.detach();
        state->running = true;
    }

    std::shared_ptr<State> state;
};

}
