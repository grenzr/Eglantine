// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <vector>

#include <QString>
#include <QStringList>
#include <QVariantList>

#include "common/settings_enums.h"
#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

class ConfigureUi : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList languageOptions READ languageOptions CONSTANT)
    Q_PROPERTY(int currentLanguageIndex READ currentLanguageIndex NOTIFY
                   currentLanguageIndexChanged)
    Q_PROPERTY(QVariantList themeOptions READ themeOptions CONSTANT)
    Q_PROPERTY(int currentThemeIndex READ currentThemeIndex WRITE setCurrentThemeIndex NOTIFY
                   currentThemeIndexChanged)
    Q_PROPERTY(bool showCustomTitleBar READ showCustomTitleBar CONSTANT)
    Q_PROPERTY(bool customWindowDecoration READ customWindowDecoration
                   WRITE setCustomWindowDecoration NOTIFY customWindowDecorationChanged)
    Q_PROPERTY(bool showSessionTimer READ showSessionTimer WRITE setShowSessionTimer NOTIFY
                   showSessionTimerChanged)
    Q_PROPERTY(bool showAddOns READ showAddOns WRITE setShowAddOns NOTIFY showAddOnsChanged)
    Q_PROPERTY(bool showSize READ showSize WRITE setShowSize NOTIFY showSizeChanged)
    Q_PROPERTY(bool showTypes READ showTypes WRITE setShowTypes NOTIFY showTypesChanged)
    Q_PROPERTY(bool showPlayTime READ showPlayTime WRITE setShowPlayTime NOTIFY showPlayTimeChanged)
    Q_PROPERTY(bool showPath READ showPath WRITE setShowPath NOTIFY showPathChanged)
    Q_PROPERTY(bool cacheGameList READ cacheGameList WRITE setCacheGameList
                   NOTIFY cacheGameListChanged)
    Q_PROPERTY(QVariantList folderIconSizeOptions READ folderIconSizeOptions CONSTANT)
    Q_PROPERTY(int currentFolderIconSizeIndex READ currentFolderIconSizeIndex
                   WRITE setCurrentFolderIconSizeIndex NOTIFY currentFolderIconSizeIndexChanged)
    Q_PROPERTY(QVariantList row1Options READ row1Options NOTIFY rowOptionsChanged)
    Q_PROPERTY(QVariantList row2Options READ row2Options NOTIFY rowOptionsChanged)
    Q_PROPERTY(int currentRow1Index READ currentRow1Index NOTIFY rowOptionsChanged)
    Q_PROPERTY(int currentRow2Index READ currentRow2Index NOTIFY rowOptionsChanged)
    Q_PROPERTY(QVariantList overlayItems READ overlayItems NOTIFY overlayItemsChanged)
    Q_PROPERTY(QVariantList overlayPositionOptions READ overlayPositionOptions CONSTANT)
    Q_PROPERTY(int perfOverlayPosition READ perfOverlayPosition WRITE setPerfOverlayPosition NOTIFY
                   perfOverlayPositionChanged)
    Q_PROPERTY(bool enableScreenshotSaveAs READ enableScreenshotSaveAs WRITE
                   setEnableScreenshotSaveAs NOTIFY enableScreenshotSaveAsChanged)
    Q_PROPERTY(QString screenshotPath READ screenshotPath WRITE setScreenshotPath NOTIFY
                   screenshotPathChanged)
    Q_PROPERTY(QVariantList screenshotHeightOptions READ screenshotHeightOptions CONSTANT)
    Q_PROPERTY(QString screenshotHeightText READ screenshotHeightText WRITE setScreenshotHeightText
                   NOTIFY screenshotHeightTextChanged)
    Q_PROPERTY(QString screenshotWidthText READ screenshotWidthText NOTIFY screenshotWidthTextChanged)

