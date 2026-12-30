// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/data_dialog.h"

#include <QDesktopServices>
#include <QFutureWatcher>
#include <QPointer>
#include <QUrl>
#include <QVariantMap>
#include <QtConcurrentRun>

#include "qt_common/util/content.h"
#include "yuzu/util/util.h"

DataDialog::DataDialog(QWidget* parent) : QmlDialog(parent) {
    using FrontendCommon::DataManager::DataDir;
    namespace Lookup = QtCommon::StringLookup;
    setObjectName(QStringLiteral("dataDialog"));
    setWindowTitle(tr("Data Manager"));
    setMinimumSize(300, 320);

    page_list = {
        {tr("Shaders"), DataDir::Shaders, Lookup::DataManagerShadersTooltip,
         QStringLiteral("Shaders"), {}},
        {tr("User NAND"), DataDir::UserNand, Lookup::DataManagerUserNandTooltip,
         QStringLiteral("UserNand"), {}},
        {tr("System NAND"), DataDir::SysNand, Lookup::DataManagerSysNandTooltip,
         QStringLiteral("SysNand"), {}},
        {tr("Mods"), DataDir::Mods, Lookup::DataManagerModsTooltip, QStringLiteral("Mods"), {}},
        {tr("Saves"), DataDir::Saves, Lookup::DataManagerSavesTooltip, QStringLiteral("Saves"),
         {}},
    };

    LoadQml(QUrl{QStringLiteral("qrc:/qml/DataManager.qml")});
    for (int i = 0; i < static_cast<int>(page_list.size()); ++i) {
        scan(i);
    }
}

DataDialog::~DataDialog() = default;

QVariantList DataDialog::pages() const {
    QVariantList list;
    for (const Page& page : page_list) {
        list.append(QVariantMap{{QStringLiteral("title"), page.title},
                                {QStringLiteral("tooltip"),
                                 QtCommon::StringLookup::Lookup(page.tooltip)}});
    }
    return list;
}

QStringList DataDialog::sizes() const {
    QStringList list;
    for (const Page& page : page_list) {
        list.append(page.size);
    }
    return list;
}

const DataDialog::Page* DataDialog::PageAt(int index) const {
    if (index < 0 || index >= static_cast<int>(page_list.size())) {
        return nullptr;
    }
    return &page_list[static_cast<std::size_t>(index)];
}

std::optional<std::string> DataDialog::SelectProfile(const Page& page) const {
    std::string user_id{};
    if (page.dir == FrontendCommon::DataManager::DataDir::Saves) {
        user_id = GetProfileIDString();
        if (user_id.empty()) {
            return std::nullopt;
        }
    }
    return user_id;
}

void DataDialog::clear(int index) {
    const Page* page = PageAt(index);
    if (page == nullptr) {
        return;
    }
    const auto user_id = SelectProfile(*page);
    if (!user_id) {
        return;
    }
    QtCommon::Content::ClearDataDir(page->dir, *user_id);
    scan(index);
}

void DataDialog::open(int index) {
    const Page* page = PageAt(index);
    if (page == nullptr) {
        return;
    }
    const auto user_id = SelectProfile(*page);
    if (!user_id) {
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(
        FrontendCommon::DataManager::GetDataDirString(page->dir, *user_id))));
}

void DataDialog::upload(int index) {
    const Page* page = PageAt(index);
    if (page == nullptr) {
        return;
    }
    const auto user_id = SelectProfile(*page);
    if (!user_id) {
        return;
    }
    QtCommon::Content::ExportDataDir(page->dir, *user_id, page->export_name);
}

void DataDialog::download(int index) {
    const Page* page = PageAt(index);
    if (page == nullptr) {
        return;
    }
    const auto user_id = SelectProfile(*page);
    if (!user_id) {
        return;
    }
    QPointer<DataDialog> self{this};
    QtCommon::Content::ImportDataDir(page->dir, *user_id, [self, index] {
        if (self) {
            self->scan(index);
        }
    });
}

void DataDialog::scan(int index) {
    if (PageAt(index) == nullptr) {
        return;
    }
    auto& page = page_list[static_cast<std::size_t>(index)];
    page.size = tr("Calculating...");
    emit sizesChanged();

    auto* watcher = new QFutureWatcher<u64>(this);
    connect(watcher, &QFutureWatcher<u64>::finished, this, [this, watcher, index] {
        page_list[static_cast<std::size_t>(index)].size = QString::fromStdString(
            FrontendCommon::DataManager::ReadableBytesSize(watcher->result()));
        emit sizesChanged();
        watcher->deleteLater();
    });
    const auto dir = page.dir;
    watcher->setFuture(
        QtConcurrent::run([dir] { return FrontendCommon::DataManager::DataDirSize(dir); }));
}
