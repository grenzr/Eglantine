// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <vector>

#include <QStringList>
#include <QVariantList>

#include "core/file_sys/vfs/vfs_types.h"
#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

class ConfigurePerGameAddons : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList addons READ addons NOTIFY addonsChanged)
    Q_PROPERTY(bool listEnabled READ listEnabled CONSTANT)
    Q_PROPERTY(int sortColumn READ sortColumn NOTIFY addonsChanged)
    Q_PROPERTY(bool sortAscending READ sortAscending NOTIFY addonsChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY addonsChanged)
    Q_PROPERTY(bool canOpenSelected READ canOpenSelected NOTIFY addonsChanged)

public:
    explicit ConfigurePerGameAddons(Core::System& system_, QWidget* parent = nullptr);
    ~ConfigurePerGameAddons() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    void LoadFromFile(FileSys::VirtualFile file_);

    void SetTitleId(u64 id);

    [[nodiscard]] QVariantList addons() const;
    [[nodiscard]] bool listEnabled() const;
    [[nodiscard]] int sortColumn() const {
        return sort_column;
    }
    [[nodiscard]] bool sortAscending() const {
        return sort_ascending;
    }
    [[nodiscard]] int selectedCount() const;
    [[nodiscard]] bool canOpenSelected() const;

    Q_INVOKABLE void setChecked(int index, bool checked);
    Q_INVOKABLE void select(int index, bool toggle, bool extend);
    Q_INVOKABLE bool prepareContextMenu(int index);
    Q_INVOKABLE void deleteSelected();
    Q_INVOKABLE void openSelectedInFileManager();
    Q_INVOKABLE void sortBy(int column);
    Q_INVOKABLE void installModFolder();
    Q_INVOKABLE void installModZip();

public slots:
    void InstallMods(const QStringList& mods);
    void InstallModPath(const QString& path, const QString& fallbackName = {});

signals:
    void addonsChanged();

private:
    struct Addon {
        QString name;
        QString version;
        QString location;
        u32 numeric_version{};
        bool is_update{};
        bool checked{};
        bool selected{};
    };

    void LoadConfiguration();
    void AddonDeleteRequested(const std::vector<size_t>& selected);
    [[nodiscard]] std::vector<size_t> SelectedIndices() const;
    void Sort();

    FileSys::VirtualFile file;
    u64 title_id{};

    std::vector<Addon> addon_list;
    int anchor{-1};
    int sort_column{-1};
    bool sort_ascending{true};

    Core::System& system;
};
