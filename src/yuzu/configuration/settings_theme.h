// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QColor>
#include <QObject>
#include <QString>

class QPalette;

class SettingsTheme : public QObject {
    Q_OBJECT

    Q_PROPERTY(QColor window READ window NOTIFY changed)
    Q_PROPERTY(QColor base READ base NOTIFY changed)
    Q_PROPERTY(QColor alternateBase READ alternateBase NOTIFY changed)
    Q_PROPERTY(QColor text READ text NOTIFY changed)
    Q_PROPERTY(QColor windowText READ windowText NOTIFY changed)
    Q_PROPERTY(QColor disabledText READ disabledText NOTIFY changed)
    Q_PROPERTY(QColor button READ button NOTIFY changed)
    Q_PROPERTY(QColor buttonText READ buttonText NOTIFY changed)
    Q_PROPERTY(QColor highlight READ highlight NOTIFY changed)
    Q_PROPERTY(QColor highlightedText READ highlightedText NOTIFY changed)
    Q_PROPERTY(QColor mid READ mid NOTIFY changed)
    Q_PROPERTY(QColor midlight READ midlight NOTIFY changed)
    Q_PROPERTY(QColor dark READ dark NOTIFY changed)
    Q_PROPERTY(QColor shadow READ shadow NOTIFY changed)
    Q_PROPERTY(QColor placeholderText READ placeholderText NOTIFY changed)
    Q_PROPERTY(QColor link READ link NOTIFY changed)
    Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY changed)
    Q_PROPERTY(int fontSize READ fontSize NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool isDark READ isDark NOTIFY changed)

public:
    explicit SettingsTheme(QObject* parent = nullptr);

    void Update(const QPalette& palette);

    [[nodiscard]] QColor window() const { return window_; }
    [[nodiscard]] QColor base() const { return base_; }
    [[nodiscard]] QColor alternateBase() const { return alternate_base_; }
    [[nodiscard]] QColor text() const { return text_; }
    [[nodiscard]] QColor windowText() const { return window_text_; }
    [[nodiscard]] QColor disabledText() const { return disabled_text_; }
    [[nodiscard]] QColor button() const { return button_; }
    [[nodiscard]] QColor buttonText() const { return button_text_; }
    [[nodiscard]] QColor highlight() const { return highlight_; }
    [[nodiscard]] QColor highlightedText() const { return highlighted_text_; }
    [[nodiscard]] QColor mid() const { return mid_; }
    [[nodiscard]] QColor midlight() const { return midlight_; }
    [[nodiscard]] QColor dark() const { return dark_; }
    [[nodiscard]] QColor shadow() const { return shadow_; }
    [[nodiscard]] QColor placeholderText() const { return placeholder_text_; }
    [[nodiscard]] QColor link() const { return link_; }
    [[nodiscard]] QString fontFamily() const { return font_family_; }
    [[nodiscard]] int fontSize() const { return font_size_; }
    [[nodiscard]] int revision() const { return revision_; }
    [[nodiscard]] bool isDark() const { return dark_mode_; }

signals:
    void changed();

private:
    QColor window_;
    QColor base_;
    QColor alternate_base_;
    QColor text_;
    QColor window_text_;
    QColor disabled_text_;
    QColor button_;
    QColor button_text_;
    QColor highlight_;
    QColor highlighted_text_;
    QColor mid_;
    QColor midlight_;
    QColor dark_;
    QColor shadow_;
    QColor placeholder_text_;
    QColor link_;
    QString font_family_;
    int font_size_{13};
    int revision_{};
    bool dark_mode_{};
};
