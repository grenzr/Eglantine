// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <compare>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include "tests/formal/explorer.h"

namespace {

enum class PresentWait { Current, Probe, Ahead, None };
enum class Reuse { AfterPresent, AfterDisplayRelease };

struct Rules {
    PresentWait present{PresentWait::Current};
    Reuse reuse{Reuse::AfterPresent};
    int slots{1};
    int frames{4};
    bool late_draw{};
    bool fence_after_all_work{true};
    bool resnapshot{true};
    bool suspension_check{true};
    bool release_after_fence{};
    bool check_run{true};
    bool check_release{};
};

enum class Guest {
    Reuse,
    WriteAcquire,
    WriteDraw,
    LoadSuspensions,
    SubmitWaiter,
    SubmitReleaser,
    Present,
    WaitPrevious,
    WaitBehind,
};
enum class Gpu { Idle, Refresh, Dispatch };
enum class Entry { Acquire, Draw, Fence };

struct Words {
    int acquire{};
    int draw{};
    auto operator<=>(const Words&) const = default;
};

struct List {
    bool releaser{};
    int frame{};
    int snapshot{};
    Words words{};
    Entry next{Entry::Acquire};
    auto operator<=>(const List&) const = default;
};

class FrameHandoff {
public:
    struct State {
        Guest guest{Guest::Reuse};
        int frame{1};
        std::array<Words, 2> memory{};
        int loaded_suspensions{};
        std::vector<List> gpu_queue;
        Gpu gpu{Gpu::Idle};
        std::vector<List> channel;
        std::size_t refresh{};
        bool suspended{};
        int awaited{};
        int suspensions{};
        int semaphore{};
        int fence{};
        int queued_releases{};
        int released{};
        int ran_frame{};
        int ran_word{};
        auto operator<=>(const State&) const = default;
    };

    explicit FrameHandoff(const Rules& rules_) : rules{rules_} {}

    [[nodiscard]] State Initial() const {
        return {};
    }

    [[nodiscard]] std::string_view Broken(const State& s) const {
        if (rules.check_run && s.ran_word != s.ran_frame) {
            return "the GPU ran words the game wrote for another frame";
        }
        if (rules.check_release && s.released > s.fence) {
            return "a frame was released to the game before the GPU finished it";
        }
        return {};
    }

    [[nodiscard]] bool Finished(const State& s) const {
        return s.frame > rules.frames && s.gpu_queue.empty() && s.channel.empty() &&
               s.released == s.queued_releases;
    }

    template <typename Emit>
    void Steps(const State& s, const Emit& emit) const {
        GameSteps(s, emit);
        DisplaySteps(s, emit);
        GpuSteps(s, emit);
    }

private:
    [[nodiscard]] std::size_t Slot(int frame) const {
        return static_cast<std::size_t>((frame - 1) % rules.slots);
    }

    template <typename Emit>
    void GameSteps(const State& s, const Emit& emit) const {
        const std::string f = std::to_string(s.frame);
        State n = s;
        const auto reply = [&](std::string why) {
            n.queued_releases = s.frame;
            ++n.frame;
            n.guest = Guest::Reuse;
            emit("present " + f + " returns to the game: " + why, n);
        };
        switch (s.guest) {
        case Guest::Reuse:
            if (s.frame <= rules.frames &&
                (rules.reuse == Reuse::AfterPresent || s.released >= s.frame - rules.slots)) {
                n.guest = Guest::WriteAcquire;
                emit("game starts writing the command memory for frame " + f, n);
            }
            break;
        case Guest::WriteAcquire:
            n.memory[Slot(s.frame)].acquire = s.frame;
            n.guest = rules.late_draw ? Guest::LoadSuspensions : Guest::WriteDraw;
            emit("game writes the acquire for frame " + f, n);
            break;
        case Guest::WriteDraw:
            n.memory[Slot(s.frame)].draw = s.frame;
            n.guest = rules.late_draw ? Guest::SubmitReleaser : Guest::LoadSuspensions;
            emit("game writes the draw for frame " + f, n);
            break;
        case Guest::LoadSuspensions:
            n.loaded_suspensions = s.suspensions;
            n.guest = Guest::SubmitWaiter;
            emit("submit " + f + " reads the channel's suspension count", n);
            break;
        case Guest::SubmitWaiter:
            n.gpu_queue.push_back({.frame = s.frame,
                                   .snapshot = s.loaded_suspensions,
                                   .words = s.memory[Slot(s.frame)]});
            n.guest = rules.late_draw ? Guest::WriteDraw : Guest::SubmitReleaser;
            emit("submit " + f + " copies the words and queues the list", n);
            break;
        case Guest::SubmitReleaser:
            n.gpu_queue.push_back({.releaser = true, .frame = s.frame});
            n.guest = Guest::Present;
            emit("game submits the list that releases the semaphore for frame " + f, n);
            break;
        case Guest::Present:
            PresentSteps(s, n, emit, reply);
            break;
        case Guest::WaitPrevious:
            if (s.fence >= s.frame - 1) {
                reply("it only waited for the previous frame's fence");
            }
            break;
        case Guest::WaitBehind:
            if (s.fence >= s.frame) {
                reply("the GPU was behind, so it waited for this frame's fence");
            }
            break;
        }
    }

