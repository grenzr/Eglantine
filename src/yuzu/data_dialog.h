// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <string>
#include <vector>

#include <QString>
#include <QStringList>
#include <QVariantList>
#include "frontend_common/data_manager.h"
#include "qt_common/qt_string_lookup.h"
#include "yuzu/util/qml_dialog.h"

class DataDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QVariantList pages READ pages CONSTANT)
    Q_PROPERTY(QStringList sizes READ sizes NOTIFY sizesChanged)

public:
    using QDialog::open;

    explicit DataDialog(QWidget* parent = nullptr);
    ~DataDialog() override;

    [[nodiscard]] QVariantList pages() const;
    [[nodiscard]] QStringList sizes() const;

    Q_INVOKABLE void clear(int index);
    Q_INVOKABLE void open(int index);
    Q_INVOKABLE void upload(int index);
    Q_INVOKABLE void download(int index);
    Q_INVOKABLE void scan(int index);

signals:
    void sizesChanged();

private:
    struct Page {
        QString title;
        FrontendCommon::DataManager::DataDir dir;
        QtCommon::StringLookup::StringKey tooltip;
        QString export_name;
        QString size;
    };

    [[nodiscard]] const Page* PageAt(int index) const;
    [[nodiscard]] std::optional<std::string> SelectProfile(const Page& page) const;

    std::vector<Page> page_list;
};
