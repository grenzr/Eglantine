// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "core/file_sys/system_archive.h"
#include "core/hle/service/ns.h"

namespace {

using Service::NS::BUTTON_GLYPHS;
using Service::NS::SharedFontType;

std::span<const std::uint8_t> Font(SharedFontType type) {
    const auto index = static_cast<std::size_t>(type);
    return {xspe_pl_font[index], xspe_pl_font_size[index]};
}

std::uint16_t Be16(std::span<const std::uint8_t> data, std::size_t offset) {
    return static_cast<std::uint16_t>((data[offset] << 8) | data[offset + 1]);
}

std::uint32_t Be32(std::span<const std::uint8_t> data, std::size_t offset) {
    return (std::uint32_t{Be16(data, offset)} << 16) | Be16(data, offset + 2);
}

std::map<std::string, std::span<const std::uint8_t>> Tables(std::span<const std::uint8_t> font) {
    std::map<std::string, std::span<const std::uint8_t>> tables;
    const std::size_t count = Be16(font, 4);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t entry = 12 + i * 16;
        const std::string tag(reinterpret_cast<const char*>(font.data() + entry), 4);
        tables[tag] = font.subspan(Be32(font, entry + 8), Be32(font, entry + 12));
    }
    return tables;
}

std::uint16_t NumGlyphs(std::span<const std::uint8_t> font) {
    return Be16(Tables(font).at("maxp"), 4);
}

}

TEST_CASE("MergeGlyphs adds the missing glyphs", "[core][font]") {
    const auto FONT_KOREAN = Font(SharedFontType::KoreanHangul);
    const auto FONT_EXTENDED = Font(SharedFontType::NintendoExtended);
    const auto merged = Service::NS::MergeGlyphs(FONT_KOREAN, FONT_EXTENDED, BUTTON_GLYPHS);
    REQUIRE_FALSE(merged.empty());

    REQUIRE(Be32(merged, 0) == 0x00010000);
    std::uint32_t sum = 0;
    for (std::size_t i = 0; i + 4 <= merged.size(); i += 4) {
        sum += Be32(merged, i);
    }
    CHECK(sum == 0xb1b0afba);

    CHECK(NumGlyphs(merged) == NumGlyphs(FONT_KOREAN) + BUTTON_GLYPHS.size());
    CHECK(Be16(Tables(merged).at("head"), 50) == 1);

    CHECK(Service::NS::MergeGlyphs(merged, FONT_EXTENDED, BUTTON_GLYPHS).empty());
}

TEST_CASE("MergeGlyphs keeps every original glyph", "[core][font]") {
    const auto FONT_KOREAN = Font(SharedFontType::KoreanHangul);
    const auto FONT_EXTENDED = Font(SharedFontType::NintendoExtended);
    const auto merged = Service::NS::MergeGlyphs(FONT_KOREAN, FONT_EXTENDED, BUTTON_GLYPHS);
    REQUIRE_FALSE(merged.empty());
    const auto original = Tables(FONT_KOREAN);
    const auto result = Tables(merged);

    const bool long_loca = Be16(original.at("head"), 50) != 0;
    const auto offset = [&](std::span<const std::uint8_t> loca, bool is_long, std::size_t glyph) {
        return is_long ? Be32(loca, glyph * 4) : std::size_t{Be16(loca, glyph * 2)} * 2;
    };
    const std::size_t glyphs = NumGlyphs(FONT_KOREAN);
    const auto old_glyf = original.at("glyf");
    const auto new_glyf = result.at("glyf");
    for (std::size_t glyph = 0; glyph < glyphs; ++glyph) {
        const auto old_begin = offset(original.at("loca"), long_loca, glyph);
        const auto old_end = offset(original.at("loca"), long_loca, glyph + 1);
        const auto new_begin = offset(result.at("loca"), true, glyph);
        const auto new_end = offset(result.at("loca"), true, glyph + 1);
        const std::size_t padding = glyph + 1 == glyphs ? old_glyf.size() % 2 : 0;
        REQUIRE(new_end - new_begin == old_end - old_begin + padding);
        REQUIRE(std::equal(old_glyf.begin() + old_begin, old_glyf.begin() + old_end,
                           new_glyf.begin() + new_begin));
    }
}

TEST_CASE("MergeFallbackGlyphs fills only what the base lacks", "[core][font]") {
    const auto standard = Font(SharedFontType::JapanUSEuropeStandard);
    const std::span<const std::uint8_t> fallback{eglantine_fallback_font,
                                                 eglantine_fallback_font_size};
    const auto merged = Service::NS::MergeFallbackGlyphs(standard, fallback);
    REQUIRE_FALSE(merged.empty());

    CHECK(NumGlyphs(merged) > NumGlyphs(standard));
    CHECK(Be16(Tables(merged).at("maxp"), 30) >= 1);
    CHECK(Service::NS::MergeFallbackGlyphs(merged, fallback).empty());

    const auto old_glyf = Tables(standard).at("glyf");
    const auto new_glyf = Tables(merged).at("glyf");
    REQUIRE(new_glyf.size() > old_glyf.size());
    CHECK(std::equal(old_glyf.begin(), old_glyf.end(), new_glyf.begin()));
}

TEST_CASE("MergeGlyphs refuses what it cannot merge", "[core][font]") {
    const auto FONT_KOREAN = Font(SharedFontType::KoreanHangul);
    const auto FONT_EXTENDED = Font(SharedFontType::NintendoExtended);
    CHECK(Service::NS::MergeGlyphs(FONT_EXTENDED, FONT_EXTENDED, BUTTON_GLYPHS).empty());

    std::vector<std::uint8_t> rescaled(FONT_EXTENDED.begin(), FONT_EXTENDED.end());
    const auto head = Tables(FONT_EXTENDED).at("head").data() - FONT_EXTENDED.data();
    rescaled[head + 18] = 0x08;
    rescaled[head + 19] = 0x00;
    CHECK(Service::NS::MergeGlyphs(FONT_KOREAN, rescaled, BUTTON_GLYPHS).empty());

    CHECK(Service::NS::MergeGlyphs(FONT_KOREAN, FONT_EXTENDED, {}).empty());
    constexpr std::array<std::uint32_t, 1> missing{0xE0FF};
    CHECK(Service::NS::MergeGlyphs(FONT_KOREAN, FONT_EXTENDED, missing).empty());
    const std::vector<std::uint8_t> garbage(64, 0x5a);
    CHECK(Service::NS::MergeGlyphs(garbage, FONT_EXTENDED, BUTTON_GLYPHS).empty());
    CHECK(Service::NS::MergeGlyphs(FONT_KOREAN, garbage, BUTTON_GLYPHS).empty());
    CHECK(Service::NS::MergeGlyphs({}, {}, BUTTON_GLYPHS).empty());
}
