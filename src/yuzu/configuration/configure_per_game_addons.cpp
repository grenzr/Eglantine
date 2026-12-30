// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <filesystem>
#include <memory>
#include <utility>

#include <fmt/format.h>

#include <QDesktopServices>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStringBuilder>
#include <QString>
#include <QUrl>
#include <QVariantMap>

#include "common/common_types.h"
#include "common/fs/fs.h"
#include "common/fs/path_util.h"
#include "core/core.h"
#include "core/file_sys/patch_manager.h"
#include "core/loader/loader.h"
#include "core/loader/nx.h"
#include "frontend_common/mod_manager.h"
#include "qt_common/abstract/frontend.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/util/mod.h"
#include "yuzu/configuration/addon/mod_select_dialog.h"
#include "yuzu/configuration/configure_per_game_addons.h"

ConfigurePerGameAddons::ConfigurePerGameAddons(Core::System& system_, QWidget* parent)
    : QmlTab(nullptr, parent), system{system_} {
    setAccessibleName(tr("Add-Ons"));
    AddSearchItem(tr("Mods, Updates & DLCs"), tr("Add-Ons"),
                  tr("Enable, disable, or import game patches, updates, DLCs, and mods"));
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigurePerGameAddons.qml")));
}

ConfigurePerGameAddons::~ConfigurePerGameAddons() = default;

bool ConfigurePerGameAddons::listEnabled() const {
    return !system.IsPoweredOn();
}

QVariantList ConfigurePerGameAddons::addons() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(addon_list.size()));
    for (const Addon& addon : addon_list) {
        QVariantMap entry;
        entry.insert(QStringLiteral("name"), addon.name);
        entry.insert(QStringLiteral("version"), addon.version);
        entry.insert(QStringLiteral("checked"), addon.checked);
        entry.insert(QStringLiteral("selected"), addon.selected);
        list.push_back(entry);
    }
    return list;
}

int ConfigurePerGameAddons::selectedCount() const {
    return static_cast<int>(SelectedIndices().size());
}

bool ConfigurePerGameAddons::canOpenSelected() const {
    const auto selected = SelectedIndices();
    return selected.size() == 1 && QFileInfo::exists(addon_list[selected.front()].location);
}

std::vector<size_t> ConfigurePerGameAddons::SelectedIndices() const {
    std::vector<size_t> selected;
    for (size_t i = 0; i < addon_list.size(); ++i) {
        if (addon_list[i].selected) {
            selected.push_back(i);
        }
    }
    return selected;
}

void ConfigurePerGameAddons::setChecked(int index, bool checked) {
    if (index < 0 || index >= static_cast<int>(addon_list.size()) || !listEnabled()) {
        return;
    }
    Addon& addon = addon_list[static_cast<size_t>(index)];
    if (addon.checked == checked) {
        return;
    }
    addon.checked = checked;
    if (checked && addon.is_update) {
        for (Addon& other : addon_list) {
            if (&other != &addon && other.is_update) {
                other.checked = false;
            }
        }
    }
    emit addonsChanged();
}

void ConfigurePerGameAddons::select(int index, bool toggle, bool extend) {
    if (index < 0 || index >= static_cast<int>(addon_list.size())) {
        return;
    }
    if (extend && anchor >= 0) {
        const int low = std::min(anchor, index);
        const int high = std::max(anchor, index);
        for (int i = 0; i < static_cast<int>(addon_list.size()); ++i) {
            addon_list[static_cast<size_t>(i)].selected =
                (toggle && addon_list[static_cast<size_t>(i)].selected) || (i >= low && i <= high);
        }
    } else if (toggle) {
        addon_list[static_cast<size_t>(index)].selected =
            !addon_list[static_cast<size_t>(index)].selected;
        anchor = index;
    } else {
        for (size_t i = 0; i < addon_list.size(); ++i) {
            addon_list[i].selected = static_cast<int>(i) == index;
        }
        anchor = index;
    }
    emit addonsChanged();
}

bool ConfigurePerGameAddons::prepareContextMenu(int index) {
    if (index >= 0 && index < static_cast<int>(addon_list.size()) && SelectedIndices().empty()) {
        addon_list[static_cast<size_t>(index)].selected = true;
        anchor = index;
        emit addonsChanged();
    }
    return !SelectedIndices().empty();
}

