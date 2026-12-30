// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <QColor>
#include <QPalette>
#include <QSettings>
#include "common/fs/fs.h"
#include "common/fs/path_util.h"
#include "qt_common/config/uisettings.h"

#ifndef CANNOT_EXPLICITLY_INSTANTIATE
namespace Settings {
template class Setting<bool>;
template class Setting<std::string>;
template class Setting<u16, true>;
template class Setting<u32>;
template class Setting<u8, true>;
template class Setting<u8>;
template class Setting<unsigned long long>;
}
#endif

namespace FS = Common::FS;

namespace UISettings {

const Theme& GetTheme(std::string_view id) {
    if (id == "default" || id == "colorful") {
        id = "default_dark";
    } else if (id == "qdarkstyle" || id == "colorful_dark" || id == "qdarkstyle_midnight_blue" ||
               id == "colorful_midnight_blue") {
        id = "default_dark";
    }

    for (const auto& theme : themes) {
        if (id == theme.id) {
            return theme;
        }
    }
    return themes.front();
}

QPalette MakePalette(const Theme& theme) {
    const bool dark = theme.dark;
    QPalette palette;

    if (theme.high_contrast) {
        const QColor window = dark ? QColor(Qt::black) : QColor(Qt::white);
        const QColor text = dark ? QColor(Qt::white) : QColor(Qt::black);
        const QColor accent = dark ? QColor(0xff, 0xe0, 0x00) : QColor(0x00, 0x3d, 0xa6);
        const QColor midlight = dark ? QColor(0x3a, 0x3a, 0x3a) : QColor(0xd0, 0xd0, 0xd0);
        const QColor mid = dark ? QColor(0x70, 0x70, 0x70) : QColor(0x90, 0x90, 0x90);
        const QColor disabled_text = dark ? QColor(0xc8, 0xc8, 0xc8) : QColor(0x37, 0x37, 0x37);

        palette.setColor(QPalette::Window, window);
        palette.setColor(QPalette::Base, window);
        palette.setColor(QPalette::AlternateBase, dark ? QColor(0x14, 0x14, 0x14)
                                                       : QColor(0xeb, 0xeb, 0xeb));
        palette.setColor(QPalette::Button, dark ? QColor(0x1e, 0x1e, 0x1e) : QColor(0xe6, 0xe6, 0xe6));
        palette.setColor(QPalette::WindowText, text);
        palette.setColor(QPalette::Text, text);
        palette.setColor(QPalette::ButtonText, text);
        palette.setColor(QPalette::BrightText, Qt::white);
        palette.setColor(QPalette::PlaceholderText, disabled_text);
        palette.setColor(QPalette::ToolTipBase, window);
        palette.setColor(QPalette::ToolTipText, text);
        palette.setColor(QPalette::Light, midlight);
        palette.setColor(QPalette::Midlight, midlight);
        palette.setColor(QPalette::Mid, mid);
        palette.setColor(QPalette::Dark, mid);
        palette.setColor(QPalette::Shadow, dark ? QColor(Qt::black) : QColor(0x60, 0x60, 0x60));
        palette.setColor(QPalette::Highlight, accent);
        palette.setColor(QPalette::HighlightedText, dark ? QColor(Qt::black) : QColor(Qt::white));
        palette.setColor(QPalette::Link, accent);
        palette.setColor(QPalette::LinkVisited, accent);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        palette.setColor(QPalette::Accent, accent);
#endif

        palette.setColor(QPalette::Disabled, QPalette::WindowText, disabled_text);
        palette.setColor(QPalette::Disabled, QPalette::Text, disabled_text);
        palette.setColor(QPalette::Disabled, QPalette::ButtonText, disabled_text);
        palette.setColor(QPalette::Disabled, QPalette::Button, window);
        palette.setColor(QPalette::Disabled, QPalette::Highlight, mid);
        palette.setColor(QPalette::Disabled, QPalette::HighlightedText, window);
        return palette;
    }

    const bool briar = std::string_view{theme.id} == "briar_dark";
    const auto color = [dark, branded = theme.branded, briar](QRgb neutral_dark, QRgb neutral_light,
                                                             QRgb rose_dark, QRgb rose_light,
                                                             QRgb briar_dark) {
        if (briar) {
            return QColor(briar_dark);
        }
        return QColor(branded ? (dark ? rose_dark : rose_light)
                              : (dark ? neutral_dark : neutral_light));
    };

    const auto window = color(0x2a2e32, 0xeff0f1, 0x211519, 0xfbf3f6, 0x181719);
    const auto base = color(0x1b1e20, 0xffffff, 0x170f12, 0xffffff, 0x131215);
    const auto text = color(0xeff0f1, 0x232629, 0xf8eef1, 0x2e1820, 0xf2edef);
    const auto border = color(0x525960, 0xc0c6cb, 0x4d333c, 0xddbcc8, 0x776b73);
    const auto accent = color(0x45b3eb, 0x006e9c, 0xff8fab, 0xc2185b, 0xefa4b5);
    const auto disabled_text = color(0x90979e, 0x656e76, 0xa48c94, 0x7f626c, 0x91848d);

    palette.setColor(QPalette::Window, window);
    palette.setColor(QPalette::Base, base);
    palette.setColor(QPalette::AlternateBase, color(0x232629, 0xf5f6f7, 0x2a1b20, 0xf6e8ed, 0x211f23));
    palette.setColor(QPalette::Button, color(0x383e44, 0xfcfcfc, 0x332127, 0xfbeff3, 0x211f23));
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::BrightText, Qt::white);
    palette.setColor(QPalette::PlaceholderText, disabled_text);
    palette.setColor(QPalette::ToolTipBase, base);
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::Light, color(0x474e55, 0xffffff, 0x5e3d48, 0xffffff, 0x40363d));
    palette.setColor(QPalette::Midlight, color(0x3b4147, 0xf6f7f8, 0x3e2931, 0xf0dbe2, 0x312a30));
    palette.setColor(QPalette::Mid, border);
    palette.setColor(QPalette::Dark, color(0x171a1c, 0x92999f, 0x120a0d, 0xb58d9a, 0x131215));
    palette.setColor(QPalette::Shadow, color(0x101214, 0x6a737b, 0x0a0608, 0x8a6472, 0x0f0e10));
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::HighlightedText, color(0x171a1c, 0xffffff, 0x1f0f14, 0xffffff, 0x24151d));
    palette.setColor(QPalette::Link, accent);
    palette.setColor(QPalette::LinkVisited, color(0xc5a4ee, 0x694798, 0xd9a8c4, 0x9e1b48, 0xd9a8c4));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    palette.setColor(QPalette::Accent, accent);
