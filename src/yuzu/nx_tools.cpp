// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <functional>
#include <limits>
#include <mutex>
#include <optional>
#include <vector>

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFuture>
#include <QPixmap>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTimer>
#include <QtConcurrentRun>

#include <nxformat.h>

#include "common/fs/fs_util.h"
#include "common/fs/path_util.h"
#include "common/logging.h"
#include "core/file_sys/card_image.h"
#include "core/file_sys/common_funcs.h"
#include "core/file_sys/decrypted_nca.h"
#include "core/file_sys/nup_container.h"
#include "core/file_sys/nup_writer.h"
#include "core/file_sys/program_metadata.h"
#include "core/file_sys/submission_package.h"
#include "core/file_sys/vfs/vfs.h"
#include "core/loader/loader.h"
#include "core/loader/nx.h"
#include "frontend_common/nx_archive.h"
#include "qt_common/qt_common.h"
#include "yuzu/checklist_dialog.h"
#include "yuzu/nup_dialogs.h"
#include "yuzu/nx_metadata_dialog.h"
#include "yuzu/nx_tools.h"
#include "yuzu/util/qml_message_box.h"

namespace {

enum class Kind { None, Package, Nup, Dump };

std::filesystem::path ToPath(const std::string& path) {
    return std::filesystem::path(Common::FS::ToU8String(path));
}

std::string ToUtf8(const std::filesystem::path& path) {
    return Common::FS::PathToUTF8String(path);
}

std::string ToUtf8(const QString& text) {
    return text.toStdString();
}

QString ToQString(const std::filesystem::path& path) {
    return QString::fromStdString(ToUtf8(path));
}

bool HasExtension(const std::string& path, const char* extension) {
    return QString::fromStdString(path).endsWith(QString::fromLatin1(extension),
                                                 Qt::CaseInsensitive);
}

Kind KindOf(const std::string& path) {
    if (FileSys::Nup::DumpRootFromMain(ToPath(path))) {
        return Kind::Dump;
    }
    if (HasExtension(path, ".nup")) {
        return Kind::Nup;
    }
    if (HasExtension(path, ".nsp") || HasExtension(path, ".xci")) {
        return Kind::Package;
    }
    return Kind::None;
}

bool NpdmIsSwitch2(const FileSys::VirtualFile& npdm) {
    FileSys::ProgramMetadata metadata;
    return npdm != nullptr && metadata.Load(npdm) == Loader::ResultStatus::Success &&
           metadata.IsSwitch2();
}

bool NupIsSwitch2(const FileSys::VirtualFile& file) {
    if (!FileSys::NupContainer::IsNupFile(file)) {
        return false;
    }
    FileSys::NupContainer nup{file};
    if (nup.GetStatus() != Loader::ResultStatus::Success) {
        return false;
    }
    const auto base = nup.FindBasePackage();
    const auto update = nup.FindBestUpdatePackage();
    std::optional<std::size_t> program;
    if (update && nup.GetExeFSDir(*update) != nullptr) {
        program = update;
    } else if (base && nup.GetExeFSDir(*base) != nullptr) {
        program = base;
    }
    const auto exefs = program ? nup.GetExeFSDir(*program) : nullptr;
    return NpdmIsSwitch2(exefs != nullptr ? exefs->GetFile("main.npdm") : nullptr);
}

bool DumpIsSwitch2(const FileSys::VirtualFilesystem& vfs, const std::filesystem::path& root) {
    std::vector<std::filesystem::path> candidates{root / "exefs" / "main.npdm",
                                                  root / "base" / "exefs" / "main.npdm"};
    std::error_code ec;
    for (std::filesystem::directory_iterator it(root / "updates", ec), end; !ec && it != end;
         it.increment(ec)) {
        candidates.push_back(it->path() / "exefs" / "main.npdm");
    }
    for (const auto& candidate : candidates) {
        if (std::filesystem::is_regular_file(candidate, ec)) {
            return NpdmIsSwitch2(vfs->OpenFile(ToUtf8(candidate), FileSys::OpenMode::Read));
        }
    }
    return false;
}

const char* PlatformArgument(bool switch2) {
    return switch2 ? "switch2" : "switch1";
}

int ReadSource(void* user, uint64_t offset, void* buffer, size_t size) {
    const auto& file = *static_cast<FileSys::VirtualFile*>(user);
    if (offset > file->GetSize() || size > file->GetSize() - offset) {
        return 1;
    }
    return file->Read(static_cast<u8*>(buffer), size, static_cast<std::size_t>(offset)) == size ? 0
                                                                                                : 1;
}

std::optional<u32> VersionFromName(const QString& name) {
    bool ok = false;
    const auto plain = name.toUInt(&ok);
    if (ok) {
        return plain;
    }
    const QRegularExpression pattern(QStringLiteral("(?:^|[^0-9A-Za-z])v([0-9]{1,10})(?:$|[^0-9])"),
                                     QRegularExpression::CaseInsensitiveOption);
    const auto match = pattern.match(name);
    if (match.hasMatch()) {
        const auto value = match.captured(1).toULongLong(&ok);
        if (ok && value <= 0xFFFFFFFFull) {
            return static_cast<u32>(value);
        }
    }
    return std::nullopt;
}

std::optional<u64> NameTitleId(const std::filesystem::path& path) {
    static const QRegularExpression pattern(QStringLiteral("\\[([0-9A-Fa-f]{16})\\]"));
    const auto match = pattern.match(ToQString(path.filename()));
    if (!match.hasMatch()) {
        return std::nullopt;
    }
    bool ok = false;
    const u64 id = match.captured(1).toULongLong(&ok, 16);
    return ok ? std::optional<u64>{id} : std::nullopt;
}

std::vector<u64> PackageTitleIds(const FileSys::VirtualFile& file, const std::string& path) {
    std::vector<u64> ids;
    if (file == nullptr) {
        return ids;
    }
    std::shared_ptr<FileSys::NSP> nsp;
    if (HasExtension(path, ".xci")) {
        nsp = FileSys::XCI(file).GetSecurePartitionNSP();
    } else {
        nsp = std::make_shared<FileSys::NSP>(file);
    }
    if (nsp != nullptr) {
        for (const auto& [id, contents] : nsp->GetNCAs()) {
            ids.push_back(id);
        }
    }
    return ids;
}

std::vector<u64> TitleIdsOf(const FileSys::VirtualFilesystem& vfs,
                            const std::filesystem::path& path) {
    if (const auto id = NameTitleId(path)) {
        return {*id};
    }
    const auto utf8 = ToUtf8(path);
    return PackageTitleIds(vfs->OpenFile(utf8, FileSys::OpenMode::Read), utf8);
}

std::vector<std::filesystem::path> RelatedPackages(const FileSys::VirtualFilesystem& vfs,
                                                   const std::filesystem::path& package) {
    std::vector<std::filesystem::path> related;
    const auto own = TitleIdsOf(vfs, package);
    if (own.empty()) {
        return related;
    }
    std::vector<u64> bases;
    for (const u64 id : own) {
        bases.push_back(FileSys::GetBaseTitleID(id));
    }
    for (const auto& path : FrontendCommon::NxArchive::RegularFiles(package.parent_path())) {
        const auto utf8 = ToUtf8(path);
        if (path == package || !(HasExtension(utf8, ".nsp") || HasExtension(utf8, ".xci"))) {
            continue;
        }
        const auto named = NameTitleId(path);
        if (named &&
            std::find(bases.begin(), bases.end(), FileSys::GetBaseTitleID(*named)) == bases.end()) {
            continue;
        }
        const auto ids = TitleIdsOf(vfs, path);
        const bool same_game = std::any_of(ids.begin(), ids.end(), [&](u64 id) {
            return std::find(bases.begin(), bases.end(), FileSys::GetBaseTitleID(id)) !=
                   bases.end();
        });
        const bool other_base = std::all_of(ids.begin(), ids.end(), [&](u64 id) {
            return std::find(own.begin(), own.end(), id) != own.end();
        });
        if (same_game && !other_base) {
            related.push_back(path);
        }
    }
    std::sort(related.begin(), related.end());
    return related;
}

struct Snapshot {
    QString identity;
    QString kind;
    QString title_id;
    QString version;
    QString display_version;
    QString name;
};

}

