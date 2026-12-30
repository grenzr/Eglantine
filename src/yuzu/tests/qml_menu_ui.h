// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>

class TestGameHeader : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString gameName READ gameName CONSTANT)
    Q_PROPERTY(QString titleId READ titleId CONSTANT)
    Q_PROPERTY(QString fileName READ fileName CONSTANT)
    Q_PROPERTY(QString format READ format CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString size READ size CONSTANT)
    Q_PROPERTY(QString developer READ developer CONSTANT)
    Q_PROPERTY(QString iconSource READ iconSource CONSTANT)

public:
    explicit TestGameHeader(QObject* parent = nullptr) : QObject(parent) {}

    [[nodiscard]] QString gameName() const {
        return QStringLiteral("The Legend of Zelda: Ocarina of Time");
    }
    [[nodiscard]] QString titleId() const {
        return QStringLiteral("0400486024DEC000");
    }
    [[nodiscard]] QString fileName() const {
        return QStringLiteral("oot_nx2_v1.2.0.nsp");
    }
    [[nodiscard]] QString format() const {
        return QStringLiteral("NSP");
    }
    [[nodiscard]] QString version() const {
        return QStringLiteral("1.2.0");
    }
    [[nodiscard]] QString size() const {
        return QStringLiteral("8.42 GiB");
    }
    [[nodiscard]] QString developer() const {
        return QStringLiteral("Nintendo");
    }
    [[nodiscard]] QString iconSource() const {
        return QStringLiteral("image://pergame/icon?r=1");
    }
};

class QmlMenuUiTest : public QObject {
    Q_OBJECT

private slots:
    void displayTextStripsMnemonics();
    void entriesDescribeActions();
    void menuBarListsMenusAndExposesShortcuts();
    void menuPopupSizesToContent();
    void execTriggersChosenAction();
    void escapeClosesWithoutTriggering();
    void submenuOpensAndTriggersLeaf();
    void clickParentActionWhileSubmenuIsClosing();
    void settingsFrameDestroysWithoutContextErrors();
    void settingsPagesCompileAndIconsResolve();
    void sharedThemeUpdatesControls();
    void settingsDropdownAndTooltip();
    void hotkeyCellsRouteInput();
    void metadataFormsKeepTheirControls();
    void joyConShouldersLightAcrossViews();
    void settingsFrameOrganizationAndNavigation();
    void settingsDraftRemindsWhileEditorHasFocus();
    void settingsFramePerGameHeaderAndDetails();
    void settingsSidebarProfileSwitcher();
    void statusItemsBehaveLikeWidgets();
    void statusBarKeyboardAndAccessibility();
    void statusBarMessagesExpire();
    void sliderPopupClampsAndEmits();
};