    void PresentSteps(const State& s, State& n, const auto& emit, const auto& reply) const {
        const std::string f = std::to_string(s.frame);
        switch (rules.present) {
        case PresentWait::Current:
            if (s.fence >= s.frame) {
                reply("this frame's fence is reached");
            }
            break;
        case PresentWait::Probe:
            if (s.fence >= s.frame) {
                reply("this frame's fence is reached");
            } else if (s.suspended) {
                n.guest = Guest::WaitPrevious;
                emit("present " + f + " sees a suspended channel and gives up on this frame", n);
            }
            break;
        case PresentWait::Ahead:
            if (s.fence >= s.frame - 1) {
                reply("the previous frame's fence is reached");
            } else {
                n.guest = Guest::WaitBehind;
                emit("present " + f + " finds the previous frame still on the GPU", n);
            }
            break;
        case PresentWait::None:
            reply("it does not wait");
            break;
        }
    }

    template <typename Emit>
    void DisplaySteps(const State& s, const Emit& emit) const {
        if (s.released < s.queued_releases &&
            (!rules.release_after_fence || s.fence > s.released)) {
            State n = s;
            ++n.released;
            emit("the display release timer fires for frame " + std::to_string(n.released), n);
        }
    }

    [[nodiscard]] Words Parsed(const State& s, const List& list) const {
        const bool use_copy = !rules.suspension_check ||
                              (list.snapshot == s.suspensions && list.snapshot % 2 == 0);
        return use_copy ? list.words : s.memory[Slot(list.frame)];
    }

    template <typename Emit>
    void GpuSteps(const State& s, const Emit& emit) const {
        switch (s.gpu) {
        case Gpu::Idle:
            GpuIdleSteps(s, emit);
            break;
        case Gpu::Refresh: {
            State n = s;
            List& list = n.channel[s.refresh];
            list.words = s.memory[Slot(list.frame)];
            list.snapshot = s.suspensions;
            const bool last = s.refresh + 1 == s.channel.size();
            n.refresh = last ? 0 : s.refresh + 1;
            n.gpu = last ? Gpu::Dispatch : Gpu::Refresh;
            emit("GPU thread copies the list of frame " + std::to_string(list.frame) +
                     " from memory again",
                 n);
            break;
        }
        case Gpu::Dispatch:
            GpuDispatchStep(s, emit);
            break;
        }
    }

    template <typename Emit>
    void GpuIdleSteps(const State& s, const Emit& emit) const {
        if (!s.gpu_queue.empty()) {
            State n = s;
            List list = s.gpu_queue.front();
            n.gpu_queue.erase(n.gpu_queue.begin());
            const std::string f = std::to_string(list.frame);
            if (list.releaser) {
                n.semaphore = list.frame;
                if (!rules.fence_after_all_work) {
                    n.fence = list.frame;
                }
                emit("GPU thread releases the semaphore for frame " + f, n);
            } else {
                if (rules.resnapshot && s.suspensions % 2 == 0 &&
                    list.snapshot != s.suspensions) {
                    list.words = s.memory[Slot(list.frame)];
                    list.snapshot = s.suspensions;
                }
                n.channel.push_back(list);
                n.gpu = s.suspended ? Gpu::Idle : Gpu::Dispatch;
                emit("GPU thread takes the list of frame " + f, n);
            }
        }
        if (s.suspended && s.semaphore >= s.awaited) {
            State n = s;
            n.suspended = false;
            ++n.suspensions;
            n.refresh = 0;
            n.gpu = rules.resnapshot ? Gpu::Refresh : Gpu::Dispatch;
            emit("GPU thread resumes the suspended channel", n);
        }
    }