struct NxTools::Job {
    ~Job() {
        for (auto* source : sources) {
            nxformat_source_free(source);
        }
        nxformat_cancel_free(cancel);
    }

    QString title;
    QString display_name;
    QPixmap icon;
    QString done_message;
    std::vector<std::filesystem::path> originals;
    std::vector<std::string> args;
    std::vector<std::unique_ptr<FileSys::VirtualFile>> files;
    std::vector<nxformat_source*> sources;
    nxformat_cancel* cancel = nxformat_cancel_new();
    QFuture<void> future;

    std::atomic<u64> total{0};
    std::atomic<u64> written{0};
    QElapsedTimer clock;
    qint64 counting_since = -1;
    double seconds_left = -1;
    std::mutex lines_mutex;
    QStringList added;
    QStringList skipped;
    QStringList warnings;
    std::unique_ptr<QTemporaryFile> icon_file;
    std::unique_ptr<QTemporaryDir> manifest_dir;

    bool WritesArchive() const {
        const auto& command = args.front();
        return command == "add" || command == "add-tree" || command == "remove" ||
               command == "set-metadata";
    }

    bool CanRetryWithoutRecipe(const QString& error) const {
        if (args.empty() || (args[0] != "pack" && args[0] != "add") ||
            std::ranges::find(args, std::string{"--no-recipe"}) != args.end()) {
            return false;
        }
        return error.contains(QStringLiteral("recipe"), Qt::CaseInsensitive) ||
               error.contains(QStringLiteral("rebuild"), Qt::CaseInsensitive);
    }

