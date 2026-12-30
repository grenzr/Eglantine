// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_ui.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <set>
#include <utility>
#include <vector>

#include <QCoreApplication>
#include <QFileDialog>
#include <QUrl>
#include <QVariantMap>

#include "common/fs/path_util.h"
#include "common/settings.h"
#include "common/settings_enums.h"
#include "core/core.h"
#include "core/frontend/framebuffer_layout.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/util/game.h"
#include "yuzu/render/perf_overlay_layout.h"
#include "yuzu/util/util.h"

namespace {

constexpr std::array default_folder_icon_sizes{
    std::make_pair(0, QT_TRANSLATE_NOOP("ConfigureUI", "None")),
    std::make_pair(24, QT_TRANSLATE_NOOP("ConfigureUI", "Small (24x24)")),
    std::make_pair(48, QT_TRANSLATE_NOOP("ConfigureUI", "Standard (48x48)")),
    std::make_pair(72, QT_TRANSLATE_NOOP("ConfigureUI", "Large (72x72)")),
};

constexpr std::array perf_overlay_positions{
    QT_TRANSLATE_NOOP("ConfigureUI", "Top Left"),
    QT_TRANSLATE_NOOP("ConfigureUI", "Top Right"),
    QT_TRANSLATE_NOOP("ConfigureUI", "Bottom Left"),
    QT_TRANSLATE_NOOP("ConfigureUI", "Bottom Right"),
};

constexpr std::array perf_overlay_item_names{
    std::make_pair(PerfOverlayItem::Stats, QT_TRANSLATE_NOOP("ConfigureUI", "Frame statistics")),
    std::make_pair(PerfOverlayItem::Graph, QT_TRANSLATE_NOOP("ConfigureUI", "Frame-time graph")),
    std::make_pair(PerfOverlayItem::Specs, QT_TRANSLATE_NOOP("ConfigureUI", "CPU and GPU names")),
    std::make_pair(PerfOverlayItem::Resources,
                   QT_TRANSLATE_NOOP("ConfigureUI", "Host resources")),
    std::make_pair(PerfOverlayItem::Temps,
                   QT_TRANSLATE_NOOP("ConfigureUI", "CPU and GPU temperatures")),
    std::make_pair(PerfOverlayItem::Threads,
                   QT_TRANSLATE_NOOP("ConfigureUI", "Host threads")),
    std::make_pair(PerfOverlayItem::Limiter, QT_TRANSLATE_NOOP("ConfigureUI", "Limiter verdict")),
};

constexpr std::array row_text_names{
    QT_TRANSLATE_NOOP("ConfigureUI", "Filename"),
    QT_TRANSLATE_NOOP("ConfigureUI", "Filetype"),
    QT_TRANSLATE_NOOP("ConfigureUI", "Title ID"),
    QT_TRANSLATE_NOOP("ConfigureUI", "Title Name"),
    QT_TRANSLATE_NOOP("ConfigureUI", "None"),
};

QString GetTranslatedPerfOverlayPosition(size_t index) {
    return QCoreApplication::translate("ConfigureUI", perf_overlay_positions[index]);
}

QString GetTranslatedPerfOverlayItemName(PerfOverlayItem item) {
    for (const auto& [candidate, name] : perf_overlay_item_names) {
        if (candidate == item) {
            return QCoreApplication::translate("ConfigureUI", name);
        }
    }
    return {};
}

float GetUpFactor(Settings::ResolutionSetup res_setup) {
    Settings::ResolutionScalingInfo info{};
    Settings::TranslateResolutionInfo(res_setup, info);
    return info.up_factor;
}

u32 ScreenshotDimensionToInt(const QString& height) {
    return std::strtoul(height.toUtf8(), nullptr, 0);
}

QVariantList ToOptionList(const QStringList& texts) {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(texts.size()));
    for (const QString& text : texts) {
        QVariantMap map;
        map.insert(QStringLiteral("text"), text);
        list.push_back(std::move(map));
    }
    return list;
}

}

ConfigureUi::ConfigureUi(Core::System& system_, QWidget* parent)
    : QmlTab(nullptr, parent), system{system_} {
    setAccessibleName(tr("UI"));

    InitializeLanguageComboBox();
    InitializeOptions();
    RegisterSearchItems();
    ratio_ = Settings::values.aspect_ratio.GetValue();
    resolution_setting_ = Settings::values.resolution_setup.GetValue();
    SetConfiguration();

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureUi.qml")));
}

ConfigureUi::~ConfigureUi() = default;

