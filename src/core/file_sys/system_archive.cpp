// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "core/file_sys/system_archive.h"

#include <cstdlib>
#include <cstring>
#include <fmt/ranges.h>
#include <span>
#include <vector>

#include "common/logging.h"
#include "common/swap.h"
#include "common/switches.h"
#include "core/file_sys/romfs.h"
#include "core/file_sys/vfs/vfs_static.h"
#include "core/file_sys/vfs/vfs_vector.h"
#include "core/hle/api_version.h"
#include "core/hle/service/ns.h"
#include "nx_tzdb.h"

namespace FileSys::SystemArchive {

namespace MiiModelData {

constexpr std::array<u8, 0x10> NFTR_STANDARD{'N',  'F',  'T',  'R',  0x01, 0x00, 0x00, 0x00,
                                             0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
constexpr std::array<u8, 0x10> NFSR_STANDARD{'N',  'F',  'S',  'R',  0x01, 0x00, 0x00, 0x00,
                                             0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

constexpr auto TEXTURE_LOW_LINEAR = NFTR_STANDARD;
constexpr auto TEXTURE_LOW_SRGB = NFTR_STANDARD;
constexpr auto TEXTURE_MID_LINEAR = NFTR_STANDARD;
constexpr auto TEXTURE_MID_SRGB = NFTR_STANDARD;
constexpr auto SHAPE_HIGH = NFSR_STANDARD;
constexpr auto SHAPE_MID = NFSR_STANDARD;

}

VirtualDir MiiModel() {
    auto out = std::make_shared<VectorVfsDirectory>(std::vector<VirtualFile>{},
                                                    std::vector<VirtualDir>{}, "data");

    out->AddFile(MakeArrayFile(MiiModelData::TEXTURE_LOW_LINEAR, "NXTextureLowLinear.dat"));
    out->AddFile(MakeArrayFile(MiiModelData::TEXTURE_LOW_SRGB, "NXTextureLowSRGB.dat"));
    out->AddFile(MakeArrayFile(MiiModelData::TEXTURE_MID_LINEAR, "NXTextureMidLinear.dat"));
    out->AddFile(MakeArrayFile(MiiModelData::TEXTURE_MID_SRGB, "NXTextureMidSRGB.dat"));
    out->AddFile(MakeArrayFile(MiiModelData::SHAPE_HIGH, "ShapeHigh.dat"));
    out->AddFile(MakeArrayFile(MiiModelData::SHAPE_MID, "ShapeMid.dat"));

    return out;
}

}

namespace FileSys::SystemArchive {

namespace NgWord1Data {

constexpr std::size_t NUMBER_WORD_TXT_FILES = 0x10;

constexpr std::array<u8, 4> VERSION_DAT{0x0, 0x0, 0x0, 0x20};

constexpr std::array<u8, 30> WORD_TXT{
    0xFE, 0xFF, 0x00, 0x5E, 0x00, 0x76, 0x00, 0x65, 0x00, 0x72, 0x00, 0x79, 0x00, 0x62, 0x00,
    0x61, 0x00, 0x64, 0x00, 0x77, 0x00, 0x6F, 0x00, 0x72, 0x00, 0x64, 0x00, 0x24, 0x00, 0x0A,
};

}

VirtualDir NgWord1() {
    std::vector<VirtualFile> files;
    files.reserve(NgWord1Data::NUMBER_WORD_TXT_FILES);

    for (std::size_t i = 0; i < files.size(); ++i) {
        files.push_back(MakeArrayFile(NgWord1Data::WORD_TXT, fmt::format("{}.txt", i)));
    }

    files.push_back(MakeArrayFile(NgWord1Data::WORD_TXT, "common.txt"));
    files.push_back(MakeArrayFile(NgWord1Data::VERSION_DAT, "version.dat"));

    return std::make_shared<VectorVfsDirectory>(std::move(files), std::vector<VirtualDir>{},
                                                "data");
}

namespace NgWord2Data {

constexpr std::size_t NUMBER_AC_NX_FILES = 0x10;

constexpr std::array<u8, 4> VERSION_DAT{0x0, 0x0, 0x0, 0x1A};

constexpr std::array<u8, 0x2C> AC_NX_DATA{
    0x1F, 0x8B, 0x08, 0x08, 0xD5, 0x2C, 0x09, 0x5C, 0x04, 0x00, 0x61, 0x63, 0x72, 0x61, 0x77,
    0x00, 0xED, 0xC1, 0x01, 0x0D, 0x00, 0x00, 0x00, 0xC2, 0x20, 0xFB, 0xA7, 0xB6, 0xC7, 0x07,
    0x0C, 0x00, 0x00, 0x00, 0xC8, 0x3B, 0x11, 0x00, 0x1C, 0xC7, 0x00, 0x10, 0x00, 0x00,
};

}

VirtualDir NgWord2() {
    std::vector<VirtualFile> files;
    files.reserve(NgWord2Data::NUMBER_AC_NX_FILES * 3);

    for (std::size_t i = 0; i < NgWord2Data::NUMBER_AC_NX_FILES; ++i) {
        files.push_back(MakeArrayFile(NgWord2Data::AC_NX_DATA, fmt::format("ac_{}_b1_nx", i)));
        files.push_back(MakeArrayFile(NgWord2Data::AC_NX_DATA, fmt::format("ac_{}_b2_nx", i)));
        files.push_back(MakeArrayFile(NgWord2Data::AC_NX_DATA, fmt::format("ac_{}_not_b_nx", i)));
    }

    files.push_back(MakeArrayFile(NgWord2Data::AC_NX_DATA, "ac_common_b1_nx"));
    files.push_back(MakeArrayFile(NgWord2Data::AC_NX_DATA, "ac_common_b2_nx"));
    files.push_back(MakeArrayFile(NgWord2Data::AC_NX_DATA, "ac_common_not_b_nx"));
    files.push_back(MakeArrayFile(NgWord2Data::VERSION_DAT, "version.dat"));

    return std::make_shared<VectorVfsDirectory>(std::move(files), std::vector<VirtualDir>{},
                                                "data");
}

}

namespace FileSys::SystemArchive {

namespace {

using Service::NS::SharedFontType;

std::span<const u8> Font(SharedFontType type) {
    const auto index = static_cast<std::size_t>(type);
    return {xspe_pl_font[index], xspe_pl_font_size[index]};
}

VirtualFile PackBFTTF(std::span<const u8> data, const std::string& name) {
    std::vector<u32> vec((data.size() + sizeof(u32) - 1) / sizeof(u32));
    std::memcpy(vec.data(), data.data(), data.size());

    std::vector<u8> bfttf(vec.size() * sizeof(u32) + sizeof(u64));

    size_t offset = 0;
    Service::NS::EncryptSharedFont(vec, bfttf, offset);
    return std::make_shared<VectorVfsFile>(std::move(bfttf), name);
}

std::vector<u8> WithButtons(SharedFontType type) {
    auto merged = Service::NS::MergeGlyphs(
        Font(type), Font(SharedFontType::NintendoExtended), Service::NS::BUTTON_GLYPHS);
    if (merged.empty()) {
        merged.assign(Font(type).begin(), Font(type).end());
    }
    return merged;
}

VirtualFile PackTextFont(SharedFontType type, const std::string& name) {
    return PackBFTTF(WithButtons(type), name);
}

VirtualFile PackStandardFont(const std::string& name) {
    const auto font = WithButtons(SharedFontType::JapanUSEuropeStandard);
    const auto merged = Service::NS::MergeFallbackGlyphs(
        font, {eglantine_fallback_font, eglantine_fallback_font_size});
    return PackBFTTF(merged.empty() ? font : merged, name);
}

}

VirtualDir FontNintendoExtension() {
    return std::make_shared<VectorVfsDirectory>(
        std::vector<VirtualFile>{
            PackBFTTF(Font(SharedFontType::NintendoExtended), "nintendo_ext_003.bfttf"),
            PackBFTTF(Font(SharedFontType::NintendoExtended), "nintendo_ext2_003.bfttf"),
        },
        std::vector<VirtualDir>{});
}

VirtualDir FontStandard() {
    return std::make_shared<VectorVfsDirectory>(
        std::vector<VirtualFile>{
            PackStandardFont("nintendo_udsg-r_std_003.bfttf"),
        },
        std::vector<VirtualDir>{});
}

VirtualDir FontKorean() {
    return std::make_shared<VectorVfsDirectory>(
        std::vector<VirtualFile>{
            PackTextFont(SharedFontType::KoreanHangul, "nintendo_udsg-r_ko_003.bfttf"),
        },
        std::vector<VirtualDir>{});
}

VirtualDir FontChineseTraditional() {
    return std::make_shared<VectorVfsDirectory>(
        std::vector<VirtualFile>{
            PackTextFont(SharedFontType::ChineseTraditional,
                         "nintendo_udjxh-db_zh-tw_003.bfttf"),
        },
        std::vector<VirtualDir>{});
}

VirtualDir FontChineseSimple() {
    return std::make_shared<VectorVfsDirectory>(
        std::vector<VirtualFile>{
            PackTextFont(SharedFontType::ChineseSimplified,
                         "nintendo_udsg-r_org_zh-cn_003.bfttf"),
            PackTextFont(SharedFontType::ExtendedChineseSimplified,
                         "nintendo_udsg-r_ext_zh-cn_003.bfttf"),
        },
        std::vector<VirtualDir>{});
}

}

namespace FileSys::SystemArchive {

struct SystemArchiveDescriptor {
    const char* name;
    VirtualDir (*supplier)();
};

constexpr inline SystemArchiveDescriptor GetSystemArchive(u64 title_id) {
    switch (title_id) {
    case 0x0100000000000800: return {"CertStore", nullptr};
    case 0x0100000000000801: return {"ErrorMessage", nullptr};
    case 0x0100000000000802: return {"MiiModel", &MiiModel};
    case 0x0100000000000803: return {"BrowserDll", nullptr};
    case 0x0100000000000804: return {"Help", nullptr};
    case 0x0100000000000805: return {"SharedFont", nullptr};
    case 0x0100000000000806: return {"NgWord", &NgWord1};
    case 0x0100000000000807: return {"SsidList", nullptr};
    case 0x0100000000000808: return {"Dictionary", nullptr};
    case 0x0100000000000809: return {"SystemVersion", &SystemVersion};
    case 0x010000000000080A: return {"AvatarImage", nullptr};
    case 0x010000000000080B: return {"LocalNews", nullptr};
    case 0x010000000000080C: return {"Eula", nullptr};
    case 0x010000000000080D: return {"UrlBlackList", nullptr};
    case 0x010000000000080E: return {"TimeZoneBinary", &TimeZoneBinary};
    case 0x010000000000080F: return {"CertStoreCruiser", nullptr};
    case 0x0100000000000810: return {"FontNintendoExtension", &FontNintendoExtension};
    case 0x0100000000000811: return {"FontStandard", &FontStandard};
    case 0x0100000000000812: return {"FontKorean", &FontKorean};
    case 0x0100000000000813: return {"FontChineseTraditional", &FontChineseTraditional};
    case 0x0100000000000814: return {"FontChineseSimple", &FontChineseSimple};
    case 0x0100000000000815: return {"FontBfcpx", nullptr};
    case 0x0100000000000816: return {"SystemUpdate", nullptr};
    case 0x0100000000000817: return {"0100000000000817", nullptr};
    case 0x0100000000000818: return {"FirmwareDebugSettings", nullptr};
    case 0x0100000000000819: return {"BootImagePackage", nullptr};
    case 0x010000000000081A: return {"BootImagePackageSafe", nullptr};
    case 0x010000000000081B: return {"BootImagePackageExFat", nullptr};
    case 0x010000000000081C: return {"BootImagePackageExFatSafe", nullptr};
    case 0x010000000000081D: return {"FatalMessage", nullptr};
    case 0x010000000000081E: return {"ControllerIcon", nullptr};
    case 0x010000000000081F: return {"PlatformConfigIcosa", nullptr};
    case 0x0100000000000820: return {"PlatformConfigCopper", nullptr};
    case 0x0100000000000821: return {"PlatformConfigHoag", nullptr};
    case 0x0100000000000822: return {"ControllerFirmware", nullptr};
    case 0x0100000000000823: return {"NgWord2", &NgWord2};
    case 0x0100000000000824: return {"PlatformConfigIcosaMariko", nullptr};
    case 0x0100000000000825: return {"ApplicationBlackList", nullptr};
    case 0x0100000000000826: return {"RebootlessSystemUpdateVersion", nullptr};
    case 0x0100000000000827: return {"ContentActionTable", nullptr};
    case 0x0100000000000828: return {"FunctionBlackList", nullptr};
    case 0x0100000000000829: return {"PlatformConfigCalcio", nullptr};
    case 0x0100000000000830: return {"NgWordT", nullptr};
    case 0x0100000000000831: return {"PlatformConfigAula", nullptr};
    case 0x0100000000000832: return {"CradleFirmware", nullptr};
    case 0x0100000000000835: return {"ErrorMessageUtf8", nullptr};
    case 0x0100000000000859: return {"ClientCertData", nullptr};
    case 0x010000000000085C: return {"GameCardConfigurationData", nullptr};
    default: return {nullptr, nullptr};
    }
}

VirtualFile SynthesizeSystemArchive(const u64 title_id) {
    auto const desc = GetSystemArchive(title_id);
    if (desc.name == nullptr) {
        static const bool empty_nx2 = [] {
            const char* setting = Common::Switch::Get("EDEN_NX2_EMPTY_SYSTEM_DATA");
            return setting == nullptr || setting[0] != '0';
        }();
        if (empty_nx2 && title_id >= 0x0400000000000800 && title_id < 0x0400000000001000) {
            LOG_WARNING(Service_FS, "Empty archive for Switch 2 system data {:#016x}", title_id);
            return CreateRomFS(std::make_shared<VectorVfsDirectory>());
        }
        LOG_WARNING(Service_FS, "No system archive {:#016x} to synthesize", title_id);
        return nullptr;
    }
    LOG_INFO(Service_FS, "Synthesizing system archive '{}' ({:#016x}).", desc.name, title_id);
    if (desc.supplier != nullptr) {
        if (auto const dir = desc.supplier(); dir != nullptr) {
            if (auto const romfs = CreateRomFS(dir); romfs != nullptr) {
                LOG_INFO(Service_FS, "    - System archive generation successful!");
                return romfs;
            }
        }
    }
    return nullptr;
}
}

namespace FileSys::SystemArchive {

VirtualDir SystemVersion() {
    LOG_WARNING(Common_Filesystem, "called, using hardcoded firmware version: {}, {}", HLE::ApiVersion::VERSION_HASH, HLE::ApiVersion::DISPLAY_TITLE);

    struct VersionFileHeader {
        u8 version_major = HLE::ApiVersion::HOS_VERSION_MAJOR;
        u8 version_minor = HLE::ApiVersion::HOS_VERSION_MINOR;
        u8 version_micro = HLE::ApiVersion::HOS_VERSION_MICRO;
        std::array<u8, 1> padding_1{};
        u8 sdk_revision_major = HLE::ApiVersion::SDK_REVISION_MAJOR;
        u8 sdk_revision_minor = HLE::ApiVersion::SDK_REVISION_MINOR;
        std::array<u8, 2> padding_2{};
        std::array<u8, 0x20> platform_string{};
        std::array<u8, 0x40> version_hash{};
        std::array<u8, 0x18> display_version{};
        std::array<u8, 0x80> display_title{};
    };
    static_assert(sizeof(VersionFileHeader) == 0x100);
    VersionFileHeader version_file_header = {};
    std::memcpy(&version_file_header.platform_string, HLE::ApiVersion::PLATFORM_STRING, sizeof(HLE::ApiVersion::PLATFORM_STRING));
    std::memcpy(&version_file_header.version_hash, HLE::ApiVersion::VERSION_HASH, sizeof(HLE::ApiVersion::VERSION_HASH));
    std::memcpy(&version_file_header.display_version, HLE::ApiVersion::DISPLAY_VERSION, sizeof(HLE::ApiVersion::DISPLAY_VERSION));
    std::memcpy(&version_file_header.display_title, HLE::ApiVersion::DISPLAY_TITLE, sizeof(HLE::ApiVersion::DISPLAY_TITLE));

    std::vector<u8> file_data(sizeof(VersionFileHeader));
    std::memcpy(file_data.data(), &version_file_header, sizeof(version_file_header));
    VirtualFile file = std::make_shared<VectorVfsFile>(file_data, "file");

    if (HLE::ApiVersion::VERSION_DIGEST[0] == '\0') {
        return std::make_shared<VectorVfsDirectory>(std::vector<VirtualFile>{file}, std::vector<VirtualDir>{}, "data");
    } else {
        std::vector<u8> digest_data(sizeof(HLE::ApiVersion::VERSION_DIGEST));
        std::memcpy(digest_data.data(), HLE::ApiVersion::VERSION_DIGEST, sizeof(HLE::ApiVersion::VERSION_DIGEST));
        VirtualFile digest_file = std::make_shared<VectorVfsFile>(digest_data, "digest");
        return std::make_shared<VectorVfsDirectory>(std::vector<VirtualFile>{file, digest_file}, std::vector<VirtualDir>{}, "data");
    }
}

}

namespace FileSys::SystemArchive {

VirtualDir TimeZoneBinary() {
    std::vector<VirtualDir> america_sub_dirs;
    america_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_america_argentina(), std::vector<VirtualDir>{}, "Argentina"));
    america_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_america_indiana(), std::vector<VirtualDir>{}, "Indiana"));
    america_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_america_kentucky(), std::vector<VirtualDir>{}, "Kentucky"));
    america_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_america_north_dakota(), std::vector<VirtualDir>{}, "North_Dakota"));
    std::vector<VirtualDir> zoneinfo_sub_dirs;
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_africa(), std::vector<VirtualDir>{}, "Africa"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_america(), std::move(america_sub_dirs), "America"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_antarctica(), std::vector<VirtualDir>{}, "Antarctica"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_arctic(), std::vector<VirtualDir>{}, "Arctic"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_asia(), std::vector<VirtualDir>{}, "Asia"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_atlantic(), std::vector<VirtualDir>{}, "Atlantic"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_australia(), std::vector<VirtualDir>{}, "Australia"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_brazil(), std::vector<VirtualDir>{}, "Brazil"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_canada(), std::vector<VirtualDir>{}, "Canada"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_chile(), std::vector<VirtualDir>{}, "Chile"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_etc(), std::vector<VirtualDir>{}, "Etc"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_europe(), std::vector<VirtualDir>{}, "Europe"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_indian(), std::vector<VirtualDir>{}, "Indian"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_mexico(), std::vector<VirtualDir>{}, "Mexico"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_pacific(), std::vector<VirtualDir>{}, "Pacific"));
    zoneinfo_sub_dirs.push_back(std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_us(), std::vector<VirtualDir>{}, "US"));
    std::vector<VirtualDir> zoneinfo_dir{std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_zoneinfo(), std::move(zoneinfo_sub_dirs), "zoneinfo")};
    return std::make_shared<VectorVfsDirectory>(NxTzdb::CollectFiles_base(), std::move(zoneinfo_dir), "data");
}

}