    void PrepareRetryWithoutRecipe() {
        args.emplace_back("--no-recipe");
        total = 0;
        written = 0;
        counting_since = -1;
        seconds_left = -1;
        std::scoped_lock lock{lines_mutex};
        skipped.clear();
    }

    void ReleaseSources() {
        for (auto* source : sources) {
            nxformat_source_free(source);
        }
        sources.clear();
        files.clear();
    }

    QString AddPackage(const FileSys::VirtualFilesystem& filesystem,
                       const std::filesystem::path& path) {
        const auto file = filesystem->OpenFile(ToUtf8(path), FileSys::OpenMode::Read);
        std::string error = "file not found";
        std::string gamecard_error;
        auto decrypted =
            file != nullptr ? FileSys::OpenDecryptedGamecard(file, gamecard_error) : nullptr;
        const bool gamecard = decrypted != nullptr;
        if (!gamecard && file != nullptr) {
            if (gamecard_error != "not a gamecard image") {
                LOG_WARNING(Frontend,
                            "{}: converted without its gamecard update partition (firmware): {}",
                            ToUtf8(path.filename()), gamecard_error);
            }
            decrypted = FileSys::OpenDecryptedPackage(file, error);
        }
        if (decrypted == nullptr) {
            return QString::fromStdString(error);
        }
        auto& held =
            files.emplace_back(std::make_unique<FileSys::VirtualFile>(std::move(decrypted)));
        const auto name = ToUtf8(path.stem()) + (gamecard ? ".xci" : ".nsp");
        auto* source =
            nxformat_source_new(name.c_str(), (*held)->GetSize(), &ReadSource, held.get());
        if (source == nullptr) {
            return QStringLiteral("out of memory");
        }
        sources.push_back(source);
        args.emplace_back(nxformat_source_path(source));
        return {};
    }
};

namespace {

QString CannotDecrypt(const std::filesystem::path& path, const QString& error) {
    return NxTools::tr("%1 cannot be decrypted: %2\n\nCheck that your keys are installed.")
        .arg(ToQString(path.filename()), error);
}

QString ListContents(const std::string& archive,
                     const std::function<void(const QStringList&)>& on_line) {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const char* args[] = {"contents", archive.c_str()};
    char error[512]{};
    const auto code = nxformat_run(
        args, 2,
        [](void* user, int is_error, const char* line) {
            if (!is_error) {
                (*static_cast<const std::function<void(const QStringList&)>*>(user))(
                    QString::fromUtf8(line).split(QLatin1Char('\t')));
            }
        },
        const_cast<std::function<void(const QStringList&)>*>(&on_line), nullptr, error,
        sizeof(error));
    QApplication::restoreOverrideCursor();
    if (code == NXFORMAT_OK) {
        return {};
    }
    return error[0] != '\0' ? QString::fromUtf8(error) : QStringLiteral("unknown error");
}

}

NxTools::NxTools(FileSys::VirtualFilesystem vfs_, QWidget* parent,
                 std::function<bool()> prepare_write_)
    : QObject(parent), vfs{std::move(vfs_)}, parent_widget{parent},
      prepare_write{std::move(prepare_write_)} {}

NxTools::~NxTools() {
    if (running) {
        nxformat_cancel_set(running->cancel);
        running->future.waitForFinished();
    }
}

bool NxTools::Loaded() const {
#ifdef EGLANTINE_NXFORMAT_DYNAMIC
    std::string error;
    if (NxFormatDynamic::Load(error)) {
        return true;
    }
    QmlMessageBox::warning(parent_widget, tr("NX Archive"),
                           tr("The NX tools need nxformat.dll next to the Eglantine "
                              "executable.\n\n%1")
                               .arg(QString::fromStdString(error)));
    return false;
#else
    return true;
#endif
}

bool NxTools::CanConvert(const std::string& game_path) {
    return KindOf(game_path) != Kind::None;
}

bool NxTools::IsNxArchive(const std::string& game_path) {
    return HasExtension(game_path, ".nx");
}

void NxTools::ExtractNx(const std::string& archive_path) {
    if (running || !Loaded()) {
        return;
    }
    const QString title = tr("Dump NX");
    auto suggested = ToPath(archive_path);
    suggested.replace_extension();
    const QString chosen =
        QFileDialog::getSaveFileName(parent_widget, title, ToQString(suggested));
    if (chosen.isEmpty()) {
        return;
    }
    if (std::error_code ec; std::filesystem::exists(ToPath(ToUtf8(chosen)), ec)) {
        QmlMessageBox::information(parent_widget, title,
                                   tr("The target directory already exists:\n%1").arg(chosen));
        return;
    }
    auto job = std::make_shared<Job>();
    job->title = tr("Extracting NX");
    job->args = {"extract", archive_path, ToUtf8(chosen), "--frontend"};
    job->done_message = tr("The NX archive was extracted to:\n%1").arg(chosen);
    Start(std::move(job));
}

