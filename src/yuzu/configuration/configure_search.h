// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>

class QPalette;
class QWidget;

class SettingsSearch : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    Q_PROPERTY(int resultCount READ resultCount NOTIFY resultsChanged)
    Q_PROPERTY(bool resultsVisible READ resultsVisible NOTIFY resultsVisibleChanged)
    Q_PROPERTY(QColor inputColor READ inputColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor textColor READ textColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor placeholderColor READ placeholderColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor borderColor READ borderColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor accentColor READ accentColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor panelColor READ panelColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor resultHoverColor READ resultHoverColor NOTIFY colorsChanged)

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
    void SetActivateHandler(std::function<void(int, int, QObject*)> handler);
    void SetPalette(const QPalette& palette);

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

    [[nodiscard]] QColor inputColor() const {
        return input_color_;
    }
    [[nodiscard]] QColor textColor() const {
        return text_color_;
    }
    [[nodiscard]] QColor placeholderColor() const {
        return placeholder_color_;
    }
    [[nodiscard]] QColor borderColor() const {
        return border_color_;
    }
    [[nodiscard]] QColor accentColor() const {
        return accent_color_;
    }
    [[nodiscard]] QColor panelColor() const {
        return panel_color_;
    }
    [[nodiscard]] QColor resultHoverColor() const {
        return result_hover_color_;
    }

    Q_INVOKABLE void clear();
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void showResults();
    Q_INVOKABLE void activate(int index);

signals:
    void queryChanged();
    void resultsChanged();
    void resultsVisibleChanged();
    void colorsChanged();

private:
    struct Entry {
        int category = 0;
        int tab = 0;
        QPointer<QObject> target;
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
    std::function<void(int, int, QObject*)> activate_handler_;
    QVariantList result_list_;
    QString query_;
    bool results_visible_ = false;
    QColor input_color_;
    QColor text_color_;
    QColor placeholder_color_;
    QColor border_color_;
    QColor accent_color_;
    QColor panel_color_;
    QColor result_hover_color_;
};