void ConfigureUi::RegisterSearchItems() {
    const QString appearance = tr("Appearance");
    AddSearchItem(tr("Interface language"), appearance,
                  tr("Select the emulator interface language"));
    AddSearchItem(tr("Theme"), appearance,
                  tr("Choose light, dark, Eglantine, or high contrast color theme"));
    if (showCustomTitleBar()) {
        AddSearchItem(tr("Use the custom window title bar"), appearance,
                      tr("Draws the title bar in the app theme instead of the system one."));
    }
    AddSearchItem(tr("Show Session Timer in Status Bar"), appearance,
                  tr("Display session elapsed time beside the FPS counter"));

    const QString library = tr("Game Library");
    AddSearchItem(tr("Show Add-Ons Column"), library);
    AddSearchItem(tr("Show Size Column"), library);
    AddSearchItem(tr("Show File Types Column"), library);
    AddSearchItem(tr("Show Play Time Column"), library);
    AddSearchItem(tr("Show Path Column"), library);
    AddSearchItem(tr("Folder Icon Size"), library);
    AddSearchItem(tr("Row 1 Text"), library);
    AddSearchItem(tr("Row 2 Text"), library);
    AddSearchItem(tr("Cache Game List Metadata"), library);
    AddSearchItem(tr("Reset Metadata Cache"), library);

    const QString overlay = tr("Performance Overlay");
    AddSearchItem(tr("Performance Overlay Items"), overlay,
                  tr("Frame statistics, graph, CPU/GPU names, resources, temperatures, threads"));
    AddSearchItem(tr("Performance Overlay Position"), overlay,
                  tr("Corner position of the performance overlay"));

    const QString screenshots = tr("Screenshots");
    AddSearchItem(tr("Ask Where To Save Screenshots"), screenshots);
    AddSearchItem(tr("Screenshots Path"), screenshots, tr("Directory for captured screenshots"));
    AddSearchItem(tr("Screenshot Resolution"), screenshots);
}

void ConfigureUi::InitializeLanguageComboBox() {
    language_locales_.clear();
    QStringList texts;
    for (const auto& language : AvailableLanguages(tr("<System>"), tr("English"))) {
        texts.push_back(language.name);
        language_locales_.push_back(language.locale);
    }
    language_options_ = ToOptionList(texts);
}

void ConfigureUi::InitializeOptions() {
    theme_ids_.clear();
    QStringList theme_texts;
    for (const auto& theme : UISettings::themes) {
        theme_ids_.push_back(QString::fromUtf8(theme.id));
        theme_texts.push_back(tr(theme.name));
    }
    theme_options_ = ToOptionList(theme_texts);

    folder_icon_size_labels_.clear();
    folder_icon_sizes_.clear();
    QStringList folder_texts;
    for (const auto& [size, name] : default_folder_icon_sizes) {
        folder_icon_sizes_.push_back(size);
        folder_icon_size_labels_.push_back(
            QCoreApplication::translate("ConfigureUI", name));
        folder_texts.push_back(folder_icon_size_labels_.back());
    }
    folder_icon_size_options_ = ToOptionList(folder_texts);

    row_text_names_.clear();
    for (const auto name : row_text_names) {
        row_text_names_.push_back(QCoreApplication::translate("ConfigureUI", name));
    }

    QStringList position_texts;
    for (size_t i = 0; i < perf_overlay_positions.size(); ++i) {
        position_texts.push_back(GetTranslatedPerfOverlayPosition(i));
    }
    overlay_position_options_ = ToOptionList(position_texts);

    screenshot_height_options_.clear();
    const auto& enumeration =
        Settings::EnumMetadata<Settings::ResolutionSetup>::Canonicalizations();
    std::set<u32> resolutions{};
    for (const auto& [name, value] : enumeration) {
        const float up_factor = GetUpFactor(value);
        const u32 height_undocked = Layout::ScreenUndocked::Height * up_factor;
        const u32 height_docked = Layout::ScreenDocked::Height * up_factor;
        resolutions.emplace(height_undocked);
        resolutions.emplace(height_docked);
    }
    QStringList height_texts;
    height_texts.push_back(tr("Auto", "Screenshot height option"));
    for (const auto resolution : resolutions) {
        height_texts.push_back(QString::number(resolution));
    }
    screenshot_height_options_ = ToOptionList(height_texts);
}