void ConfigurePerGameAddons::deleteSelected() {
    AddonDeleteRequested(SelectedIndices());
}

void ConfigurePerGameAddons::openSelectedInFileManager() {
    const auto selected = SelectedIndices();
    if (selected.size() != 1) {
        return;
    }
    const QString location = addon_list[selected.front()].location;
    if (QFileInfo::exists(location)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(location));
    }
}

void ConfigurePerGameAddons::sortBy(int column) {
    if (column != 0 && column != 1) {
        return;
    }
    if (sort_column == column) {
        sort_ascending = !sort_ascending;
    } else {
        sort_column = column;
        sort_ascending = true;
    }
    Sort();
    emit addonsChanged();
}

void ConfigurePerGameAddons::Sort() {
    if (sort_column < 0) {
        return;
    }
    std::ranges::stable_sort(addon_list, [this](const Addon& lhs, const Addon& rhs) {
        const QString& left = sort_column == 0 ? lhs.name : lhs.version;
        const QString& right = sort_column == 0 ? rhs.name : rhs.version;
        const int order = QString::localeAwareCompare(left, right);
        return sort_ascending ? order < 0 : order > 0;
    });
    anchor = -1;
}

void ConfigurePerGameAddons::SetConfiguration() {
    LoadConfiguration();
}

void ConfigurePerGameAddons::ApplyConfiguration() {
    std::vector<std::string> disabled_addons;

    for (const Addon& addon : addon_list) {
        if (addon.checked) {
            continue;
        }
        if (addon.numeric_version != 0 && addon.name == QStringLiteral("Update")) {
            disabled_addons.push_back(fmt::format("Update@{}", addon.numeric_version));
        } else {
            disabled_addons.push_back(addon.name.toStdString());
        }
    }

    auto current = Settings::values.disabled_addons[title_id];
    std::sort(disabled_addons.begin(), disabled_addons.end());
    std::sort(current.begin(), current.end());
    if (disabled_addons != current) {
        UISettings::values.is_game_list_reload_pending = true;
        Common::FS::RemoveFile(Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) /
                               "game_list" / fmt::format("{:016X}.pv.txt", title_id));
    }

    Settings::values.disabled_addons[title_id] = disabled_addons;
}

void ConfigurePerGameAddons::LoadFromFile(FileSys::VirtualFile file_) {
    file = std::move(file_);
    LoadConfiguration();
}

void ConfigurePerGameAddons::SetTitleId(u64 id) {
    this->title_id = id;
}

void ConfigurePerGameAddons::InstallMods(const QStringList& mods) {
    QStringList failed;
    for (const auto& mod : mods) {
        const std::filesystem::path path{mod.toStdU16String()};
        if (FrontendCommon::InstallMod(path, title_id, true) == FrontendCommon::Failed) {
            failed << QFileInfo(mod).baseName();
        }
    }

    if (failed.empty()) {
        QtCommon::Frontend::Information(tr("Mod Install Succeeded"),
                                        tr("Successfully installed all mods."));

        LoadConfiguration();

        UISettings::values.is_game_list_reload_pending.exchange(true);
    } else {
        QtCommon::Frontend::Critical(
            tr("Mod Install Failed"),
            tr("Failed to install the following mods:\n\t%1\nCheck the log for details.")
                .arg(failed.join(QStringLiteral("\n\t"))));
    }
}

void ConfigurePerGameAddons::InstallModPath(const QString& path, const QString& fallbackName) {
    const auto mods = QtCommon::Mod::GetModFolders(path, fallbackName);

    if (mods.size() > 1) {
        auto* dialog = new ModSelectDialog(mods, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &ModSelectDialog::modsSelected, this, &ConfigurePerGameAddons::InstallMods);
        dialog->show();
    } else if (!mods.empty()) {
        InstallMods(mods);
    }
}