public:
    explicit ConfigureUi(Core::System& system_, QWidget* parent = nullptr);
    ~ConfigureUi() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    void UpdateScreenshotInfo(Settings::AspectRatio ratio,
                              Settings::ResolutionSetup resolution_info);

    [[nodiscard]] QVariantList languageOptions() const {
        return language_options_;
    }
    [[nodiscard]] int currentLanguageIndex() const {
        return current_language_index_;
    }
    [[nodiscard]] QVariantList themeOptions() const {
        return theme_options_;
    }
    [[nodiscard]] int currentThemeIndex() const {
        return current_theme_index_;
    }
    void setCurrentThemeIndex(int index);
    [[nodiscard]] bool showCustomTitleBar() const;
    [[nodiscard]] bool customWindowDecoration() const {
        return custom_window_decoration_;
    }
    void setCustomWindowDecoration(bool enabled);
    [[nodiscard]] bool showSessionTimer() const {
        return show_session_timer_;
    }
    void setShowSessionTimer(bool enabled);
    [[nodiscard]] bool showAddOns() const {
        return show_add_ons_;
    }
    void setShowAddOns(bool enabled);
    [[nodiscard]] bool showSize() const {
        return show_size_;
    }
    void setShowSize(bool enabled);
    [[nodiscard]] bool showTypes() const {
        return show_types_;
    }
    void setShowTypes(bool enabled);
    [[nodiscard]] bool showPlayTime() const {
        return show_play_time_;
    }
    void setShowPlayTime(bool enabled);
    [[nodiscard]] bool showPath() const {
        return show_path_;
    }
    void setShowPath(bool enabled);
    [[nodiscard]] bool cacheGameList() const {
        return cache_game_list_;
    }
    void setCacheGameList(bool enabled);
    [[nodiscard]] QVariantList folderIconSizeOptions() const {
        return folder_icon_size_options_;
    }
    [[nodiscard]] int currentFolderIconSizeIndex() const {
        return current_folder_icon_size_index_;
    }
    void setCurrentFolderIconSizeIndex(int index);
    [[nodiscard]] QVariantList row1Options() const {
        return row1_options_;
    }
    [[nodiscard]] QVariantList row2Options() const {
        return row2_options_;
    }
    [[nodiscard]] int currentRow1Index() const {
        return current_row1_index_;
    }
    [[nodiscard]] int currentRow2Index() const {
        return current_row2_index_;
    }
    [[nodiscard]] QVariantList overlayItems() const {
        return overlay_items_;
    }
    [[nodiscard]] QVariantList overlayPositionOptions() const {
        return overlay_position_options_;
    }
    [[nodiscard]] int perfOverlayPosition() const {
        return perf_overlay_position_;
    }
    void setPerfOverlayPosition(int position);
    [[nodiscard]] bool enableScreenshotSaveAs() const {
        return enable_screenshot_save_as_;
    }
    void setEnableScreenshotSaveAs(bool enabled);
    [[nodiscard]] QString screenshotPath() const {
        return screenshot_path_;
    }
    void setScreenshotPath(const QString& path);
    [[nodiscard]] QVariantList screenshotHeightOptions() const {
        return screenshot_height_options_;
    }
    [[nodiscard]] QString screenshotHeightText() const {
        return screenshot_height_text_;
    }
    void setScreenshotHeightText(const QString& text);
    [[nodiscard]] QString screenshotWidthText() const {
        return screenshot_width_text_;
    }

    Q_INVOKABLE void selectLanguage(int index);
    Q_INVOKABLE void selectRow1(int option_index);
    Q_INVOKABLE void selectRow2(int option_index);
    Q_INVOKABLE void setPerfOverlayLayout(const QString& layout);
    Q_INVOKABLE void browseScreenshotPath();
    Q_INVOKABLE void resetMetadataCache();

signals:
    void LanguageChanged(const QString& locale);
    void currentLanguageIndexChanged();
    void currentThemeIndexChanged();
    void customWindowDecorationChanged();
    void showSessionTimerChanged();
    void showAddOnsChanged();
    void showSizeChanged();
    void showTypesChanged();
    void showPlayTimeChanged();
    void showPathChanged();
    void cacheGameListChanged();
    void currentFolderIconSizeIndexChanged();
    void rowOptionsChanged();
    void overlayItemsChanged();
    void perfOverlayPositionChanged();
    void enableScreenshotSaveAsChanged();
    void screenshotPathChanged();
    void screenshotHeightTextChanged();
    void screenshotWidthTextChanged();

private:
    void InitializeLanguageComboBox();
    void InitializeOptions();
    void RegisterSearchItems();
    void RebuildRowOptions();
    void RebuildOverlayItems();
    void UpdateWidthText();

    Core::System& system;
    QStringList language_locales_;
    QVariantList language_options_;
    QStringList theme_ids_;
    QVariantList theme_options_;
    QStringList folder_icon_size_labels_;
    std::vector<u32> folder_icon_sizes_;
    QVariantList folder_icon_size_options_;
    QStringList row_text_names_;
    QVariantList row1_options_;
    QVariantList row2_options_;
    std::vector<int> row1_values_;
    std::vector<int> row2_values_;
    QVariantList overlay_items_;
    QString perf_overlay_layout_;
    QVariantList overlay_position_options_;
    QVariantList screenshot_height_options_;

    int current_language_index_{-1};
    int current_theme_index_{-1};
    bool custom_window_decoration_{true};
    bool show_session_timer_{};
    bool show_add_ons_{};
    bool show_size_{};
    bool show_types_{};
    bool show_play_time_{};
    bool show_path_{};
    bool cache_game_list_{};
    int current_folder_icon_size_index_{-1};
    int row1_text_id_{};
    int row2_text_id_{};
    int current_row1_index_{-1};
    int current_row2_index_{-1};
    int perf_overlay_position_{};
    bool enable_screenshot_save_as_{};
    QString screenshot_path_;
    QString screenshot_height_text_;
    QString screenshot_width_text_;
    Settings::AspectRatio ratio_{};
    Settings::ResolutionSetup resolution_setting_{};
};
