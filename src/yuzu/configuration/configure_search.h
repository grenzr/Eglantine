// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <vector>

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>

namespace ConfigurationShared {
class SettingsFrame;
}
class QWidget;

class SettingsSearch : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    Q_PROPERTY(int resultCount READ resultCount NOTIFY resultsChanged)
    Q_PROPERTY(bool resultsVisible READ resultsVisible NOTIFY resultsVisibleChanged)

public:
    struct Page {
        int category = 0;
        int tab = 0;
        QString categoryName;
        QString tabName;
        QWidget* page = nullptr;
    };

    explicit SettingsSearch(QObject* parent = nullptr);
    ~SettingsSearch() override;

    void SetPages(std::vector<Page> pages);
    void Attach(ConfigurationShared::SettingsFrame* frame);

    [[nodiscard]] QString query() const {
        return query_;
    }
    void setQuery(const QString& query);
    [[nodiscard]] QVariantList results() const {
        return result_list_;
    }
    [[nodiscard]] int resultCount() const {
        return static_cast<int>(results_.size());
    }
    [[nodiscard]] bool resultsVisible() const {
        return results_visible_;
    }

    Q_INVOKABLE void clear();
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void showResults();
    Q_INVOKABLE void activate(int index);

signals:
    void queryChanged();
    void resultsChanged();
    void resultsVisibleChanged();

private:
    struct Entry {
        int category = 0;
        int tab = 0;
        QPointer<QObject> target;
        QString anchor;
        QString title;
        QString path;
        QString title_lower;
        QString search_lower;
    };

    void BuildIndex();
    void RebuildResults();
    void SetResultsVisible(bool visible);

    std::vector<Page> pages_;
    std::vector<Entry> entries_;
    std::vector<Entry> results_;
    QPointer<ConfigurationShared::SettingsFrame> frame_;
    QVariantList result_list_;
    QString query_;
    bool results_visible_ = false;
};