#endif

    palette.setColor(QPalette::Disabled, QPalette::WindowText, disabled_text);
    palette.setColor(QPalette::Disabled, QPalette::Text, disabled_text);
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, disabled_text);
    palette.setColor(QPalette::Disabled, QPalette::Button, window);
    palette.setColor(QPalette::Disabled, QPalette::Highlight, border);
    palette.setColor(QPalette::Disabled, QPalette::HighlightedText, base);

    return palette;
}

Values values = {};

u32 CalculateWidth(u32 height, Settings::AspectRatio ratio) {
    switch (ratio) {
    case Settings::AspectRatio::R4_3:
        return height * 4 / 3;
    case Settings::AspectRatio::R21_9:
        return height * 21 / 9;
    case Settings::AspectRatio::R16_10:
        return height * 16 / 10;
    case Settings::AspectRatio::R16_9:
    case Settings::AspectRatio::Stretch:
        break;
    }
    return height * 16 / 9;
}

Settings::Setting<u32, true>& IconPercentSetting(Settings::GameListMode mode) {
    switch (mode) {
    case Settings::GameListMode::GridView:
        return values.grid_icon_percent;
    case Settings::GameListMode::CarouselView:
        return values.carousel_icon_percent;
    default:
        return values.tree_icon_percent;
    }
}

Settings::Setting<u32, true>& FixedIconSizeSetting(Settings::GameListMode mode) {
    switch (mode) {
    case Settings::GameListMode::GridView:
        return values.grid_icon_size;
    case Settings::GameListMode::CarouselView:
        return values.carousel_icon_size;
    default:
        return values.game_icon_size;
    }
}

Settings::Setting<u32, true>& IconSizeSetting(Settings::GameListMode mode) {
    return values.fixed_game_icon_size.GetValue() ? FixedIconSizeSetting(mode)
                                                 : IconPercentSetting(mode);
}

IconSizeRange IconRange(Settings::GameListMode mode) {
    if (!values.fixed_game_icon_size.GetValue()) {
        return RelativeIconRange(mode);
    }
    switch (mode) {
    case Settings::GameListMode::GridView:
        return GridIconPixels;
    case Settings::GameListMode::CarouselView:
        return CarouselIconPixels;
    default:
        return TreeIconPixels;
    }
}

void SaveWindowState() {
    const auto window_state_config_loc =
        FS::PathToUTF8String(FS::GetEdenPath(FS::EdenPath::ConfigDir) / "window_state.ini");

    void(FS::CreateParentDir(window_state_config_loc));
    QSettings config(QString::fromStdString(window_state_config_loc), QSettings::IniFormat);

    config.setValue(QStringLiteral("geometry"), values.geometry);
    config.setValue(QStringLiteral("state"), values.state);
    config.setValue(QStringLiteral("geometryRenderWindow"), values.renderwindow_geometry);
    config.setValue(QStringLiteral("gamePropertiesSize"), values.game_properties_size);

    config.sync();
}

void RestoreWindowState(std::unique_ptr<QtConfig>& qtConfig) {
    const auto window_state_config_loc =
        FS::PathToUTF8String(FS::GetEdenPath(FS::EdenPath::ConfigDir) / "window_state.ini");

    if (!FS::Exists(window_state_config_loc) && qtConfig->Exists("UI", "UILayout\\geometry")) {
        const auto config_loc =
            FS::PathToUTF8String(FS::GetEdenPath(FS::EdenPath::ConfigDir) / "qt-config.ini");
        QSettings config(QString::fromStdString(config_loc), QSettings::IniFormat);

        config.beginGroup(QStringLiteral("UI"));
        config.beginGroup(QStringLiteral("UILayout"));
        values.geometry = config.value(QStringLiteral("geometry")).toByteArray();
        values.state = config.value(QStringLiteral("state")).toByteArray();
        values.renderwindow_geometry =
            config.value(QStringLiteral("geometryRenderWindow")).toByteArray();
        config.endGroup();
        config.endGroup();
        return;
    }

    void(FS::CreateParentDir(window_state_config_loc));
    const QSettings config(QString::fromStdString(window_state_config_loc), QSettings::IniFormat);

    values.geometry = config.value(QStringLiteral("geometry")).toByteArray();
    values.state = config.value(QStringLiteral("state")).toByteArray();
    values.renderwindow_geometry =
        config.value(QStringLiteral("geometryRenderWindow")).toByteArray();
    values.game_properties_size = config.value(QStringLiteral("gamePropertiesSize")).toSize();
}

}
