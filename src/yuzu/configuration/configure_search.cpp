// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/configuration/configure_search.h"

#include <algorithm>
#include <utility>

#include <QQuickItem>
#include <QQuickWidget>
#include <QRegularExpression>
#include <QStringList>
#include <QTimer>
#include <QWidget>

#include "yuzu/configuration/qml_tab.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/settings_frame.h"

namespace {

QString CleanText(const QString& text) {
    if (text.isEmpty()) {
        return {};
    }
    QString clean = text;
    clean.replace(QStringLiteral("&&"), QStringLiteral("\x01"));
    clean.remove(u'&');
    clean.replace(QChar{1}, u'&');
    clean.replace(u'\n', u' ');
    clean.replace(u'\r', u' ');
    clean.replace(u'\t', u' ');
    return clean.simplified();
}

}

SettingsSearch::SettingsSearch(QObject* parent) : QObject(parent) {}

SettingsSearch::~SettingsSearch() = default;

void SettingsSearch::SetPages(std::vector<Page> pages) {
    pages_ = std::move(pages);
    BuildIndex();
    RebuildResults();
}

void SettingsSearch::Attach(ConfigurationShared::SettingsFrame* frame) {
    frame_ = frame;
    connect(this, &SettingsSearch::resultsVisibleChanged, frame,
            &ConfigurationShared::SettingsFrame::UpdateSearchPopup);
    connect(this, &SettingsSearch::resultsChanged, frame,
            &ConfigurationShared::SettingsFrame::UpdateSearchPopup);
    connect(frame, &ConfigurationShared::SettingsFrame::currentChanged, this,
            &SettingsSearch::dismiss);
}

void SettingsSearch::BuildIndex() {
    entries_.clear();
    for (const Page& page : pages_) {
        if (page.page == nullptr) {
            continue;
        }
        const QString base_path =
            page.categoryName.compare(page.tabName, Qt::CaseInsensitive) == 0
                ? page.categoryName
                : page.categoryName + QStringLiteral(" > ") + page.tabName;
        const auto add_row = [&](QString title, const QString& description, QObject* target,
                                 const QString& group, const QString& anchor) {
            title = CleanText(title);
            if (title.isEmpty() || title.size() > 120) {
                return;
            }
            QString path = base_path;
            if (!group.isEmpty() && group.compare(page.tabName, Qt::CaseInsensitive) != 0 &&
                group.compare(page.categoryName, Qt::CaseInsensitive) != 0) {
                path += QStringLiteral(" > ") + group;
            }
            Entry entry;
            entry.category = page.category;
            entry.tab = page.tab;
            entry.target = target;
            entry.anchor = anchor;
            entry.title = title;
            entry.path = path;
            entry.title_lower = title.toLower();
            entry.search_lower =
                (title + QLatin1Char(' ') + description + QLatin1Char(' ') + path).toLower();
            entries_.push_back(std::move(entry));
        };

        const auto rows = page.page->findChildren<ConfigurationShared::SettingRow*>();
        for (ConfigurationShared::SettingRow* row : rows) {
            add_row(row->searchTitle(), CleanText(row->displayToolTip()), row, row->searchGroup(),
                    QString{});
        }

        if (auto* qml_tab = qobject_cast<ConfigurationShared::QmlTab*>(page.page)) {
            for (const auto& item : qml_tab->SearchItems()) {
                add_row(item.title, CleanText(item.description), qml_tab, item.group, item.anchor);
            }
        }
    }
}

void SettingsSearch::RebuildResults() {
    results_.clear();
    const QString query = query_.trimmed().toLower();
    if (!query.isEmpty()) {
        const QStringList terms =
            query.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        struct ScoredEntry {
            int score = 0;
            const Entry* entry = nullptr;
        };
        std::vector<ScoredEntry> scored;
        scored.reserve(entries_.size());
        for (const Entry& entry : entries_) {
            bool matches = true;
            int score = 0;
            for (const QString& term : terms) {
                if (!entry.search_lower.contains(term)) {
                    matches = false;
                    break;
                }
                if (entry.title_lower == term) {
                    score += 100;
                } else if (entry.title_lower.startsWith(term)) {
                    score += 60;
                } else if (entry.title_lower.contains(term)) {
                    score += 30;
                } else {
                    score += 8;
                }
            }
            if (!matches) {
                continue;
            }
            if (entry.title_lower == query) {
                score += 200;
            } else if (entry.title_lower.startsWith(query)) {
                score += 80;
            }
            scored.push_back({score, &entry});
        }
        std::sort(scored.begin(), scored.end(), [](const ScoredEntry& lhs, const ScoredEntry& rhs) {
            if (lhs.score != rhs.score) {
                return lhs.score > rhs.score;
            }
            if (lhs.entry->title_lower != rhs.entry->title_lower) {
                return lhs.entry->title_lower < rhs.entry->title_lower;
            }
            return lhs.entry->path < rhs.entry->path;
        });
        const size_t limit = std::min<size_t>(scored.size(), 60);
        results_.reserve(limit);
        for (size_t i = 0; i < limit; ++i) {
            results_.push_back(*scored[i].entry);
        }
    }
    result_list_.clear();
    result_list_.reserve(static_cast<qsizetype>(results_.size()));
    for (const Entry& entry : results_) {
        QVariantMap item;
        item.insert(QStringLiteral("title"), entry.title);
        item.insert(QStringLiteral("path"), entry.path);
        result_list_.push_back(std::move(item));
    }
    emit resultsChanged();
}

void SettingsSearch::SetResultsVisible(bool visible) {
    if (results_visible_ == visible) {
        return;
    }
    results_visible_ = visible;
    emit resultsVisibleChanged();
}

void SettingsSearch::setQuery(const QString& query) {
    if (query_ == query) {
        return;
    }
    query_ = query;
    RebuildResults();
    emit queryChanged();
    SetResultsVisible(!query_.trimmed().isEmpty());
}

void SettingsSearch::clear() {
    if (query_.isEmpty()) {
        SetResultsVisible(false);
        return;
    }
    setQuery(QString{});
}

void SettingsSearch::dismiss() {
    SetResultsVisible(false);
}

void SettingsSearch::showResults() {
    if (!query_.trimmed().isEmpty()) {
        SetResultsVisible(true);
    }
}

void SettingsSearch::activate(int index) {
    if (index < 0 || index >= static_cast<int>(results_.size())) {
        return;
    }
    const Entry entry = results_[index];
    SetResultsVisible(false);
    if (!frame_) {
        return;
    }
    frame_->Select(entry.category, entry.tab);
    QTimer::singleShot(0, frame_, [target = entry.target, anchor = entry.anchor] {
        auto* row = qobject_cast<ConfigurationShared::SettingRow*>(target.data());
        QQuickWidget* view = nullptr;
        if (row != nullptr) {
            row->highlight();
            for (QObject* parent = row->parent(); parent && !view; parent = parent->parent()) {
                view = qobject_cast<QQuickWidget*>(parent);
            }
        } else if (auto* tab = qobject_cast<ConfigurationShared::QmlTab*>(target.data())) {
            view = tab->QuickView();
        }
        if (!view || !view->rootObject()) {
            return;
        }
        view->setFocus(Qt::OtherFocusReason);
        if (row != nullptr) {
            QMetaObject::invokeMethod(view->rootObject(), "revealSetting",
                                      Q_ARG(QVariant, QVariant::fromValue(target.data())));
        } else if (!anchor.isEmpty()) {
            QMetaObject::invokeMethod(view->rootObject(), "revealAnchor", Q_ARG(QVariant, anchor));
        }
    });
}
