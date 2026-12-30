// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/file_sys/partition_filesystem.h"
#include "core/file_sys/vfs/vfs_offset.h"
#include "core/file_sys/xspe_pfs.h"
#include "core/loader/loader.h"

namespace FileSys {
namespace {
constexpr u32 PfsHeaderBytes = 0x10;
constexpr u8 HfsEntryBytes = 0x40;
}

PartitionFilesystem::PartitionFilesystem(VirtualFile file) {
    std::array<u8, PfsHeaderBytes> header{};
    if (file->GetSize() < header.size() || header.size() != file->ReadObject(&header)) {
        status = Loader::ResultStatus::ErrorBadPFSHeader;
        return;
    }

    xspe_pfs_bind(header.data(), header.size());
    const u32 table_bytes = xspe_pfs_table_bytes(0);
    if (table_bytes == 0) {
        status = Loader::ResultStatus::ErrorBadPFSHeader;
        return;
    }

    const std::vector<u8> table = file->ReadBytes(table_bytes);
    if (table.size() != table_bytes) {
        status = Loader::ResultStatus::ErrorIncorrectPFSFileSize;
        return;
    }

    xspe_pfs_bind(table.data(), table.size());
    is_hfs = xspe_pfs_entry_bytes(0) == HfsEntryBytes;
    const u32 count = xspe_pfs_count(0);
    for (u32 i = 0; i < count; i++) {
        const u64 offset = xspe_pfs_file_offset(0, i);
        const u64 size = xspe_pfs_file_size(0, i);
        std::string name(reinterpret_cast<const char*>(table.data()) + xspe_pfs_file_name(0, i),
                         xspe_pfs_name_length(0, i));

        offsets.insert_or_assign(name, offset);
        sizes.insert_or_assign(name, size);

        pfs_files.emplace_back(
            std::make_shared<OffsetVfsFile>(file, size, offset, std::move(name)));
    }

    status = Loader::ResultStatus::Success;
}

PartitionFilesystem::~PartitionFilesystem() = default;

Loader::ResultStatus PartitionFilesystem::GetStatus() const {
    return status;
}

std::map<std::string, u64> PartitionFilesystem::GetFileOffsets() const {
    return offsets;
}

std::map<std::string, u64> PartitionFilesystem::GetFileSizes() const {
    return sizes;
}

std::vector<VirtualFile> PartitionFilesystem::GetFiles() const {
    return pfs_files;
}

std::vector<VirtualDir> PartitionFilesystem::GetSubdirectories() const {
    return {};
}

std::string PartitionFilesystem::GetName() const {
    return is_hfs ? "HFS0" : "PFS0";
}

VirtualDir PartitionFilesystem::GetParentDirectory() const {
    return nullptr;
}

}