void NxTools::ConvertToNx(const std::string& game_path) {
    if (running || !Loaded()) {
        return;
    }
    const QString title = tr("Convert to NX");
    const auto kind = KindOf(game_path);
    auto job = std::make_shared<Job>();
    job->title = tr("Converting to NX");

    std::filesystem::path source = ToPath(game_path);
    std::filesystem::path suggested;
    if (kind == Kind::Dump) {
        source = *FileSys::Nup::DumpRootFromMain(source);
        auto name = source.filename();
        name += ".nx";
        suggested = source.parent_path() / name;
    } else {
        suggested = source;
        suggested.replace_extension(".nx");
    }
    QString chosen = QFileDialog::getSaveFileName(parent_widget, title, ToQString(suggested),
                                                  tr("NX archive (*.nx)"));
    if (chosen.isEmpty()) {
        return;
    }
    const auto output = FrontendCommon::NxArchive::WithNxExtension(ToUtf8(chosen));
    chosen = QString::fromStdString(output);
    if (std::error_code ec; std::filesystem::exists(ToPath(output), ec)) {
        QmlMessageBox::warning(parent_widget, title,
                               tr("The archive already exists:\n%1").arg(chosen));
        return;
    }

    switch (kind) {
    case Kind::Package: {
        job->args = {"pack"};
        if (const auto error = job->AddPackage(vfs, source); !error.isEmpty()) {
            QmlMessageBox::warning(parent_widget, title, CannotDecrypt(source, error));
            return;
        }
        job->originals.push_back(source);

        const auto related = RelatedPackages(vfs, source);
        if (!related.empty()) {
            QStringList names;
            for (const auto& related_path : related) {
                names.append(ToQString(related_path.filename()));
            }
            ChecklistDialog dialog(parent_widget, title,
                                   tr("Updates and DLC of this game were found in the same folder.\n"
                                      "The checked ones are added to the NX archive:"),
                                   names, true, QString{}, QSize(600, 0));
            if (dialog.exec() != QDialog::Accepted) {
                return;
            }
            const auto checked = dialog.Checked();
            for (std::size_t i = 0; i < related.size(); ++i) {
                if (!checked[static_cast<qsizetype>(i)]) {
                    continue;
                }
                if (const auto error = job->AddPackage(vfs, related[i]); !error.isEmpty()) {
                    QmlMessageBox::warning(parent_widget, title, CannotDecrypt(related[i], error));
                    return;
                }
                job->originals.push_back(related[i]);
            }
        }
        job->args.push_back(output);
        job->args.push_back("--frontend");
        break;
    }
    case Kind::Nup: {
        const auto file = vfs->OpenFile(game_path, FileSys::OpenMode::Read);
        job->args = {
            "pack-nup",   game_path,   output, "--platform", PlatformArgument(NupIsSwitch2(file)),
            "--frontend", "--no-trail"};
        break;
    }
    case Kind::Dump: {
        std::string manifest_error;
        const auto manifest =
            FrontendCommon::NxArchive::TreeImportManifest(source, manifest_error);
        if (!manifest_error.empty()) {
            QmlMessageBox::warning(parent_widget, title,
                                   tr("This dump cannot be converted:\n%1")
                                       .arg(QString::fromStdString(manifest_error)));
            return;
        }
        if (manifest.empty()) {
            job->args = {"pack-tree",
                         ToUtf8(source),
                         output,
                         "--platform",
                         PlatformArgument(DumpIsSwitch2(vfs, source)),
                         "--frontend",
                         "--no-trail"};
            break;
        }
        job->manifest_dir = std::make_unique<QTemporaryDir>();
        const auto manifest_path = ToPath(ToUtf8(job->manifest_dir->filePath(
            QStringLiteral("dump.nximport"))));
        QFile manifest_file(ToQString(manifest_path));
        if (!job->manifest_dir->isValid() || !manifest_file.open(QIODevice::WriteOnly) ||
            manifest_file.write(manifest.data(), static_cast<qint64>(manifest.size())) !=
                static_cast<qint64>(manifest.size())) {
            QmlMessageBox::warning(parent_widget, title,
                                   tr("Cannot write the import manifest for this dump."));
            return;
        }
        manifest_file.close();
        job->args = {"pack-tree",
                     ToUtf8(source),
                     ToUtf8(manifest_path),
                     output,
                     ToUtf8(job->manifest_dir->filePath(QStringLiteral("dump.nxreceipt"))),
                     "--frontend"};
        break;
    }
    case Kind::None:
        return;
    }
    job->done_message = tr("The NX archive was created:\n%1").arg(chosen);
    job->display_name = ToQString(source.stem());
    if (const auto loader = Loader::GetLoader(
            *QtCommon::system, vfs->OpenFile(game_path, FileSys::OpenMode::Read))) {
        std::string name;
        if (loader->ReadTitle(name) == Loader::ResultStatus::Success && !name.empty()) {
            job->display_name = QString::fromStdString(name);
        }
        std::vector<u8> icon;
        if (loader->ReadIcon(icon) == Loader::ResultStatus::Success && !icon.empty()) {
            job->icon.loadFromData(icon.data(), static_cast<uint>(icon.size()));
        }
    }
    if (job->originals.empty()) {
        job->originals.push_back(source);
    }
    Start(std::move(job));
}

