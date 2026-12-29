// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "common/common_types.h"
#include "common/fs/file.h"
#include "common/scratch_buffer.h"
#include "core/file_sys/vfs/vfs_types.h"
#include "core/file_sys/vfs/vfs_vector.h"
#include "core/loader/loader.h"

namespace FileSys {

class ZstdSeekReader;

struct NupSpillFile {
    ~NupSpillFile();

    void Cancel();

    std::mutex mutex;
    std::condition_variable changed;
    std::filesystem::path path;
    Common::FS::IOFile file;
    std::shared_ptr<ZstdSeekReader> seek;
    u64 written{};
    u32 waiting{};
    bool started{};
    bool done{};
    bool failed{};
    bool cancelled{};
    std::jthread worker;
};

struct NupLoadingFile {
    ~NupLoadingFile();

    std::mutex mutex;
    std::condition_variable changed;
    Common::ScratchBuffer<u8> data;
    std::size_t written{};
    bool done{};
    bool failed{};
    std::jthread worker;
};

struct NupDecompressCache {
    static constexpr std::size_t DefaultCap = 128 * 1024 * 1024;
    static constexpr std::size_t HeadCap = 16 * 1024 * 1024;

    using Buffer = Common::ScratchBuffer<u8>;
    using Entry = std::pair<std::size_t, Buffer>;

    std::mutex mutex;
    std::list<Entry> lru;
    std::unordered_map<std::size_t, std::list<Entry>::iterator> index;
    std::size_t bytes{};
    std::size_t cap{DefaultCap};
    std::filesystem::path spill_dir;
    u64 keep_limit{};
    bool random_access{true};
    bool cancelled{};
    std::unordered_map<std::size_t, std::shared_ptr<NupSpillFile>> spills;
    std::unordered_map<std::size_t, std::shared_ptr<const std::vector<u8>>> heads;
    std::size_t head_bytes{};
    std::unordered_map<std::size_t, std::shared_ptr<NupLoadingFile>> loading;

    std::shared_ptr<const std::vector<u8>> FindHead(std::size_t file_index) const {
        const auto it = heads.find(file_index);
        return it == heads.end() ? nullptr : it->second;
    }

    void InsertHead(std::size_t file_index, std::shared_ptr<const std::vector<u8>> head) {
        if (head_bytes + head->size() > HeadCap) {
            heads.clear();
            head_bytes = 0;
        }
        auto& entry = heads[file_index];
        head_bytes += head->size() - (entry ? entry->size() : 0);
        entry = std::move(head);
    }

    Buffer* Find(std::size_t file_index) {
        const auto it = index.find(file_index);
        if (it == index.end()) {
            return nullptr;
        }
        lru.splice(lru.begin(), lru, it->second);
        return &it->second->second;
    }

    void Insert(std::size_t file_index, Buffer& data) {
        if (index.contains(file_index)) {
            return;
        }
        while (bytes + data.size() > cap && !lru.empty()) {
            bytes -= lru.back().second.size();
            index.erase(lru.back().first);
            lru.pop_back();
        }
        if (bytes + data.size() > cap) {
            return;
        }
        bytes += data.size();
        lru.emplace_front(file_index, std::move(data));
        index.emplace(file_index, lru.begin());
    }

    std::vector<std::shared_ptr<NupLoadingFile>> TakeLoaded() {
        std::vector<std::shared_ptr<NupLoadingFile>> ended;
        for (auto it = loading.begin(); it != loading.end();) {
            std::scoped_lock lock{it->second->mutex};
            if (!it->second->done && !it->second->failed) {
                ++it;
                continue;
            }
            if (it->second->done) {
                Insert(it->first, it->second->data);
            }
            ended.push_back(it->second);
            it = loading.erase(it);
        }
        return ended;
    }

    std::shared_ptr<NupSpillFile> GetSpill(std::size_t file_index) {
        auto& spill = spills[file_index];
        if (!spill) {
            spill = std::make_shared<NupSpillFile>();
            spill->cancelled = cancelled;
        }
        return spill;
    }
};

class NupContainer {
public:
    static constexpr std::array<u8, 4> HeaderMagic{'N', 'U', 'P', 0x01};

    enum class PackageKind : u8 {
        Base = 0,
        Update = 1,
        Addon = 2,
    };


    struct PackageInfo {
        u64 title_id{};
        u32 version{};
        PackageKind kind{};
        bool standalone_update{};
        bool launch_program{};
        u32 root_dir{};
        u32 exefs_dir{};
        u32 romfs_dir{};
        u64 meta_offset{};
        u32 meta_size{};

