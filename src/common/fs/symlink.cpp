// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "symlink.h"

#ifdef _WIN32
#include <cstddef>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <windows.h>
#include <winioctl.h>
#endif

#include <boost/filesystem.hpp>

namespace fs = std::filesystem;

namespace Common::FS {

#ifdef _WIN32
namespace {

struct MountPointReparseHeader {
    DWORD tag;
    WORD data_length;
    WORD reserved;
    WORD substitute_name_offset;
    WORD substitute_name_length;
    WORD print_name_offset;
    WORD print_name_length;
};
static_assert(sizeof(MountPointReparseHeader) == 16);

std::optional<std::wstring> LocalVolumePath(const fs::path& path) {
    constexpr std::wstring_view verbatim_prefix = L"\\\\?\\";
    const auto starts_with_drive = [](std::wstring_view name) {
        return name.size() >= 3 && name[1] == L':' && name[2] == L'\\';
    };
    std::wstring name = path.wstring();
    if (name.starts_with(verbatim_prefix)) {
        name.erase(0, verbatim_prefix.size());
        if (!starts_with_drive(name)) {
            return std::nullopt;
        }
    }
    std::error_code ec;
    std::wstring absolute = fs::absolute(name, ec).lexically_normal().make_preferred().wstring();
    if (ec || !starts_with_drive(absolute)) {
        return std::nullopt;
    }
    return absolute;
}

std::vector<std::byte> MakeMountPointReparseData(std::wstring_view target) {
    const std::wstring substitute_name = std::wstring{L"\\??\\"}.append(target);
    const size_t substitute_bytes = substitute_name.size() * sizeof(wchar_t);
    const size_t print_bytes = target.size() * sizeof(wchar_t);
    const size_t print_offset = substitute_bytes + sizeof(wchar_t);
    const size_t names_bytes = print_offset + print_bytes + sizeof(wchar_t);
    const size_t total_bytes = sizeof(MountPointReparseHeader) + names_bytes;
    if (total_bytes > MAXIMUM_REPARSE_DATA_BUFFER_SIZE) {
        return {};
    }

    const MountPointReparseHeader header{
        .tag = IO_REPARSE_TAG_MOUNT_POINT,
        .data_length = static_cast<WORD>(total_bytes - offsetof(MountPointReparseHeader,
                                                                substitute_name_offset)),
        .reserved = 0,
        .substitute_name_offset = 0,
        .substitute_name_length = static_cast<WORD>(substitute_bytes),
        .print_name_offset = static_cast<WORD>(print_offset),
        .print_name_length = static_cast<WORD>(print_bytes),
    };
    std::vector<std::byte> data(total_bytes);
    std::byte* const names = data.data() + sizeof(header);
    std::memcpy(data.data(), &header, sizeof(header));
    std::memcpy(names, substitute_name.data(), substitute_bytes);
    std::memcpy(names + print_offset, target.data(), print_bytes);
    return data;
}

bool SetReparseData(const fs::path& directory, std::vector<std::byte>& data) {
    const HANDLE handle =
        CreateFileW(directory.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                    FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD returned = 0;
    const BOOL set = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, data.data(),
                                     static_cast<DWORD>(data.size()), nullptr, 0, &returned,
                                     nullptr);
    CloseHandle(handle);
    return set != FALSE;
}

}

bool CreateJunction(const fs::path& target, const fs::path& link) {
    const std::optional<std::wstring> local_target = LocalVolumePath(target);
    if (!local_target) {
        return false;
    }
    std::vector<std::byte> data = MakeMountPointReparseData(*local_target);
    if (data.empty() || !CreateDirectoryW(link.c_str(), nullptr)) {
        return false;
    }
    if (!SetReparseData(link, data)) {
        RemoveDirectoryW(link.c_str());
        return false;
    }
    return true;
}
#endif

bool CreateSymlink(fs::path from, fs::path to)
{
    from.make_preferred();
    to.make_preferred();

    std::error_code ec;
    fs::create_directory_symlink(from, to, ec);
#ifdef _WIN32
    if (ec) {
        return CreateJunction(from, to);
    }
#endif

    return !ec;
}

bool IsSymlink(const fs::path &path)
{
    return boost::filesystem::is_symlink(boost::filesystem::path{path});
}

}
