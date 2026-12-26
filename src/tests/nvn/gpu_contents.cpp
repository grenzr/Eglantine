// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/nvn/gpu_contents.h"
#include "video_core/nvn/recorder.h"
#include "video_core/nvn/recorder_impl.h"

using namespace VideoCommon::Nvn;

TEST_CASE("nvn gpu contents: only changed pages are stored and they round trip", "[nvn]") {
    const size_t size = GPU_CONTENT_PAGE * 6 + 100;
    std::vector<u8> guest(size, 7);
    std::vector<u8> gpu = guest;
    REQUIRE(EncodeChangedPages(gpu, guest).empty());
    gpu[GPU_CONTENT_PAGE + 5] = 1;
    gpu[GPU_CONTENT_PAGE * 2] = 2;
    gpu[GPU_CONTENT_PAGE * 4 + 9] = 3;
    gpu[size - 1] = 4;
    const std::vector<u8> payload = EncodeChangedPages(gpu, guest);
    std::vector<GpuContentRun> runs;
    REQUIRE(DecodeChangedPages(payload, size, runs));
    REQUIRE(runs.size() == 3);
    CHECK(runs[0].offset == GPU_CONTENT_PAGE);
    CHECK(runs[0].bytes.size() == GPU_CONTENT_PAGE * 2);
    CHECK(runs[2].offset == GPU_CONTENT_PAGE * 6);
    CHECK(runs[2].bytes.size() == 100);
    std::vector<u8> restored = guest;
    for (const GpuContentRun& run : runs) {
        std::copy(run.bytes.begin(), run.bytes.end(),
                  restored.begin() + static_cast<std::ptrdiff_t>(run.offset));
    }
    CHECK(restored == gpu);
}

TEST_CASE("nvn gpu contents: unreadable guest memory stores everything", "[nvn]") {
    const std::vector<u8> gpu(GPU_CONTENT_PAGE + 1, 0);
    std::vector<GpuContentRun> runs;
    const std::vector<u8> payload = EncodeChangedPages(gpu, {});
    REQUIRE(DecodeChangedPages(payload, gpu.size(), runs));
    REQUIRE(runs.size() == 1);
    CHECK(runs[0].bytes.size() == gpu.size());
}

TEST_CASE("nvn gpu contents: malformed payloads are rejected", "[nvn]") {
    const std::vector<u8> gpu(GPU_CONTENT_PAGE * 2, 1);
    const std::vector<u8> payload = EncodeChangedPages(gpu, {});
    std::vector<GpuContentRun> runs;
    CHECK_FALSE(DecodeChangedPages({}, gpu.size(), runs));
    CHECK_FALSE(DecodeChangedPages(std::span{payload}.first(payload.size() - 1), gpu.size(), runs));
    CHECK_FALSE(DecodeChangedPages(payload, GPU_CONTENT_PAGE, runs));
    std::vector<u8> many = payload;
    many[7] = 0xFF;
    CHECK_FALSE(DecodeChangedPages(many, gpu.size(), runs));
    std::vector<u8> outside = payload;
    outside[8] = 0x40;
    CHECK_FALSE(DecodeChangedPages(outside, gpu.size(), runs));
}

TEST_CASE("nvn gpu contents: texture blocks outside the known classes are rejected", "[nvn]") {
    const u64 serial = MakeSerial(ObjectKind::Texture, 1, 0);
    RecorderSaveState saved;
    saved.objects.push_back({serial, 1, 0});
    const std::vector<u8> bytes(16, 1);
    GpuContentHeader header{.kind = GpuContentKind::TextureImage, .serial = serial};
    header.standin_class = GPU_CONTENT_STANDIN_CLASSES - 1;
    CHECK(CheckGpuContent(saved, header, bytes).empty());
    header.standin_class = GPU_CONTENT_STANDIN_CLASSES;
    CHECK_FALSE(CheckGpuContent(saved, header, bytes).empty());
    header.standin_class = 0;
    header.gpu_written = 2;
    CHECK_FALSE(CheckGpuContent(saved, header, bytes).empty());
}