void NxTools::AddToNx(const std::string& archive_path) {
    if (running || !Loaded()) {
        return;
    }
    const QString title = tr("Add to NX");
    const auto platform = Loader::AppLoader_NX::ReadPlatform(
        vfs->OpenFile(archive_path, FileSys::OpenMode::Read), 0);
    if (platform == 0) {
        QmlMessageBox::warning(parent_widget, title, tr("This NX archive cannot be read."));
        return;
    }
    const bool switch2 = platform == 2;

    QmlMessageBox choice(parent_widget, QmlMessageBox::Icon::Question, title,
                         tr("Add an update or DLC to this NX archive. The archive is changed in "
                            "place; the content it already holds is kept."),
                         QmlMessageBox::Cancel);
    const int folder_button = choice.AddButton(tr("Update Folder..."), QmlMessageBox::Role::Accept);
    const int file_button =
        choice.AddButton(tr("NSP or XCI Files..."), QmlMessageBox::Role::Accept);
    if (switch2) {
        choice.SetButtonVisible(file_button, false);
    }
    choice.Exec();

    auto job = std::make_shared<Job>();
    job->title = tr("Adding to NX");
    if (choice.ClickedButton() == folder_button) {
        const QString chosen =
            QFileDialog::getExistingDirectory(parent_widget, tr("Select the Update Folder"),
                                              ToQString(ToPath(archive_path).parent_path()));
        if (chosen.isEmpty()) {
            return;
        }
        const QString folder =
            ToQString(FrontendCommon::NxArchive::UpdateFolder(ToPath(ToUtf8(chosen))));
        job->args = {
            "add-tree",   archive_path, ToUtf8(folder), "--platform", PlatformArgument(switch2),
            "--frontend", "--no-trail"};
        if (QFileInfo(folder + QStringLiteral("/exefs")).isDir()) {
            auto version = VersionFromName(QFileInfo(folder).fileName());
            if (!version) {
                const std::optional<int> value = QmlMessageBox::GetInt(
                    parent_widget, title,
                    tr("Version number of this update (for example 196608 for v196608):"), 65536, 1,
                    std::numeric_limits<int>::max());
                if (!value) {
                    return;
                }
                version = static_cast<u32>(*value);
            }
            job->args.push_back("--update-version");
            job->args.push_back(std::to_string(*version));
        }
    } else if (choice.ClickedButton() == file_button) {
        const QStringList files = QFileDialog::getOpenFileNames(
            parent_widget, tr("Select Updates or DLC"),
            ToQString(ToPath(archive_path).parent_path()), tr("Switch packages (*.nsp *.xci)"));
        if (files.isEmpty()) {
            return;
        }
        job->args = {"add", archive_path};
        for (const auto& name : files) {
            const auto path = ToPath(ToUtf8(name));
            if (const auto error = job->AddPackage(vfs, path); !error.isEmpty()) {
                QmlMessageBox::warning(parent_widget, title, CannotDecrypt(path, error));
                return;
            }
        }
        job->args.push_back("--frontend");
    } else {
        return;
    }
    job->done_message = tr("The NX archive was updated.");
    Start(std::move(job));
}

void NxTools::RemoveFromNx(const std::string& archive_path) {
    if (running || !Loaded()) {
        return;
    }
    const QString title = tr("Remove from NX");
    std::vector<Snapshot> snapshots;
    if (const auto error =
            ListContents(archive_path,
                         [&](const QStringList& fields) {
                             if (fields.size() >= 8 && fields[0] == QStringLiteral("@SNAPSHOT")) {
                                 snapshots.push_back({fields[1], fields[2], fields[4], fields[5],
                                                      fields[6], fields[7]});
                             }
                         });
        !error.isEmpty()) {
        QmlMessageBox::warning(parent_widget, title,
                               tr("This NX archive cannot be read: %1").arg(error));
        return;
    }
    std::erase_if(snapshots, [](const Snapshot& s) { return s.kind == QStringLiteral("base"); });
    if (snapshots.empty()) {
        QmlMessageBox::information(parent_widget, title,
                                   tr("This NX archive holds no update or DLC to remove."));
        return;
    }

    QStringList labels;
    for (const auto& s : snapshots) {
        QString text = s.kind == QStringLiteral("dlc")
                           ? tr("DLC %1 (v%2)").arg(s.title_id.toUpper(), s.version)
                           : tr("Update %1 (v%2)").arg(s.display_version, s.version);
        if (s.kind == QStringLiteral("dlc") && !s.name.isEmpty()) {
            text += QStringLiteral(" - ") + s.name;
        }
        labels.append(text);
    }
    ChecklistDialog dialog(parent_widget, title,
                           tr("Select the content to remove from the archive:"), labels, false,
                           tr("Remove"), QSize(480, 320));
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const auto checked = dialog.Checked();

    auto job = std::make_shared<Job>();
    job->title = tr("Removing from NX");
    job->args = {"remove", archive_path};
    for (std::size_t i = 0; i < snapshots.size(); ++i) {
        if (checked[static_cast<qsizetype>(i)]) {
            job->args.push_back(ToUtf8(snapshots[i].identity));
        }
    }
    if (job->args.size() == 2) {
        return;
    }
    job->args.push_back("--frontend");
    job->done_message = tr("The selected content was removed from the NX archive.");
    Start(std::move(job));
}

