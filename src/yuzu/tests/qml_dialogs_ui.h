// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>

class TestNewUserModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString uuid READ uuid CONSTANT)
    Q_PROPERTY(QString username READ username CONSTANT)
    Q_PROPERTY(bool editing READ editing CONSTANT)
    Q_PROPERTY(bool uuidValid READ uuidValid CONSTANT)
    Q_PROPERTY(bool usernameValid READ usernameValid CONSTANT)
    Q_PROPERTY(QString uuidToolTip READ uuidToolTip CONSTANT)
    Q_PROPERTY(QString usernameToolTip READ usernameToolTip CONSTANT)
    Q_PROPERTY(QString imageSource READ imageSource CONSTANT)
    Q_PROPERTY(bool isDefaultAvatar READ isDefaultAvatar CONSTANT)

public:
    explicit TestNewUserModel(QObject* parent = nullptr) : QObject{parent} {}

    [[nodiscard]] QString uuid() const {
        return QStringLiteral("62C76D17A5650644B56565AD2E4C4E4C");
    }
    [[nodiscard]] QString username() const {
        return QStringLiteral("Eglantine");
    }
    [[nodiscard]] bool editing() const {
        return false;
    }
    [[nodiscard]] bool uuidValid() const {
        return true;
    }
    [[nodiscard]] bool usernameValid() const {
        return true;
    }
    [[nodiscard]] QString uuidToolTip() const {
        return {};
    }
    [[nodiscard]] QString usernameToolTip() const {
        return {};
    }
    [[nodiscard]] QString imageSource() const {
        return {};
    }
    [[nodiscard]] bool isDefaultAvatar() const {
        return true;
    }

    Q_INVOKABLE void generateUUID() {}
    Q_INVOKABLE void selectImage() {}
    Q_INVOKABLE void setAvatar() {}
    Q_INVOKABLE void revertImage() {}

signals:
    void userChanged();
    void isDefaultAvatarChanged(bool isDefaultAvatar);
    void imageChanged();
};

class QmlDialogsUiTest : public QObject {
    Q_OBJECT

private slots:
    void newUserFitsContent();
    void setPlayTimeLoadsAndSplitsTime();
    void setPlayTimeClampsAndReportsMaximum();
    void setPlayTimeEscapeRejects();
    void aboutShowsBuildAndAccepts();
    void dependenciesListsEveryDependency();
    void touchscreenAdvancedRestoresAndApplies();
    void tasDialogLoadsAndApplies();
    void mousePanningClampsAndRestoresDefaults();
    void sequenceDialogCapturesFirstCombination();
    void limitableInputStripsInvalidCharacters();
    void installDialogReturnsCheckedFiles();
    void checklistReturnsTicks();
    void iconCropKeepsSquareInside();
    void modSelectReturnsCheckedMods();
    void messageDialogChoosesAndCancels();
    void decoratedMessageBoxInsetsViewFromCorners();
    void plainDialogPreparesTranslucencyBeforeChildren();
    void passwordPromptReturnsInput();
    void messageBoxMapsStandardButtons();
    void messageBoxCheckBoxReportsState();
    void messageBoxPromptsReturnInput();
    void iconChoiceSkipsUnreadableImages();
    void progressDialogBehavesLikeQProgressDialog();
    void lobbyModelFiltersAndSorts();
};