void ConfigureUi::SetConfiguration() {
    current_theme_index_ = theme_ids_.indexOf(QString::fromStdString(UISettings::values.theme));
    if (current_theme_index_ < 0) {
        current_theme_index_ = 0;
    }
    current_language_index_ = language_locales_.indexOf(
        QString::fromStdString(UISettings::values.language.GetValue()));
    custom_window_decoration_ = UISettings::values.custom_window_decoration.GetValue();
    show_session_timer_ = UISettings::values.show_session_timer.GetValue();
    show_add_ons_ = UISettings::values.show_add_ons.GetValue();
    show_size_ = UISettings::values.show_size.GetValue();
    show_types_ = UISettings::values.show_types.GetValue();
    show_play_time_ = UISettings::values.show_play_time.GetValue();
    show_path_ = UISettings::values.show_path.GetValue();
    cache_game_list_ = UISettings::values.cache_game_list.GetValue();

    current_folder_icon_size_index_ = -1;
    const u32 folder_size = UISettings::values.folder_icon_size.GetValue();
    for (size_t i = 0; i < folder_icon_sizes_.size(); ++i) {
        if (folder_icon_sizes_[i] == folder_size) {
            current_folder_icon_size_index_ = static_cast<int>(i);
            break;
        }
    }
    if (current_folder_icon_size_index_ < 0) {
        current_folder_icon_size_index_ = 0;
    }
    row1_text_id_ = UISettings::values.row_1_text_id.GetValue();
    row2_text_id_ = UISettings::values.row_2_text_id.GetValue();
    RebuildRowOptions();

    RebuildOverlayItems();
    perf_overlay_position_ = std::clamp(
        static_cast<int>(UISettings::values.perf_overlay_position.GetValue()), 0, 3);
    enable_screenshot_save_as_ = UISettings::values.enable_screenshot_save_as.GetValue();
    screenshot_path_ = QString::fromStdString(
        Common::FS::GetEdenPathString(Common::FS::EdenPath::ScreenshotsDir));
    const auto height = UISettings::values.screenshot_height.GetValue();
    screenshot_height_text_ =
        height == 0 ? tr("Auto", "Screenshot height option") : QString::number(height);
    UpdateWidthText();

    emit currentLanguageIndexChanged();
    emit currentThemeIndexChanged();
    emit customWindowDecorationChanged();
    emit showSessionTimerChanged();
    emit showAddOnsChanged();
    emit showSizeChanged();
    emit showTypesChanged();
    emit showPlayTimeChanged();
    emit showPathChanged();
    emit cacheGameListChanged();
    emit currentFolderIconSizeIndexChanged();
    emit perfOverlayPositionChanged();
    emit enableScreenshotSaveAsChanged();
    emit screenshotPathChanged();
    emit screenshotHeightTextChanged();
}

void ConfigureUi::RebuildRowOptions() {
    for (int pass = 0; pass < 2; ++pass) {
        row1_options_.clear();
        row1_values_.clear();
        for (qsizetype i = 0; i < row_text_names_.size(); ++i) {
            if (i == 4 || static_cast<int>(i) == row2_text_id_) {
                continue;
            }
            QVariantMap item;
            item.insert(QStringLiteral("text"), row_text_names_[i]);
            row1_options_.push_back(std::move(item));
            row1_values_.push_back(static_cast<int>(i));
        }
        current_row1_index_ = -1;
        for (size_t i = 0; i < row1_values_.size(); ++i) {
            if (row1_values_[i] == row1_text_id_) {
                current_row1_index_ = static_cast<int>(i);
                break;
            }
        }
        if (current_row1_index_ < 0 && !row1_values_.empty()) {
            row1_text_id_ = row1_values_.back();
            continue;
        }
        break;
    }

    for (int pass = 0; pass < 2; ++pass) {
        row2_options_.clear();
        row2_values_.clear();
        for (qsizetype i = 0; i < row_text_names_.size(); ++i) {
            if (static_cast<int>(i) == row1_text_id_) {
                continue;
            }
            QVariantMap item;
            item.insert(QStringLiteral("text"), row_text_names_[i]);
            row2_options_.push_back(std::move(item));
            row2_values_.push_back(static_cast<int>(i));
        }
        current_row2_index_ = -1;
        for (size_t i = 0; i < row2_values_.size(); ++i) {
            if (row2_values_[i] == row2_text_id_) {
                current_row2_index_ = static_cast<int>(i);
                break;
            }
        }
        if (current_row2_index_ < 0 && !row2_values_.empty()) {
            row2_text_id_ = row2_values_.back();
            continue;
        }
        break;
    }
    emit rowOptionsChanged();
}

