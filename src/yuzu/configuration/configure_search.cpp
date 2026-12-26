// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/configuration/configure_search.h"

#include <algorithm>
#include <utility>

#include <QCheckBox>
#include <QGroupBox>
#include <QLabel>
#include <QPalette>
#include <QRegularExpression>
#include <QStringList>
#include <QWidget>

#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"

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

QString GroupContext(QWidget* widget, QWidget* page) {
    for (QWidget* parent = widget->parentWidget(); parent != nullptr && parent != page;
         parent = parent->parentWidget()) {
        if (auto* group = qobject_cast<QGroupBox*>(parent)) {
            const QString title = CleanText(group->title());
            if (!title.isEmpty()) {
                return title;
            }
        }
    }
    return {};
}

}

SettingsSearch::SettingsSearch(QObject* parent) : QObject(parent) {}

SettingsSearch::~SettingsSearch() = default;

void SettingsSearch::SetPages(std::vector<Page> pages) {
    pages_ = std::move(pages);
    BuildIndex();
    RebuildResults();
}

void SettingsSearch::SetActivateHandler(std::function<void(int, int, QObject*)> handler) {
    activate_handler_ = std::move(handler);
}

void SettingsSearch::SetPalette(const QPalette& palette) {
    input_color_ = palette.color(QPalette::Base);
    text_color_ = palette.color(QPalette::Text);
    placeholder_color_ = palette.color(QPalette::PlaceholderText);
    border_color_ = palette.color(QPalette::Mid);
    accent_color_ = palette.color(QPalette::Highlight);
    panel_color_ = palette.color(QPalette::Window);
    result_hover_color_ = palette.color(QPalette::AlternateBase);
    emit colorsChanged();
}

void SettingsSearch::BuildIndex() {
    entries_.clear();
    for (const Page& page : pages_) {
        if (page.page == nullptr) {
            continue;
        }
        const QString base_path =
            page.categoryName + QStringLiteral(" > ") + page.tabName;
        const auto add_entry = [&](QString title, const QString& description, QWidget* target) {
            title = CleanText(title);
            if (title.isEmpty() || title.size() > 120) {
                return;
            }
            const QString group = GroupContext(target, page.page);
            QString path = base_path;
            if (!group.isEmpty() && group.compare(page.tabName, Qt::CaseInsensitive) != 0) {
                path += QStringLiteral(" > ") + group;
            }
            Entry entry;
            entry.category = page.category;
            entry.tab = page.tab;
            entry.target = target;
            entry.title = title;
            entry.path = path;
            entry.title_lower = title.toLower();
            entry.search_lower =
                (title + QLatin1Char(' ') + description + QLatin1Char(' ') + path).toLower();
            entries_.push_back(std::move(entry));
        };
        const auto add_row = [&](QString title, const QString& description, QObject* target,
                                 const QString& group) {
            title = CleanText(title);
            if (title.isEmpty() || title.size() > 120) {
                return;
            }
            QString path = base_path;
            if (!group.isEmpty() && group.compare(page.tabName, Qt::CaseInsensitive) != 0) {
                path += QStringLiteral(" > ") + group;
            }
            Entry entry;
            entry.category = page.category;
            entry.tab = page.tab;
            entry.target = target;
            entry.title = title;
            entry.path = path;
            entry.title_lower = title.toLower();
            entry.search_lower =
                (title + QLatin1Char(' ') + description + QLatin1Char(' ') + path).toLower();
            entries_.push_back(std::move(entry));
        };

        const auto shared_widgets = page.page->findChildren<ConfigurationShared::Widget*>();
        for (ConfigurationShared::Widget* widget : shared_widgets) {
            QString title;
            if (widget->checkbox != nullptr) {
                title = widget->checkbox->text();
            }
            if (title.isEmpty()) {
                const auto labels = widget->findChildren<QLabel*>();
                for (QLabel* label : labels) {
                    const QString text = CleanText(label->text());
                    if (!text.isEmpty()) {
                        title = text;
                        break;
                    }
                }
            }
            add_entry(title, CleanText(widget->toolTip()), widget);
        }
        const auto rows = page.page->findChildren<ConfigurationShared::SettingRow*>();
        for (ConfigurationShared::SettingRow* row : rows) {
            add_row(row->searchTitle(), CleanText(row->displayToolTip()), row, row->searchGroup());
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
    if (activate_handler_) {
        activate_handler_(entry.category, entry.tab, entry.target.data());
    }
}
