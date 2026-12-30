// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <vector>

#include <QPalette>
#include <QString>
#include <QUrl>
#include <QWidget>

#include "yuzu/configuration/configuration_shared.h"
#include "yuzu/configuration/settings_theme.h"

class QEvent;
class QQmlComponent;
class QQuickWidget;

namespace ConfigurationShared {

class QmlTab : public Tab {
    Q_OBJECT

public:
    struct SearchItem {
        QString title;
        QString group;
        QString description;
        QString anchor;
    };

    explicit QmlTab(std::shared_ptr<std::vector<Tab*>> group, QWidget* parent = nullptr);
    ~QmlTab() override;

    static void PreparePage(QWidget* page);

    [[nodiscard]] const std::vector<SearchItem>& SearchItems() const {
        return search_items_;
    }
    [[nodiscard]] QQuickWidget* QuickView() const {
        return view_.get();
    }

protected:
    void Expose(const QString& name, QObject* object);
    void LoadQml(const QUrl& source);
    void AddSearchItem(QString title, QString group, QString description = {},
                       QString anchor = {});
    void ClearSearchItems();
    [[nodiscard]] QQuickWidget* View() const {
        return view_.get();
    }
    [[nodiscard]] SettingsTheme& Theme() {
        return theme_;
    }

    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void RefreshPalette();
    void LoadPendingQml();

    SettingsTheme theme_;
    std::unique_ptr<QQuickWidget> view_;
    std::vector<SearchItem> search_items_;
    QUrl source_;
    std::unique_ptr<QQmlComponent> pending_;
    bool loaded_{};
};

}
