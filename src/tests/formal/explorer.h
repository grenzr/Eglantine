// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <deque>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Formal {

struct Outcome {
    bool complete{};
    std::size_t states{};
    std::string broken;
    std::vector<std::string> path;

    [[nodiscard]] bool Holds() const {
        return complete && broken.empty();
    }

    [[nodiscard]] std::string Describe() const {
        std::string text = Holds() ? "holds in every order of steps"
                           : broken.empty() ? "stopped at the state limit"
                                            : "breaks: " + broken;
        text += " (" + std::to_string(states) + " states)";
        for (std::size_t i = 0; i < path.size(); ++i) {
            text += "\n  " + std::to_string(i + 1) + ". " + path[i];
        }
        return text;
    }
};

template <typename Model>
[[nodiscard]] Outcome Explore(const Model& model, std::size_t limit = 1'000'000) {
    using State = typename Model::State;
    struct Visit {
        const State* parent;
        std::string step;
    };
    std::map<State, Visit> visited;
    std::deque<const State*> pending;
    Outcome outcome;

    const auto add = [&](State state, const State* parent, std::string step) {
        const auto [it, inserted] =
            visited.try_emplace(std::move(state), Visit{parent, std::move(step)});
        if (inserted) {
            pending.push_back(&it->first);
        }
    };
    const auto stop = [&](const State* state, std::string_view broken) {
        outcome.broken = broken;
        for (; state != nullptr; state = visited.at(*state).parent) {
            if (const std::string& step = visited.at(*state).step; !step.empty()) {
                outcome.path.push_back(step);
            }
        }
        std::ranges::reverse(outcome.path);
        outcome.states = visited.size();
        return outcome;
    };

    add(model.Initial(), nullptr, {});
    while (!pending.empty()) {
        const State* const state = pending.front();
        pending.pop_front();
        if (const std::string_view broken = model.Broken(*state); !broken.empty()) {
            return stop(state, broken);
        }
        bool moved = false;
        model.Steps(*state, [&](std::string step, State next) {
            moved = true;
            add(std::move(next), state, std::move(step));
        });
        if (!moved && !model.Finished(*state)) {
            return stop(state, "nothing can continue");
        }
        if (visited.size() > limit) {
            outcome.states = visited.size();
            return outcome;
        }
    }
    outcome.complete = true;
    outcome.states = visited.size();
    return outcome;
}

}
