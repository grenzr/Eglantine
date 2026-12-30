// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "common/settings.h"

TEST_CASE("Saved renderer backend numbers load as Vulkan unless they say Null",
          "[common][settings][renderer-backend]") {
    using Settings::RendererBackend;
    Settings::Linkage linkage;
    Settings::SwitchableSetting<RendererBackend, true> backend{
        linkage, RendererBackend::Vulkan, "backend", Settings::Category::Renderer};

    backend.LoadString("2");
    CHECK(backend.GetValue() == RendererBackend::Null);
    CHECK(backend.ToString() == "2");

    for (const char* old_opengl : {"0", "3", "4", "", "not a backend"}) {
        INFO(old_opengl);
        backend.LoadString("2");
        backend.LoadString(old_opengl);
        CHECK(backend.GetValue() == RendererBackend::Vulkan);
        CHECK(backend.ToString() == "1");
    }
}
