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
    Q_PROPERTY(QColor border READ border NOTIFY changed)
    Q_PROPERTY(QColor controlBorder READ controlBorder NOTIFY changed)
    Q_PROPERTY(QColor borderLight READ borderLight NOTIFY changed)
    Q_PROPERTY(QColor muted READ muted NOTIFY changed)
    Q_PROPERTY(QColor focus READ focus NOTIFY changed)
    Q_PROPERTY(QColor accentHover READ accentHover NOTIFY changed)
    Q_PROPERTY(QColor accentPressed READ accentPressed NOTIFY changed)
    Q_PROPERTY(QColor success READ success NOTIFY changed)
    Q_PROPERTY(QColor onSuccess READ onSuccess NOTIFY changed)
    Q_PROPERTY(QColor warning READ warning NOTIFY changed)
    Q_PROPERTY(QColor error READ error NOTIFY changed)
    Q_PROPERTY(QColor libraryCard READ libraryCard NOTIFY changed)
    Q_PROPERTY(QColor libraryHover READ libraryHover NOTIFY changed)
    Q_PROPERTY(QColor librarySelected READ librarySelected NOTIFY changed)
    Q_PROPERTY(QColor libraryUnfocused READ libraryUnfocused NOTIFY changed)
    Q_PROPERTY(QColor librarySecondary READ librarySecondary NOTIFY changed)
    Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY changed)
    Q_PROPERTY(int fontSize READ fontSize NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool isDark READ isDark NOTIFY changed)
    Q_PROPERTY(int hoverDuration READ hoverDuration CONSTANT)
    Q_PROPERTY(int slideDuration READ slideDuration CONSTANT)
    Q_PROPERTY(int transitionDuration READ transitionDuration CONSTANT)
    Q_PROPERTY(int controlHeight READ controlHeight CONSTANT)
    Q_PROPERTY(int compactHeight READ compactHeight CONSTANT)
    Q_PROPERTY(int indicatorSize READ indicatorSize CONSTANT)
    Q_PROPERTY(int controlRadius READ controlRadius CONSTANT)
    Q_PROPERTY(int compactRadius READ compactRadius CONSTANT)
    Q_PROPERTY(int smallRadius READ smallRadius CONSTANT)
    Q_PROPERTY(int panelRadius READ panelRadius CONSTANT)
    Q_PROPERTY(int focusWidth READ focusWidth CONSTANT)
    Q_PROPERTY(int smallSpacing READ smallSpacing CONSTANT)
    Q_PROPERTY(int controlSpacing READ controlSpacing CONSTANT)
    Q_PROPERTY(int spacing READ spacing CONSTANT)
    Q_PROPERTY(int contentPadding READ contentPadding CONSTANT)
    Q_PROPERTY(qreal disabledOpacity READ disabledOpacity CONSTANT)
    Q_PROPERTY(QColor highlightHover READ highlightHover NOTIFY changed)
    Q_PROPERTY(QColor highlightPressed READ highlightPressed NOTIFY changed)

public:
    explicit SettingsTheme(QObject* parent = nullptr);

    static QColor Border(const QPalette& palette);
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
    [[nodiscard]] QColor border() const { return border_; }
    [[nodiscard]] QColor controlBorder() const { return disabled_text_; }
    [[nodiscard]] QColor borderLight() const { return border_light_; }
    [[nodiscard]] QColor muted() const { return muted_; }
    [[nodiscard]] QColor focus() const { return focus_; }
    [[nodiscard]] QColor accentHover() const { return accent_hover_; }
    [[nodiscard]] QColor accentPressed() const { return accent_pressed_; }
    [[nodiscard]] QColor success() const { return success_; }
    [[nodiscard]] QColor onSuccess() const { return on_success_; }
    [[nodiscard]] QColor warning() const { return warning_; }
    [[nodiscard]] QColor error() const { return error_; }
    [[nodiscard]] QColor libraryCard() const { return library_card_; }
    [[nodiscard]] QColor libraryHover() const { return library_hover_; }
    [[nodiscard]] QColor librarySelected() const { return library_selected_; }
    [[nodiscard]] QColor libraryUnfocused() const { return library_unfocused_; }
    [[nodiscard]] QColor librarySecondary() const { return library_secondary_; }
    [[nodiscard]] QString fontFamily() const { return font_family_; }
    [[nodiscard]] int fontSize() const { return font_size_; }
    [[nodiscard]] int revision() const { return revision_; }
    [[nodiscard]] bool isDark() const { return dark_mode_; }

    [[nodiscard]] static constexpr int hoverDuration() { return 120; }
    [[nodiscard]] static constexpr int slideDuration() { return 160; }
    [[nodiscard]] static constexpr int transitionDuration() { return 180; }
    [[nodiscard]] static constexpr int controlHeight() { return 30; }
    [[nodiscard]] static constexpr int compactHeight() { return 26; }
    [[nodiscard]] static constexpr int indicatorSize() { return 16; }
    [[nodiscard]] static constexpr int controlRadius() { return 8; }
    [[nodiscard]] static constexpr int compactRadius() { return 6; }
    [[nodiscard]] static constexpr int smallRadius() { return 4; }
    [[nodiscard]] static constexpr int panelRadius() { return 10; }
    [[nodiscard]] static constexpr int focusWidth() { return 2; }
    [[nodiscard]] static constexpr int smallSpacing() { return 4; }
    [[nodiscard]] static constexpr int controlSpacing() { return 6; }
    [[nodiscard]] static constexpr int spacing() { return 8; }
    [[nodiscard]] static constexpr int contentPadding() { return 12; }
    [[nodiscard]] static constexpr qreal disabledOpacity() { return 0.5; }

    [[nodiscard]] QColor highlightHover() const { return accentHover(); }
    [[nodiscard]] QColor highlightPressed() const { return accentPressed(); }

    Q_INVOKABLE QColor withAlpha(QColor color, qreal alpha) const;
    Q_INVOKABLE QString iconUrl(const QString& name, const QColor& color) const;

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
    QColor border_;
    QColor border_light_;
    QColor muted_;
    QColor focus_;
    QColor accent_hover_;
    QColor accent_pressed_;
    QColor success_;
    QColor on_success_;
    QColor warning_;
    QColor error_;
    QColor library_card_;
    QColor library_hover_;
    QColor library_selected_;
    QColor library_unfocused_;
    QColor library_secondary_;
    QString font_family_;
    int font_size_{13};
    int revision_{};
    bool dark_mode_{};
};
