// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// Adapted from https://github.com/zortos293/Lichii/commit/095fa7148b2de61f1b07fece0967f70f5074a99c

#pragma once

#include <array>

#include "common/common_types.h"

namespace VideoCommon {

struct CleanInvalGenerations {
    u64 pipeline{~u64{0}};
    u64 texture{~u64{0}};
    u64 query{~u64{0}};
    u64 gpu_written{~u64{0}};

    bool operator==(const CleanInvalGenerations&) const = default;
};

class CleanInvalTable {
public:
    static constexpr size_t TableSize = 128;

    void Sync(CleanInvalGenerations generations) noexcept {
        if (generations_ != generations) {
            generations_ = generations;
            if (++epoch_ == 0) {
                entries_.fill({});
                epoch_ = 1;
            }
        }
    }

    [[nodiscard]] bool Contains(DAddr page) const noexcept {
        const Entry& entry = entries_[Slot(page)];
        return entry.epoch == epoch_ && entry.page == page;
    }

    void Insert(DAddr page) noexcept {
        entries_[Slot(page)] = Entry{page, epoch_};
    }

    [[nodiscard]] u32 Epoch() const noexcept {
        return epoch_;
    }

private:
    struct Entry {
        DAddr page{};
        u32 epoch{};
    };

    [[nodiscard]] static constexpr size_t Slot(DAddr page) noexcept {
        return static_cast<size_t>((page ^ (page >> 7)) & (TableSize - 1));
    }

    std::array<Entry, TableSize> entries_{};
    CleanInvalGenerations generations_{};
    u32 epoch_{1};
};

}
