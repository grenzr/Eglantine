// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <stdexcept>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "shader_recompiler/object_pool.h"

namespace {
struct Counted {
    explicit Counted(std::vector<int>& destroyed_, int id_, bool fail = false)
        : destroyed{destroyed_}, id{id_} {
        if (fail) {
            throw std::runtime_error{"constructor failed"};
        }
    }
    ~Counted() {
        destroyed.push_back(id);
    }

    std::vector<int>& destroyed;
    int id;
};
}

TEST_CASE("ObjectPool: a throwing constructor leaves no object behind", "[video_core]") {
    std::vector<int> destroyed;
    {
        Shader::ObjectPool<Counted> pool{2};
        REQUIRE(pool.Create(destroyed, 1)->id == 1);
        REQUIRE_THROWS_AS(pool.Create(destroyed, 2, true), std::runtime_error);
        REQUIRE(pool.Create(destroyed, 3)->id == 3);
        REQUIRE(destroyed.empty());
    }
    REQUIRE(destroyed == std::vector<int>{1, 3});
}

TEST_CASE("ObjectPool: objects keep their address and are destroyed once", "[video_core]") {
    std::vector<int> destroyed;
    Shader::ObjectPool<Counted> pool{2};
    std::vector<Counted*> objects;
    for (int i = 0; i < 7; ++i) {
        objects.push_back(pool.Create(destroyed, i));
    }
    for (int i = 0; i < 7; ++i) {
        REQUIRE(objects[static_cast<size_t>(i)]->id == i);
    }
    pool.ReleaseContents();
    REQUIRE(destroyed.size() == 7);
    REQUIRE(pool.Create(destroyed, 8)->id == 8);
    pool.ReleaseContents();
    REQUIRE(destroyed.size() == 8);
}