    template <typename Emit>
    void GpuDispatchStep(const State& s, const Emit& emit) const {
        State n = s;
        const List& list = s.channel.front();
        const Words words = Parsed(s, list);
        const std::string f = std::to_string(list.frame);
        switch (list.next) {
        case Entry::Acquire:
            n.ran_frame = list.frame;
            n.ran_word = words.acquire;
            n.awaited = words.acquire;
            n.channel.front().next = Entry::Draw;
            if (s.semaphore < words.acquire) {
                n.suspended = true;
                ++n.suspensions;
                n.gpu = Gpu::Idle;
                emit("GPU thread suspends the channel on the acquire of frame " + f, n);
            } else {
                emit("GPU thread passes the acquire of frame " + f, n);
            }
            break;
        case Entry::Draw:
            n.ran_frame = list.frame;
            n.ran_word = words.draw;
            n.channel.front().next = Entry::Fence;
            emit("GPU thread runs the draw of frame " + f + "; the words are from frame " +
                     std::to_string(words.draw),
                 n);
            break;
        case Entry::Fence:
            if (rules.fence_after_all_work) {
                n.fence = list.frame;
            }
            n.channel.erase(n.channel.begin());
            n.gpu = n.channel.empty() ? Gpu::Idle : Gpu::Dispatch;
            emit("GPU thread signals the fence of frame " + f, n);
            break;
        }
    }

    Rules rules;
};

Formal::Outcome Check(const Rules& rules) {
    return Formal::Explore(FrameHandoff{rules});
}

}

#define REQUIRE_HOLDS(...)                                                                         \
    do {                                                                                           \
        const auto outcome = Check(__VA_ARGS__);                                                   \
        INFO(outcome.Describe());                                                                  \
        REQUIRE(outcome.Holds());                                                                  \
    } while (false)

#define REQUIRE_BREAKS(...)                                                                        \
    do {                                                                                           \
        const auto outcome = Check(__VA_ARGS__);                                                   \
        INFO(outcome.Describe());                                                                  \
        REQUIRE_FALSE(outcome.broken.empty());                                                     \
    } while (false)

TEST_CASE("Frame handoff: waiting for the current frame protects its command memory",
          "[formal][frame_handoff]") {
    REQUIRE_HOLDS(Rules{.check_release = true});
    REQUIRE_HOLDS(Rules{.late_draw = true, .check_release = true});
    REQUIRE_HOLDS(Rules{.late_draw = true, .resnapshot = false});
}

TEST_CASE("Frame handoff: running ahead is safe with two sets of command memory",
          "[formal][frame_handoff]") {
    REQUIRE_HOLDS(Rules{.present = PresentWait::Probe, .slots = 2});
    REQUIRE_HOLDS(Rules{.present = PresentWait::Ahead, .slots = 2});
}

TEST_CASE("Frame handoff finding: running ahead with one set of command memory runs another frame",
          "[formal][frame_handoff][finding]") {
    REQUIRE_BREAKS(Rules{.present = PresentWait::Probe});
    REQUIRE_BREAKS(Rules{.present = PresentWait::Probe, .resnapshot = false});
    REQUIRE_BREAKS(Rules{.present = PresentWait::Ahead});
}

TEST_CASE("Frame handoff finding: the display release does not wait for the GPU",
          "[formal][frame_handoff][finding]") {
    constexpr Rules release{.present = PresentWait::Probe, .reuse = Reuse::AfterDisplayRelease};
    Rules only_release = release;
    only_release.check_run = false;
    only_release.check_release = true;
    REQUIRE_BREAKS(only_release);
    REQUIRE_BREAKS(release);
}

TEST_CASE("Frame handoff candidate: a display release that waits for the GPU protects the game",
          "[formal][frame_handoff][candidate]") {
    REQUIRE_HOLDS(Rules{.present = PresentWait::Probe,
                        .reuse = Reuse::AfterDisplayRelease,
                        .release_after_fence = true,
                        .check_release = true});
}

TEST_CASE("Frame handoff limit: work after the present fence is not protected",
          "[formal][frame_handoff][limit]") {
    REQUIRE_BREAKS(Rules{.fence_after_all_work = false});
}

TEST_CASE("Frame handoff: removing a guard is caught", "[formal][frame_handoff][broken]") {
    REQUIRE_BREAKS(Rules{.present = PresentWait::None});
    REQUIRE_BREAKS(Rules{.present = PresentWait::None, .check_run = false, .check_release = true});
    REQUIRE_BREAKS(Rules{.late_draw = true, .resnapshot = false, .suspension_check = false});
}