void NxTools::EditNxMetadata(const std::string& archive_path) {
    if (running || !Loaded()) {
        return;
    }
    const QString title = tr("Edit NX Metadata");

    QString application_id;
    auto error = ListContents(archive_path, [&](const QStringList& fields) {
        if (application_id.isEmpty() && fields.size() >= 2 && fields[0] == QStringLiteral("@APP")) {
            application_id = fields[1];
        }
    });
    if (error.isEmpty() && application_id.isEmpty()) {
        error = QStringLiteral("no application");
    }
    if (!error.isEmpty()) {
        QmlMessageBox::warning(parent_widget, title,
                               tr("This NX archive cannot be read: %1").arg(error));
        return;
    }

    std::string current_title;
    std::string current_publisher;
    std::vector<u8> current_icon;
    std::vector<u8> original_icon;
    if (const auto file = vfs->OpenFile(archive_path, FileSys::OpenMode::Read);
        file != nullptr && QtCommon::system != nullptr) {
        Loader::AppLoader_NX loader(*QtCommon::system, file);
        loader.ReadTitle(current_title);
        loader.ReadIcon(current_icon);
        loader.ReadPublisher(current_publisher);
        loader.ReadOriginalIcon(application_id.toULongLong(nullptr, 16), original_icon);
    }

    const QString shown_title =
        current_title.empty() ? QFileInfo(QString::fromStdString(archive_path)).completeBaseName()
                              : QString::fromStdString(current_title);
    const auto shown_publisher = QString::fromStdString(current_publisher);
    NxMetadataDialog dialog(parent_widget, title, shown_title, shown_publisher, current_icon,
                            original_icon);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const QByteArray new_icon = dialog.NewIcon();

    auto job = std::make_shared<Job>();
    job->title = tr("Editing NX metadata");
    job->args = {"set-metadata", archive_path, ToUtf8(application_id)};
    const auto name = dialog.Name();
    if (FrontendCommon::NxArchive::IsTitleEdit(ToUtf8(name), ToUtf8(shown_title.trimmed()))) {
        job->args.push_back("title=" + name.toStdString());
    }
    const auto publisher = dialog.Publisher();
    if (!publisher.isEmpty() && publisher != shown_publisher.trimmed()) {
        job->args.push_back("publisher=" + publisher.toStdString());
    }
    if (!new_icon.isEmpty()) {
        job->icon_file = std::make_unique<QTemporaryFile>(QDir::tempPath() +
                                                          QStringLiteral("/eglantine-icon-XXXXXX"));
        if (!job->icon_file->open() || job->icon_file->write(new_icon) != new_icon.size() ||
            !job->icon_file->flush()) {
            QmlMessageBox::warning(parent_widget, title, tr("The icon cannot be saved."));
            return;
        }
        job->icon_file->close();
        job->args.push_back("icon=" + ToUtf8(job->icon_file->fileName()));
    }
    if (job->args.size() == 3) {
        return;
    }
    job->done_message = tr("The NX archive metadata was updated.");
    Start(std::move(job));
}