void ConfigureUi::RebuildOverlayItems() {
    overlay_items_.clear();
    const auto entries = ParsePerfOverlayLayout(UISettings::values.perf_overlay_layout.GetValue());
    for (const PerfOverlayEntry& entry : entries) {
        QVariantMap item;
        item.insert(QStringLiteral("key"), QString::fromUtf8(PerfOverlayItemKey(entry.item)));
        item.insert(QStringLiteral("label"), GetTranslatedPerfOverlayItemName(entry.item));
        item.insert(QStringLiteral("checked"), entry.enabled);
        overlay_items_.push_back(std::move(item));
    }
    perf_overlay_layout_ = QString::fromStdString(
        UISettings::values.perf_overlay_layout.GetValue());
    emit overlayItemsChanged();
}

void ConfigureUi::UpdateWidthText() {
    const u32 height = ScreenshotDimensionToInt(screenshot_height_text_);
    QString text;
    if (height == 0) {
        const auto up_factor = GetUpFactor(resolution_setting_);
        const u32 height_docked = Layout::ScreenDocked::Height * up_factor;
        const u32 width_docked = UISettings::CalculateWidth(height_docked, ratio_);
        const u32 height_undocked = Layout::ScreenUndocked::Height * up_factor;
        const u32 width_undocked = UISettings::CalculateWidth(height_undocked, ratio_);
        text = tr("Auto (%1 x %2, %3 x %4)", "Screenshot width value")
                   .arg(width_undocked)
                   .arg(height_undocked)
                   .arg(width_docked)
                   .arg(height_docked);
    } else {
        text = QStringLiteral("%1 x").arg(UISettings::CalculateWidth(height, ratio_));
    }
    if (screenshot_width_text_ == text) {
        return;
    }
    screenshot_width_text_ = std::move(text);
    emit screenshotWidthTextChanged();
}

void ConfigureUi::ApplyConfiguration() {
    if (current_theme_index_ >= 0 &&
        static_cast<qsizetype>(current_theme_index_) < theme_ids_.size()) {
        UISettings::values.theme = theme_ids_[current_theme_index_].toStdString();
    } else {
        UISettings::values.theme.clear();
    }
    if (showCustomTitleBar()) {
        UISettings::values.custom_window_decoration = custom_window_decoration_;
    }
    UISettings::values.show_session_timer = show_session_timer_;
    UISettings::values.show_add_ons = show_add_ons_;
    UISettings::values.show_size = show_size_;
    UISettings::values.show_types = show_types_;
    UISettings::values.show_play_time = show_play_time_;
    UISettings::values.show_path = show_path_;
    UISettings::values.cache_game_list = cache_game_list_;
    UISettings::values.perf_overlay_layout = perf_overlay_layout_.toStdString();
    UISettings::values.perf_overlay_position =
        static_cast<u8>(std::clamp(perf_overlay_position_, 0, 3));
    if (current_folder_icon_size_index_ >= 0 &&
        static_cast<size_t>(current_folder_icon_size_index_) < folder_icon_sizes_.size()) {
        UISettings::values.folder_icon_size =
            folder_icon_sizes_[static_cast<size_t>(current_folder_icon_size_index_)];
    } else {
        UISettings::values.folder_icon_size = 0;
    }
    UISettings::values.row_1_text_id = static_cast<u8>(row1_text_id_);
    UISettings::values.row_2_text_id = static_cast<u8>(row2_text_id_);
    UISettings::values.enable_screenshot_save_as = enable_screenshot_save_as_;
    Common::FS::SetEdenPath(Common::FS::EdenPath::ScreenshotsDir,
                            screenshot_path_.toStdString());
    UISettings::values.screenshot_height.SetValue(
        ScreenshotDimensionToInt(screenshot_height_text_));

    system.ApplySettings();
}

void ConfigureUi::UpdateScreenshotInfo(Settings::AspectRatio ratio,
                                       Settings::ResolutionSetup resolution_setting) {
    ratio_ = ratio;
    resolution_setting_ = resolution_setting;
    UpdateWidthText();
}

bool ConfigureUi::showCustomTitleBar() const {
#ifdef Q_OS_MACOS
    return false;
#else
    return true;
#endif
}

void ConfigureUi::selectLanguage(int index) {
    if (index < 0 || static_cast<qsizetype>(index) >= language_locales_.size() ||
        index == current_language_index_) {
        return;
    }
    current_language_index_ = index;
    emit currentLanguageIndexChanged();
    emit LanguageChanged(language_locales_[static_cast<size_t>(index)]);
}

