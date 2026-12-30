// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <unordered_map>
#include <vector>

#include <QObject>
#include <QPointer>
#include <QMetaProperty>
#include <QVariant>
#include <QRect>
#include <QString>

#include "yuzu/configuration/profile_sidebar.h"
#include <QStringList>
#include <QVariantList>

#include "yuzu/configuration/settings_theme.h"

class QDialog;
class QQuickImageProvider;
class QQuickWidget;
class QStackedWidget;
class QWidget;
class SettingsSearch;

namespace ConfigurationShared {

class SettingsFrame : public QObject {
    Q_OBJECT

    Q_PROPERTY(QStringList categories READ categories NOTIFY structureChanged)
    Q_PROPERTY(QVariantList categoryItems READ categoryItems NOTIFY structureChanged)
    Q_PROPERTY(QStringList tabs READ tabs NOTIFY currentChanged)
    Q_PROPERTY(QString currentCategoryName READ currentCategoryName NOTIFY currentChanged)
    Q_PROPERTY(int currentCategory READ currentCategory NOTIFY currentChanged)
    Q_PROPERTY(int currentTab READ currentTab NOTIFY currentChanged)
    Q_PROPERTY(bool reminderVisible READ reminderVisible NOTIFY reminderChanged)
    Q_PROPERTY(bool searchVisible READ searchVisible CONSTANT)
    Q_PROPERTY(QObject* gameHeader READ gameHeader NOTIFY gameHeaderChanged)
    Q_PROPERTY(QObject* profileManager READ profileManager NOTIFY profileManagerChanged)

public:
    static constexpr int SidebarWidth = 260;
    static constexpr int DefaultWidth = SidebarWidth + 920 + 2 * 14;

    struct Tab {
        QString name;
        QWidget* page{};
    };
    struct Category {
        QString name;
        std::vector<Tab> tabs;
        QString icon{};
        bool separator{};
    };

    SettingsFrame(QDialog* dialog, QWidget* side_panel, SettingsSearch* search,
                  ProfileSidebarSource* profile_manager = nullptr,
                  QWidget* profile_page = nullptr);
    ~SettingsFrame() override;

    void SetCategories(std::vector<Category> categories);
    void SetGameHeader(QObject* header, QQuickImageProvider* icon_provider);
    void SetProfileManager(ProfileSidebarSource* manager, QWidget* profile_page = nullptr);
    void Select(int category, int tab);
    void SelectPage(QWidget* page);
    void UpdateSearchPopup();
    void RefreshPalette();
    void TrackDraftObject(QObject* object, bool page_properties = false);
    void SaveDraftBaseline();
    void Retranslate();

    [[nodiscard]] QWidget* CurrentPage() const;
    [[nodiscard]] QRect SearchFieldRect() const;
    [[nodiscard]] SettingsTheme& Theme() {
        return theme;
    }

    [[nodiscard]] QStringList categories() const;
    [[nodiscard]] QVariantList categoryItems() const;
    [[nodiscard]] QStringList tabs() const;
    [[nodiscard]] QString currentCategoryName() const;
    [[nodiscard]] int currentCategory() const {
        return current_category;
    }
    [[nodiscard]] int currentTab() const {
        return current_tab;
    }
    [[nodiscard]] bool reminderVisible() const {
        return reminder_visible;
    }
    [[nodiscard]] bool searchVisible() const {
        return search != nullptr;
    }
    [[nodiscard]] QObject* gameHeader() const {
        return game_header;
    }
    [[nodiscard]] QObject* profileManager() const {
        return profile_manager_;
    }

    Q_INVOKABLE void preparePage(int category, int tab = -1);
    Q_INVOKABLE void selectCategory(int category);
    Q_INVOKABLE void selectTab(int tab);
    Q_INVOKABLE void apply();
    Q_INVOKABLE void resetDraft();
    Q_INVOKABLE void showProfileSwitcher();
    Q_INVOKABLE void closeProfileSwitcher();
    Q_INVOKABLE void setProfileSwitcherSize(qreal width, qreal height);
    Q_INVOKABLE void selectProfile(int index);
    Q_INVOKABLE void addProfile();
    Q_INVOKABLE void openProfileManager();

signals:
    void structureChanged();
    void currentChanged();
    void pageHovered(QWidget* page);
    void gameHeaderChanged();
    void profileManagerChanged();
    void applyRequested();
    void reminderChanged();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void DraftChanged();

private:
    QQuickWidget* MakeView(const QString& source, int height);
    QWidget* Container(QWidget* page);
    void ShowCurrent();
    void UpdateDraftReminder();
    void PositionDraftReminder();

    struct DraftProperty {
        QPointer<QObject> object;
        QMetaProperty property;
        QVariant saved;
    };

    std::vector<DraftProperty> draft_properties;
    QQuickWidget* draft_reminder{};
    bool reminder_visible{};
    bool draft_update_pending{};
    void CreateProfileSwitcher();
    void UpdateProfileSwitcherPosition();

    QDialog* dialog;
    SettingsSearch* search;
    SettingsTheme theme;
    QQuickWidget* sidebar{};
    QQuickWidget* tab_bar{};
    QQuickWidget* search_results{};
    QStackedWidget* stack{};
    QObject* game_header{};
    ProfileSidebarSource* profile_manager_{};
    QWidget* profile_page_{};
    QPointer<QQuickWidget> profile_popup_;
    std::unordered_map<QWidget*, QWidget*> containers;
    std::vector<Category> category_list;
    std::vector<int> remembered_tabs;
    int current_category{};
    int current_tab{};
};

}
