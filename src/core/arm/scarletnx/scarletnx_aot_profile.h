// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "common/common_types.h"

namespace Core {

class ScarletNxAotProfile {
public:
    explicit ScarletNxAotProfile(const std::filesystem::path& path) {
        std::ifstream input{path};
        std::string line;
        for (std::size_t count = 0; count < MaxEntries && std::getline(input, line); ++count) {
            std::istringstream record{line};
            u64 hash{};
            u32 offset{};
            if (record >> std::hex >> hash >> offset && offset < MaxOffset && offset % 4 == 0) {
                m_count += m_entries[hash].insert(offset).second;
            }
        }
        m_output.open(path, std::ios::out | std::ios::app);
        if (m_output) {
            m_output << '\n';
        }
    }

    std::vector<u64> Hints(u64 hash, u64 address, std::size_t size) const {
        std::vector<u64> hints;
        if (const auto found = m_entries.find(hash); found != m_entries.end()) {
            hints.reserve(found->second.size());
            for (const auto offset : found->second) {
                if (offset < size) {
                    hints.push_back(address + offset);
                }
            }
        }
        return hints;
    }

    template <typename IsKnown>
    std::vector<u64> Batch(u64 hash, u64 address, std::size_t size, u64 pc,
                           std::size_t limit, IsKnown is_known) const {
        if (limit == 0) {
            return {};
        }
        std::vector<u64> result{pc};
        auto candidates = Hints(hash, address, size);
        std::sort(candidates.begin(), candidates.end());
        for (const auto candidate : candidates) {
            if (result.size() >= limit) {
                break;
            }
            if (candidate != pc && !is_known(candidate)) {
                result.push_back(candidate);
            }
        }
        return result;
    }

    void Record(u64 hash, u32 offset) {
        if (offset >= MaxOffset || offset % 4 != 0 || m_count >= MaxEntries ||
            !m_entries[hash].insert(offset).second) {
            return;
        }
        ++m_count;
        if (m_output) {
            m_output << std::hex << hash << ' ' << offset << '\n';
        }
    }

private:
    static constexpr u32 MaxOffset = 4096;
    static constexpr std::size_t MaxEntries = 2'000'000;
    std::unordered_map<u64, std::unordered_set<u32>> m_entries;
    std::ofstream m_output;
    std::size_t m_count{};
};

}