void ConfigurePerGameAddons::installModFolder() {
    const auto path = QtCommon::Frontend::GetExistingDirectory(
        tr("Mod Folder"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    if (path.isEmpty()) {
        return;
    }

    InstallModPath(path);
}

void ConfigurePerGameAddons::installModZip() {
    const auto path = QtCommon::Frontend::GetOpenFileName(
        tr("Zipped Mod Location"),
        QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
        tr("Zipped Archives (*.zip)"));
    if (path.isEmpty()) {
        return;
    }

    const QString extracted = QtCommon::Mod::ExtractMod(path);
    if (!extracted.isEmpty())
        InstallModPath(extracted, QFileInfo(path).baseName());
}

void ConfigurePerGameAddons::AddonDeleteRequested(const std::vector<size_t>& selected) {
    std::vector<size_t> filtered;
    for (const size_t index : selected) {
        if (!addon_list[index].location.isEmpty())
            filtered.push_back(index);
    }

    if (filtered.empty()) {
        QtCommon::Frontend::Critical(tr("Invalid Selection"),
                                     tr("Only mods, cheats, and patches can be deleted.\nTo delete "
                                        "NAND-installed updates, right-click the game in the game "
                                        "list and click Remove -> Remove Installed Update."));
        return;
    }

    const auto header = tr("You are about to delete the following installed mods:\n");
    QString selected_str;
    for (const size_t index : filtered) {
        selected_str = selected_str % addon_list[index].name % QStringLiteral("\n");
    }

    const auto footer = tr("\nOnce deleted, these can NOT be recovered. Are you 100% sure "
                           "you want to delete them?");

    QString caption = header % selected_str % footer;

    auto choice = QtCommon::Frontend::Warning(tr("Delete add-on(s)?"), caption,
                                              QtCommon::Frontend::StandardButton::Yes |
                                                  QtCommon::Frontend::StandardButton::No);

    if (choice == QtCommon::Frontend::StandardButton::No)
        return;

    for (const size_t index : filtered) {
        std::filesystem::remove_all(addon_list[index].location.toStdString());
    }

    QtCommon::Frontend::Information(tr("Successfully deleted"),
                                    tr("Successfully deleted all selected mods."));

    LoadConfiguration();

    UISettings::values.is_game_list_reload_pending.exchange(true);
}

void ConfigurePerGameAddons::LoadConfiguration() {
    if (file == nullptr) {
        return;
    }

    const auto loader = Loader::GetLoader(system, file);
    if (!loader) {
        return;
    }
    const auto content =
        Loader::AppLoader_NX::ContentForGame(system.GetContentProviderUnion(), loader.get());
    const FileSys::PatchManager pm{title_id, system.GetFileSystemController(), content};

    FileSys::VirtualFile update_raw;
    loader->ReadUpdateRaw(update_raw);

    std::vector<std::pair<u64, u32>> packed_add_ons;
    loader->ReadAddOnContent(packed_add_ons);

    const auto& disabled = Settings::values.disabled_addons[title_id];

    addon_list.clear();
    anchor = -1;

    std::vector<FileSys::Patch> patches = pm.GetPatches(update_raw, packed_add_ons);

    bool has_enabled_update = false;

    for (const auto& patch : patches) {
        Addon addon;
        addon.name = QString::fromStdString(patch.name);
        addon.version = QString::fromStdString(patch.version);

        const bool is_external_update = patch.type == FileSys::PatchType::Update &&
                                        patch.source == FileSys::PatchSource::External &&
                                        patch.numeric_version != 0;

        const bool is_mod = patch.type == FileSys::PatchType::Mod;

        if (is_external_update) {
            addon.numeric_version = static_cast<u32>(patch.numeric_version);
        } else if (is_mod) {
            addon.location = QString::fromStdString(patch.location);
        }

        bool patch_disabled = false;
        if (is_external_update) {
            std::string disabled_key = fmt::format("Update@{}", patch.numeric_version);
            patch_disabled =
                std::find(disabled.begin(), disabled.end(), disabled_key) != disabled.end();
        } else {
            patch_disabled = std::find(disabled.begin(), disabled.end(),
                                       addon.name.toStdString()) != disabled.end();
        }

        bool should_enable = !patch_disabled;

        if (patch.type == FileSys::PatchType::Update) {
            if (should_enable) {
                if (has_enabled_update) {
                    should_enable = false;
                } else {
                    has_enabled_update = true;
                }
            }
            addon.is_update = true;
        }

        addon.checked = should_enable;
        addon_list.push_back(std::move(addon));
    }

    Sort();
    emit addonsChanged();
}