void ConfigureUi::selectRow1(int option_index) {
    if (option_index < 0 || static_cast<size_t>(option_index) >= row1_values_.size()) {
        return;
    }
    row1_text_id_ = row1_values_[static_cast<size_t>(option_index)];
    RebuildRowOptions();
}

void ConfigureUi::selectRow2(int option_index) {
    if (option_index < 0 || static_cast<size_t>(option_index) >= row2_values_.size()) {
        return;
    }
    row2_text_id_ = row2_values_[static_cast<size_t>(option_index)];
    RebuildRowOptions();
}

void ConfigureUi::setPerfOverlayLayout(const QString& layout) {
    perf_overlay_layout_ = layout;
}

void ConfigureUi::browseScreenshotPath() {
    auto dir = QFileDialog::getExistingDirectory(
        this, tr("Select Screenshots Path..."),
        QString::fromStdString(Common::FS::GetEdenPathString(Common::FS::EdenPath::ScreenshotsDir)));
    if (dir.isEmpty()) {
        return;
    }
    if (dir.back() != QChar::fromLatin1('/')) {
        dir.append(QChar::fromLatin1('/'));
    }
    setScreenshotPath(dir);
}

void ConfigureUi::resetMetadataCache() {
    if (QtCommon::Game::ResetMetadata()) {
        UISettings::values.is_game_list_reload_pending = true;
    }
}

void ConfigureUi::setCurrentThemeIndex(int index) {
    if (index < 0 || static_cast<qsizetype>(index) >= theme_ids_.size() ||
        current_theme_index_ == index) {
        return;
    }
    current_theme_index_ = index;
    emit currentThemeIndexChanged();
}

void ConfigureUi::setCustomWindowDecoration(bool enabled) {
    if (custom_window_decoration_ == enabled) {
        return;
    }
    custom_window_decoration_ = enabled;
    emit customWindowDecorationChanged();
}

void ConfigureUi::setShowSessionTimer(bool enabled) {
    if (show_session_timer_ == enabled) {
        return;
    }
    show_session_timer_ = enabled;
    emit showSessionTimerChanged();
}

void ConfigureUi::setShowAddOns(bool enabled) {
    if (show_add_ons_ == enabled) {
        return;
    }
    show_add_ons_ = enabled;
    emit showAddOnsChanged();
}

void ConfigureUi::setShowSize(bool enabled) {
    if (show_size_ == enabled) {
        return;
    }
    show_size_ = enabled;
    emit showSizeChanged();
}

void ConfigureUi::setShowTypes(bool enabled) {
    if (show_types_ == enabled) {
        return;
    }
    show_types_ = enabled;
    emit showTypesChanged();
}

void ConfigureUi::setShowPlayTime(bool enabled) {
    if (show_play_time_ == enabled) {
        return;
    }
    show_play_time_ = enabled;
    emit showPlayTimeChanged();
}

void ConfigureUi::setShowPath(bool enabled) {
    if (show_path_ == enabled) {
        return;
    }
    show_path_ = enabled;
    emit showPathChanged();
}

void ConfigureUi::setCacheGameList(bool enabled) {
    if (cache_game_list_ == enabled) {
        return;
    }
    cache_game_list_ = enabled;
    emit cacheGameListChanged();
}

void ConfigureUi::setCurrentFolderIconSizeIndex(int index) {
    if (index < 0 || static_cast<size_t>(index) >= folder_icon_sizes_.size() ||
        current_folder_icon_size_index_ == index) {
        return;
    }
    current_folder_icon_size_index_ = index;
    emit currentFolderIconSizeIndexChanged();
}

void ConfigureUi::setPerfOverlayPosition(int position) {
    position = std::clamp(position, 0, 3);
    if (perf_overlay_position_ == position) {
        return;
    }
    perf_overlay_position_ = position;
    emit perfOverlayPositionChanged();
}

void ConfigureUi::setEnableScreenshotSaveAs(bool enabled) {
    if (enable_screenshot_save_as_ == enabled) {
        return;
    }
    enable_screenshot_save_as_ = enabled;
    emit enableScreenshotSaveAsChanged();
}

void ConfigureUi::setScreenshotPath(const QString& path) {
    if (screenshot_path_ == path) {
        return;
    }
    screenshot_path_ = path;
    emit screenshotPathChanged();
}

void ConfigureUi::setScreenshotHeightText(const QString& text) {
    if (screenshot_height_text_ == text) {
        return;
    }
    screenshot_height_text_ = text;
    emit screenshotHeightTextChanged();
    UpdateWidthText();
}