        std::vector<u8> npdm;
        std::vector<u8> nacp;
        std::string title_name;
        std::string publisher;
        std::string source_dump;
        std::vector<std::pair<std::string, std::string>> localized_titles;
        std::vector<u8> icon;
        std::vector<std::pair<std::string, std::vector<u8>>> localized_icons;
        std::string display_version;
    };

    static bool IsNupFile(const VirtualFile& file);

    static void RemoveLeftoverSpills(const std::filesystem::path& dir);
    static u64 CurrentProcessIdForSpills();

    static constexpr u64 DefaultKeepLimit = u64{32} << 30;
    void KeepUnpackedFiles(u64 limit = DefaultKeepLimit);
    void CancelReads();

    static VirtualDir MergeShadowDirs(const VirtualDir& base, const VirtualDir& overlay);

    explicit NupContainer(VirtualFile file_,
                          std::size_t memory_cache_cap = NupDecompressCache::DefaultCap,
                          std::filesystem::path spill_dir_ = {}, bool random_access = true);
    ~NupContainer();

    Loader::ResultStatus GetStatus() const {
        return status;
    }

    const std::vector<PackageInfo>& GetPackages() const {
        return packages;
    }

    std::optional<std::size_t> FindPackage(PackageKind kind,
                                           std::optional<u64> title_id = std::nullopt) const;
    std::vector<u64> GetProgramIds() const;
    std::optional<u64> FindLaunchProgram(std::size_t program_index = 0) const;
    std::optional<std::size_t> FindBasePackage(std::optional<u64> program_id = std::nullopt) const;
    std::optional<std::size_t> FindBestUpdatePackage(
        std::optional<u64> program_id = std::nullopt) const;
    std::optional<std::size_t> FindUpgradePack(u64 program_id);
    VirtualDir GetProgramRomFSDir(u64 program_id);

    VirtualFile OpenFile(std::size_t file_index);

    VirtualDir GetExeFSDir(std::size_t package_index);
    VirtualDir GetRomFSDir(std::size_t package_index);
    VirtualDir GetPackageDir(std::size_t package_index);

    struct AddonPackage {
        u64 title_id{};
        u32 version{};
    };

    [[nodiscard]] std::vector<AddonPackage> GetAddonPackages(u64 program_id,
                                                           u64 alternate_id = 0) const;

    std::vector<std::pair<u64, VirtualFile>> GetAddonRomFS(u64 program_id, u64 alternate_id = 0);

    Loader::ResultStatus VerifyIntegrity(
        std::function<bool(std::size_t, std::size_t)> progress_callback) const;

    std::size_t GetFileCount() const {
        return files.size();
    }

    using TreeVisitor = std::function<bool(std::span<const std::string> path,
                                           std::optional<std::size_t> file_index)>;
    bool WalkPackageTree(std::size_t package_index, const TreeVisitor& visit) const;

    const std::array<u8, 0x20>& GetFileSha256(std::size_t file_index) const {
        return files[file_index].sha256;
    }

private:
    struct DirNode {
        std::string name;
        u32 first_child{};
        u32 child_count{};
    };

    struct FileNode {
        std::string name;
        u64 size{};
        std::array<u8, 0x20> sha256{};
        u64 extent_offset{};
        u64 extent_size{};
        u8 codec{};
    };

    bool Parse();
    std::optional<u64> FindSwitch2Program();
    bool ParseMeta(PackageInfo& package);
    bool ValidateDirTree() const;
    void ResolveSiblingRomFS();
    [[nodiscard]] std::map<u64, std::size_t> SelectAddonPackages(u64 program_id,
                                                                u64 alternate_id) const;
    void BuildDirTree(u32 dir_index, VectorVfsDirectory& out, bool serve_stand_ins);
    VirtualFile OpenFileAs(std::size_t file_index, const std::string& name);
    std::optional<bool> HasZstdMagic(std::size_t file_index) const;
    std::optional<std::size_t> FindStandIn(std::size_t damaged,
                                           std::span<const std::size_t> siblings) const;
    VirtualDir BuildPackageDir(u32 dir_index, bool serve_stand_ins);
    bool WalkDir(u32 dir_index, std::vector<std::string>& path, const TreeVisitor& visit) const;
    std::vector<u8> ReadExtentRaw(const FileNode& node) const;

    VirtualFile file;
    Loader::ResultStatus status{Loader::ResultStatus::ErrorNullFile};

    u64 toc_offset{};
    u64 toc_size{};
    u64 blob_offset{};
    u64 file_size{};

    std::vector<DirNode> dirs;
    std::vector<FileNode> files;
    std::vector<u32> children;
    std::vector<PackageInfo> packages;
    std::optional<u64> switch2_program;

    std::vector<VirtualDir> exefs_dir_cache;
    std::vector<VirtualDir> romfs_dir_cache;

    std::shared_ptr<NupDecompressCache> cache;
};

}
