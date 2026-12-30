// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <map>
#include <string>
#include <vector>
#include "common/common_types.h"
#include "core/file_sys/vfs/vfs.h"

namespace Loader {
enum class ResultStatus : u16;
}

namespace FileSys {

class PartitionFilesystem : public ReadOnlyVfsDirectory {
public:
    explicit PartitionFilesystem(VirtualFile file);
    ~PartitionFilesystem() override;

    Loader::ResultStatus GetStatus() const;

    std::map<std::string, u64> GetFileOffsets() const;
    std::map<std::string, u64> GetFileSizes() const;

    std::vector<VirtualFile> GetFiles() const override;
    std::vector<VirtualDir> GetSubdirectories() const override;
    std::string GetName() const override;
    VirtualDir GetParentDirectory() const override;

private:
    Loader::ResultStatus status{};

    bool is_hfs = false;

    std::map<std::string, u64> offsets;
    std::map<std::string, u64> sizes;

    std::vector<VirtualFile> pfs_files;
};

}