void NxTools::Start(std::shared_ptr<Job> job) {
    if (running || (job->WritesArchive() && !prepare_write())) {
        return;
    }
    running = job;
    emit RunningChanged(true);

    progress = new NupProgressDialog(job->title, job->display_name, job->icon, parent_widget);
    progress->setWindowModality(Qt::WindowModal);
    connect(progress, &NupProgressDialog::CancelRequested, this, [this, job] {
        nxformat_cancel_set(job->cancel);
        if (progress) {
            progress->SetCancelling();
        }
    });
    job->clock.start();
    auto* timer = new QTimer(progress);
    connect(timer, &QTimer::timeout, this, [this, job] {
        if (!progress) {
            return;
        }
        const auto total = job->total.load();
        const auto done = std::min(job->written.load(), total);
        const qint64 now = job->clock.elapsed();
        QString step;
        if (total == 0) {
            step = tr("Preparing...");
        } else if (done >= total) {
            step = tr("Finishing...");
        } else {
            if (job->counting_since < 0) {
                job->counting_since = now;
            }
            const double fraction = static_cast<double>(done) / static_cast<double>(total);
            const double counting = (now - job->counting_since) / 1000.0;
            if (fraction >= 0.01 && counting >= 5.0) {
                const double estimate = counting * (1.0 - fraction) / fraction;
                job->seconds_left =
                    job->seconds_left < 0 ? estimate : job->seconds_left * 0.9 + estimate * 0.1;
                step = tr("%1 left").arg(TimeLeft(job->seconds_left));
            }
        }
        const qint64 seconds = now / 1000;
        const QString elapsed = seconds >= 3600
                                    ? QStringLiteral("%1:%2:%3")
                                          .arg(seconds / 3600)
                                          .arg(seconds / 60 % 60, 2, 10, QLatin1Char('0'))
                                          .arg(seconds % 60, 2, 10, QLatin1Char('0'))
                                    : QStringLiteral("%1:%2")
                                          .arg(seconds / 60)
                                          .arg(seconds % 60, 2, 10, QLatin1Char('0'));
        QString text = tr("Elapsed: %1").arg(elapsed);
        if (job->counting_since >= 0 && now - job->counting_since >= 1000 && done < total) {
            const double rate = double(done) * 1000.0 / (now - job->counting_since);
            text += tr(" - %1 MB/s").arg(rate / (1024 * 1024), 0, 'f', 1);
        }
        if (!step.isEmpty()) {
            text += QStringLiteral(" - ") + step;
        }
        progress->SetByteProgress(done, total, text);
    });
    timer->start(200);
    progress->show();

    job->future = QtConcurrent::run([this, job] {
        std::vector<const char*> args;
        args.reserve(job->args.size());
        for (const auto& arg : job->args) {
            args.push_back(arg.c_str());
        }
        char error[1024]{};
        const auto code = nxformat_run(
            args.data(), args.size(),
            [](void* user, int is_error, const char* line) {
                auto& j = *static_cast<Job*>(user);
                if (is_error) {
                    if (j.args.front() == "extract" &&
                        QString::fromUtf8(line).startsWith(QStringLiteral("Warning:"))) {
                        std::scoped_lock lock{j.lines_mutex};
                        j.warnings.push_back(QString::fromUtf8(line));
                    }
                    return;
                }
                const auto fields = QString::fromUtf8(line).split(QLatin1Char('\t'));
                if (fields[0] == QStringLiteral("@TOTAL") && fields.size() >= 2) {
                    j.total = j.total.load() + fields[1].toULongLong();
                } else if (fields[0] == QStringLiteral("@PROGRESS") && fields.size() >= 2) {
                    j.written = fields[1].toULongLong();
                } else if (fields[0] == QStringLiteral("@ADDED") && fields.size() >= 4) {
                    std::scoped_lock lock{j.lines_mutex};
                    j.added.push_back(fields[1] + QLatin1Char(' ') + fields[2].toUpper() +
                                      QStringLiteral(" v") + fields[3]);
                } else if (fields[0] == QStringLiteral("@SKIPPED") && fields.size() >= 4) {
                    std::scoped_lock lock{j.lines_mutex};
                    auto entry = fields[1] + QLatin1Char(' ') + fields[2].toUpper() +
                                 QStringLiteral(" v") + fields[3];
                    if (!j.added.contains(entry)) {
                        j.skipped.push_back(std::move(entry));
                    }
                }
            },
            job.get(), job->cancel, error, sizeof(error));
        QMetaObject::invokeMethod(
            this,
            [this, job, code, message = QString::fromUtf8(error)] { Finished(job, code, message); },
            Qt::QueuedConnection);
    });
}

