// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/file_sys/nup_writer.h"

#include <algorithm>
#include <span>

#include <fmt/format.h>

#include "common/fs/file.h"
#include "common/fs/path_util.h"
#include "common/logging.h"
#include "common/scope_exit.h"
#include "core/file_sys/extraction_boundary.h"
#include "core/file_sys/nup_container.h"
#include "core/file_sys/vfs/vfs_real.h"

namespace FileSys::Nup {
namespace {

namespace fs = std::filesystem;
constexpr u64 ProgressStep = 64ULL * 1024 * 1024;
constexpr size_t ReadBufferSize = 4 * 1024 * 1024;

void CountDir(const FileSys::VirtualDir& dir, u64& files, u64& bytes) {
    if (dir == nullptr) {
        return;
    }
    for (const auto& file : dir->GetFiles()) {
        ++files;
        bytes += file->GetSize();
    }
    for (const auto& sub : dir->GetSubdirectories()) {
        CountDir(sub, files, bytes);
    }
}

// Archive member names are labels, not paths. Reject anything that is not exactly one
// relative filename component so a crafted archive cannot escape the output directory.
std::optional<fs::path> CheckedName(const std::string& name) {
    if (name.empty() || name == "." || name == ".." ||
        name.find_first_of("/\\:") != std::string::npos || name.find('\0') != std::string::npos) {
        return std::nullopt;
    }
    auto path = TryPathFromUtf8(name);
    if (!path || path->filename() != *path) {
        return std::nullopt;
    }
    return path;
}

ExtractResult WriteDir(const VirtualDir& dir, const fs::path& dest, PackProgress& progress,
                       const std::function<void(const PackProgress&)>& progress_cb,
                       const std::atomic_bool* cancel, u64& last_report, std::string& error) {
    if (dir == nullptr) {
        return ExtractResult::Success;
    }
    std::error_code ec;
    fs::create_directories(dest, ec);
    if (ec) {
        error = fmt::format("cannot create {}: {}", Common::FS::PathToUTF8String(dest), ec.message());
        return ExtractResult::IoError;
    }
    for (const auto& sub : dir->GetSubdirectories()) {
        if (cancel && cancel->load()) {
            return ExtractResult::Cancelled;
        }
        const auto relative = CheckedName(sub->GetName());
        if (!relative) {
            error = "invalid file name in archive: " + sub->GetName();
            return ExtractResult::InvalidSource;
        }
        const auto result =
            WriteDir(sub, dest / *relative, progress, progress_cb, cancel, last_report, error);
        if (result != ExtractResult::Success) {
            return result;
        }
    }
    std::vector<u8> buffer(ReadBufferSize);
    for (const auto& file : dir->GetFiles()) {
        if (cancel && cancel->load()) {
            return ExtractResult::Cancelled;
        }
        const auto relative = CheckedName(file->GetName());
        if (!relative) {
            error = "invalid file name in archive: " + file->GetName();
            return ExtractResult::InvalidSource;
        }
        const auto out_path = dest / *relative;
        Common::FS::IOFile out{out_path, Common::FS::FileAccessMode::Write};
        if (!out.IsOpen()) {
            error = "cannot write " + Common::FS::PathToUTF8String(out_path);
            return ExtractResult::IoError;
        }
        const u64 size = file->GetSize();
        u64 offset = 0;
        while (offset < size) {
            if (cancel && cancel->load()) {
                return ExtractResult::Cancelled;
            }
            const size_t chunk = static_cast<size_t>(std::min<u64>(buffer.size(), size - offset));
            const size_t got = file->Read(buffer.data(), chunk, static_cast<size_t>(offset));
            if (got == 0) {
                error = "short read of " + file->GetName();
                return ExtractResult::IoError;
            }
            if (out.WriteSpan(std::span<const u8>{buffer.data(), got}) != got) {
                error = "write failed, the disk may be full";
                return ExtractResult::IoError;
            }
            offset += got;
            progress.bytes_done += got;
            if (progress.bytes_done - last_report >= ProgressStep) {
                last_report = progress.bytes_done;
                if (!NotifyExtractionProgress(progress_cb, progress, error)) {
                    return ExtractResult::IoError;
                }
            }
        }
        if (!out.Flush()) {
            error = "cannot finish " + Common::FS::PathToUTF8String(out_path);
            return ExtractResult::IoError;
        }
        out.Close();
        ++progress.files_done;
        if (!NotifyExtractionProgress(progress_cb, progress, error)) {
            return ExtractResult::IoError;
        }
    }
    return ExtractResult::Success;
}

} // namespace

std::filesystem::path DefaultExtractPath(const std::filesystem::path& archive) {
    auto parent = archive.parent_path();
    auto stem = archive.stem();
    if (stem.empty()) {
        stem = archive.filename();
    }
    return parent / stem;
}

ExtractResult ExtractNup(const std::filesystem::path& archive, const std::filesystem::path& out_dir,
                         const std::function<void(const PackProgress&)>& progress_cb,
                         const std::atomic_bool* cancel, std::string* error_out) {
    const auto fail = [&](ExtractResult result, std::string message) {
        if (error_out) {
            *error_out = std::move(message);
        }
        return result;
    };
    if (cancel && cancel->load()) {
        return fail(ExtractResult::Cancelled, "cancelled");
    }
    std::error_code ec;
    if (!fs::is_regular_file(archive, ec)) {
        return fail(ExtractResult::InvalidSource,
                    "not a file: " + Common::FS::PathToUTF8String(archive));
    }
    bool created = false;
    if (!fs::exists(out_dir, ec) && !ec) {
        created = fs::create_directories(out_dir, ec);
        if (ec) {
            return fail(ExtractResult::IoError, fmt::format("cannot create {}: {}",
                        Common::FS::PathToUTF8String(out_dir), ec.message()));
        }
    }
    if (ec) {
        return fail(ExtractResult::IoError, fmt::format("cannot inspect {}: {}",
                    Common::FS::PathToUTF8String(out_dir), ec.message()));
    }
    if (!created) {
        if (!fs::is_directory(out_dir, ec)) {
            return fail(ExtractResult::IoError, "output exists and is not a directory: " +
                        Common::FS::PathToUTF8String(out_dir));
        }
        const bool empty = fs::is_empty(out_dir, ec);
        if (ec) {
            return fail(ExtractResult::IoError, fmt::format("cannot list {}: {}",
                        Common::FS::PathToUTF8String(out_dir), ec.message()));
        }
        if (!empty) {
            return fail(ExtractResult::IoError, "output directory already exists: " +
                        Common::FS::PathToUTF8String(out_dir));
        }
    }
    auto cleanup = SCOPE_GUARD {
        std::error_code remove_error;
        if (created) {
            fs::remove_all(out_dir, remove_error);
        } else {
            for (fs::directory_iterator it{out_dir, remove_error}, end;
                 !remove_error && it != end; it.increment(remove_error)) {
                fs::remove_all(it->path(), remove_error);
            }
        }
        if (remove_error) {
            LOG_WARNING(Loader, "Could not clean up NUP extraction at {}: {}",
                        Common::FS::PathToUTF8String(out_dir), remove_error.message());
        }
    };

    RealVfsFilesystem vfs;
    const auto archive_name = Common::FS::PathToUTF8String(archive);
    const auto file = vfs.OpenFile(archive_name, OpenMode::Read);
    if (!file) {
        return fail(ExtractResult::IoError, "cannot open " + archive_name);
    }
    NupContainer nup{file};
    if (nup.GetStatus() != Loader::ResultStatus::Success) {
        return fail(ExtractResult::InvalidSource, "not a valid NUP file: " + archive_name);
    }
    const auto& packages = nup.GetPackages();
    if (packages.empty()) {
        return fail(ExtractResult::InvalidSource, "NUP has no packages");
    }

    const bool bare =
        packages.size() == 1 && packages[0].kind == FileSys::NupContainer::PackageKind::Base;
    // Programs other than the one that starts go to programs/<program ID>/ (SPEC §3.1.3).
    const bool multi_program = nup.GetProgramIds().size() > 1;
    const auto launch = nup.FindLaunchProgram();
    const auto program_dir = [&](u64 title_id) {
        return multi_program && title_id != launch
                   ? out_dir / "programs" / fmt::format("{:016X}", title_id)
                   : out_dir;
    };

    PackProgress progress{};
    std::vector<std::pair<size_t, fs::path>> targets;
    for (size_t i = 0; i < packages.size(); ++i) {
        const auto& package = packages[i];
        fs::path dest;
        if (bare) {
            dest = out_dir;
        } else if (package.kind == FileSys::NupContainer::PackageKind::Base) {
            const auto root = program_dir(package.title_id);
            dest = root == out_dir ? out_dir / "base" : root;
        } else if (package.kind == FileSys::NupContainer::PackageKind::Update) {
            dest = program_dir(package.title_id) / "updates" / std::to_string(package.version);
        } else {
            // Named by version, which packing reads back from the folder name.
            dest = out_dir / "dlc" / fmt::format("{:016X}", package.title_id) /
                   std::to_string(package.version);
        }
        targets.emplace_back(i, dest);
        u64 files = 0, bytes = 0;
        CountDir(nup.GetPackageDir(i), files, bytes);
        progress.files_total += files;
        progress.bytes_total += bytes;
    }
    std::string error;
    if (!NotifyExtractionProgress(progress_cb, progress, error)) {
        return fail(ExtractResult::IoError, std::move(error));
    }
    u64 last_report = 0;
    for (const auto& [index, dest] : targets) {
        const auto result = WriteDir(nup.GetPackageDir(index), dest, progress, progress_cb,
                                     cancel, last_report, error);
        if (result != ExtractResult::Success) {
            return fail(result, result == ExtractResult::Cancelled ? "cancelled" : std::move(error));
        }
    }
    cleanup.Cancel();
    return ExtractResult::Success;
}

} // namespace FileSys::Nup
