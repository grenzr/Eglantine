// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <utility>

#include "common/alignment.h"
#include "common/common_types.h"
#include "common/range_sets.inc"
#include "common/scope_exit.h"
#include "core/device_memory_manager.h"

namespace VideoCommon {

class PendingCpuWrites {
public:
    struct Callbacks {
        std::function<void(const std::function<void(DAddr, size_t)>&)> for_each;
        std::function<void(DAddr)> begin_readback;
        std::function<void()> end_readback;
        std::function<u64()> generation;
    };

    void SetCallbacks(Callbacks source) {
        callbacks = std::move(source);
        active = static_cast<bool>(callbacks.for_each) ||
                 static_cast<bool>(callbacks.begin_readback) ||
                 static_cast<bool>(callbacks.end_readback) ||
                 static_cast<bool>(callbacks.generation);
    }

    [[nodiscard]] bool Active() const noexcept {
        return active;
    }

    template <typename WriteFn>
    void Write(DAddr device_addr, std::span<const u8> data, const u8* owned,
               const Common::RangeSet<DAddr>* skip, WriteFn&& write) {
        size_t offset = 0;
        while (offset < data.size()) {
            const DAddr address = device_addr + offset;
            const DAddr page_start = Common::AlignDown(address, Core::DEVICE_PAGESIZE);
            const size_t page_remaining =
                static_cast<size_t>((page_start + Core::DEVICE_PAGESIZE) - address);
            const size_t amount = (std::min)(data.size() - offset, page_remaining);
            WritePage(page_start, address, data.subspan(offset, amount),
                      owned ? owned + offset : nullptr, skip, write);
            offset += amount;
        }
    }

private:
    void RefillPending() {
        if (!callbacks.for_each) {
            return;
        }
        if (!pending_cache) {
            pending_cache.emplace();
        } else {
            pending_cache->Clear();
        }
        callbacks.for_each([this](DAddr address, size_t size) {
            pending_cache->Add(address, size);
        });
    }

    void RefreshPending() {
        if (!callbacks.generation) {
            RefillPending();
            return;
        }
        const u64 generation = callbacks.generation();
        if (pending_cache && generation == pending_generation) {
            return;
        }
        pending_generation = generation;
        RefillPending();
    }

    template <typename WriteFn>
    void WritePage(DAddr page_start, DAddr start, std::span<const u8> data, const u8* owned,
                   const Common::RangeSet<DAddr>* skip, WriteFn& write) {
        std::unique_lock lock{mutex, std::defer_lock};
        bool marked = false;
        if (active) {
            lock.lock();
            if (callbacks.begin_readback) {
                callbacks.begin_readback(page_start);
            }
            marked = true;
            std::atomic_thread_fence(std::memory_order_seq_cst);
            RefreshPending();
        }
        SCOPE_EXIT {
            if (marked && callbacks.end_readback) {
                callbacks.end_readback();
            }
        };
        const bool has_pending =
            pending_cache && pending_cache->Intersects(start, data.size());
        const bool has_skip = skip && skip->Intersects(start, data.size());
        if (!owned && !has_pending && !has_skip) {
            write(start, data.data(), data.size());
            return;
        }
        const auto write_masked = [&](const u8* mask) {
            constexpr u64 all_owned = 0x0101010101010101ULL;
            size_t position = 0;
            while (position < data.size()) {
                while (position < data.size() && mask[position] == 0) {
                    ++position;
                }
                const size_t begin = position;
                while (position + 8 <= data.size()) {
                    u64 word;
                    std::memcpy(&word, mask + position, sizeof(word));
                    if (word != all_owned) {
                        break;
                    }
                    position += 8;
                }
                while (position < data.size() && mask[position] != 0) {
                    ++position;
                }
                if (position > begin) {
                    write(start + begin, data.data() + begin, position - begin);
                }
            }
        };
        if (!has_pending && !has_skip) {
            write_masked(owned);
            return;
        }
        std::array<u8, Core::DEVICE_PAGESIZE> mask;
        if (owned) {
            std::memcpy(mask.data(), owned, data.size());
        } else {
            std::memset(mask.data(), 1, data.size());
        }
        const auto clear = [&](DAddr lower, DAddr upper) {
            const size_t begin = static_cast<size_t>(lower - start);
            const size_t end = static_cast<size_t>(upper - start);
            if (end > begin) {
                std::memset(mask.data() + begin, 0, end - begin);
            }
        };
        if (has_pending) {
            pending_cache->ForEachInRange(start, data.size(),
                                          [&](DAddr lower, DAddr upper) {
                                              clear(lower, upper);
                                          });
        }
        if (has_skip) {
            skip->ForEachInRange(start, data.size(), [&](DAddr lower, DAddr upper) {
                clear(lower, upper);
            });
        }
        write_masked(mask.data());
    }

    Callbacks callbacks;
    bool active{};
    std::mutex mutex;
    std::optional<Common::RangeSet<DAddr>> pending_cache;
    u64 pending_generation{};
};

}
