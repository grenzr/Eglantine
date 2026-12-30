// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>
#include <QVariantList>
#include "core/frontend/applets/profile_select.h"
#include "yuzu/util/qml_dialog.h"

class ControllerNavigation;
class MainWindow;

namespace Core {
class System;
}

namespace Service::Account {
class ProfileManager;
}

class QtProfileSelectionDialog final : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString instruction READ instruction CONSTANT)
    Q_PROPERTY(QVariantList users READ users CONSTANT)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)

public:
    explicit QtProfileSelectionDialog(Core::System& system, QWidget* parent,
                                      const Core::Frontend::ProfileSelectParameters& parameters);
    ~QtProfileSelectionDialog() override;

    int exec() override;
    void accept() override;
    void reject() override;

    int GetIndex() const;

    [[nodiscard]] QString instruction() const {
        return instruction_;
    }
    [[nodiscard]] QVariantList users() const {
        return users_;
    }
    [[nodiscard]] int currentIndex() const {
        return user_index;
    }
    void setCurrentIndex(int index);

signals:
    void currentIndexChanged();

private:
    void SetWindowTitle(const Core::Frontend::ProfileSelectParameters& parameters);
    void SetDialogPurpose(const Core::Frontend::ProfileSelectParameters& parameters);

    int user_index = 0;
    QString instruction_;
    QVariantList users_;

    Service::Account::ProfileManager& profile_manager;
    ControllerNavigation* controller_navigation = nullptr;
};

class QtProfileSelector final : public QObject, public Core::Frontend::ProfileSelectApplet {
    Q_OBJECT

public:
    explicit QtProfileSelector(MainWindow& parent);
    ~QtProfileSelector() override;

    void Close() const override;
    void SelectProfile(SelectProfileCallback callback_,
                       const Core::Frontend::ProfileSelectParameters& parameters) const override;

signals:
    void MainWindowSelectProfile(const Core::Frontend::ProfileSelectParameters& parameters) const;
    void MainWindowRequestExit() const;

private:
    void MainWindowFinishedSelection(std::optional<Common::UUID> uuid);

    mutable SelectProfileCallback callback;
};