void NxTools::ReplyOriginal(Job& job, const QString& text) {
    job.future.waitForFinished();
    job.ReleaseSources();

    const auto& originals = job.originals;
    QStringList names;
    for (const auto& original : originals) {
        names.push_back(ToQString(original));
    }
    QString label;
    if (originals.size() > 1) {
        label = tr("Move the %1 original packages to the Recycle Bin").arg(originals.size());
    } else if (std::error_code ec; std::filesystem::is_directory(originals.front(), ec)) {
        label = tr("Move the original folder to the Recycle Bin:\n%1").arg(names.front());
    } else {
        label = tr("Move the original game to the Recycle Bin:\n%1").arg(names.front());
    }
    QmlMessageBox box(parent_widget, QmlMessageBox::Icon::Information, job.title, text,
                      QmlMessageBox::Ok | QmlMessageBox::Cancel);
    box.SetCheckBox(label);
    if (box.StandardButtonOf(box.Exec()) != QmlMessageBox::Ok || !box.IsChecked()) {
        emit ArchivesChanged();
        return;
    }
    if (!prepare_write()) {
        LOG_WARNING(Frontend, "Keeping conversion sources because archive writes are unavailable");
        emit ArchivesChanged();
        return;
    }

    while (!names.isEmpty()) {
        QStringList failed;
        QStringList errors;
        for (const auto& name : names) {
            QFile original(QDir::fromNativeSeparators(name));
            if (!original.moveToTrash()) {
                const auto error = original.errorString();
                LOG_WARNING(Frontend, "Could not move conversion source {} to the Recycle Bin: {}",
                            ToUtf8(name), ToUtf8(error));
                failed.push_back(name);
                errors.push_back(QStringLiteral("%1\n%2").arg(name, error));
            }
        }
        if (failed.isEmpty() ||
            QmlMessageBox::warning(
                parent_widget, job.title,
                tr("The following originals could not be moved to the Recycle Bin.") +
                    QStringLiteral("\n\n") + errors.join(QStringLiteral("\n\n")),
                QmlMessageBox::Retry | QmlMessageBox::Cancel,
                QmlMessageBox::Cancel) != QmlMessageBox::Retry) {
            break;
        }
        names = std::move(failed);
    }
    emit ArchiveWriteFinished();
}

QString NxTools::TimeLeft(double seconds) {
    const auto minutes = static_cast<qint64>(seconds / 60.0 + 0.5);
    if (seconds < 60.0) {
        return tr("less than a minute");
    }
    if (minutes < 60) {
        return tr("about %n minute(s)", nullptr, static_cast<int>(minutes));
    }
    return tr("about %1 h %2 min").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0'));
}

void NxTools::Finished(std::shared_ptr<Job> job, int code, QString error) {
    if (progress) {
        QObject::disconnect(progress, nullptr, this, nullptr);
        progress->Finish();
        progress->deleteLater();
        progress.clear();
    }
    running.reset();
    emit RunningChanged(false);
    const bool archive_write = job->WritesArchive();
    if (archive_write) {
        emit ArchiveWriteFinished();
    }

    const bool changed = !job->added.isEmpty();
    const QString kept =
        changed
            ? QStringLiteral("\n\n") +
                  tr("Already added to the archive: %1").arg(job->added.join(QStringLiteral(", ")))
            : QString{};
    switch (code) {
    case NXFORMAT_OK: {
        QString text = job->done_message;
        if (!job->originals.empty()) {
            ReplyOriginal(*job, text);
            break;
        }
        if (!job->added.isEmpty()) {
            text +=
                QStringLiteral("\n\n") + tr("Added: %1").arg(job->added.join(QStringLiteral(", ")));
        }
        if (!job->skipped.isEmpty()) {
            text += QStringLiteral("\n\n") +
                    tr("Already in the archive: %1").arg(job->skipped.join(QStringLiteral(", ")));
        }
        if (job->warnings.isEmpty()) {
            QmlMessageBox::information(parent_widget, job->title, text);
        } else {
            QmlMessageBox::warning(parent_widget, job->title,
                                   text + QStringLiteral("\n\n") +
                                       job->warnings.join(QLatin1Char('\n')));
        }
        if (!archive_write) {
            emit ArchivesChanged();
        }
        break;
    }
    case NXFORMAT_CANCELLED:
        if (changed) {
            QmlMessageBox::information(parent_widget, job->title, tr("Cancelled.") + kept);
        } else if (job->args.front() == "extract") {
            std::error_code ec;
            const bool kept_files = std::filesystem::exists(ToPath(job->args[2]), ec);
            QString text;
            if (ec) {
                text = tr("Cancelled. Could not check whether the partial extraction was "
                          "removed:\n%1")
                           .arg(ToQString(ToPath(job->args[2])));
            } else if (kept_files) {
                text = tr("Cancelled. The files already extracted were kept.");
            } else {
                text = tr("Cancelled. The partial extraction was removed.");
            }
            QmlMessageBox::information(parent_widget, job->title, text);
        } else {
            QmlMessageBox::information(parent_widget, job->title,
                                       tr("Cancelled. Nothing was changed on disk."));
        }
        break;
    default: {
        if (job->CanRetryWithoutRecipe(error)) {
            const auto answer = QmlMessageBox::question(
                parent_widget, job->title,
                tr("The operation failed because the rebuild recipe could not be kept:\n%1\n\n"
                   "Try again without the recipe? The game still runs from the NX archive, but "
                   "the original package cannot be rebuilt exactly from it.")
                        .arg(error) +
                    kept,
                QmlMessageBox::Retry | QmlMessageBox::Cancel, QmlMessageBox::Retry);
            if (answer == QmlMessageBox::Retry) {
                job->PrepareRetryWithoutRecipe();
                Start(std::move(job));
                break;
            }
        } else {
            QmlMessageBox::warning(parent_widget, job->title,
                                   tr("The operation failed:\n%1").arg(error) + kept);
        }
        break;
    }
    }
}
