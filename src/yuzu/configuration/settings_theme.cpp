// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/configuration/settings_theme.h"

#include <QFont>
#include <QFontInfo>
#include <QGuiApplication>
#include <QPalette>

SettingsTheme::SettingsTheme(QObject* parent) : QObject(parent) {
    Update(QGuiApplication::palette());
}

void SettingsTheme::Update(const QPalette& palette) {
    window_ = palette.color(QPalette::Window);
    base_ = palette.color(QPalette::Base);
    alternate_base_ = palette.color(QPalette::AlternateBase);
    text_ = palette.color(QPalette::Text);
    window_text_ = palette.color(QPalette::WindowText);
    disabled_text_ = palette.color(QPalette::Disabled, QPalette::Text);
    button_ = palette.color(QPalette::Button);
    button_text_ = palette.color(QPalette::ButtonText);
    highlight_ = palette.color(QPalette::Highlight);
    highlighted_text_ = palette.color(QPalette::HighlightedText);
    mid_ = palette.color(QPalette::Mid);
    midlight_ = palette.color(QPalette::Midlight);
    dark_ = palette.color(QPalette::Dark);
    shadow_ = palette.color(QPalette::Shadow);
    placeholder_text_ = palette.color(QPalette::PlaceholderText);
    link_ = palette.color(QPalette::Link);

    const QFont font = QGuiApplication::font();
    font_family_ = font.family();
    font_size_ = font.pixelSize() > 0 ? font.pixelSize() : QFontInfo(font).pixelSize();
    dark_mode_ = qGray(window_.rgb()) < qGray(window_text_.rgb());
    ++revision_;

    emit changed();
}
