// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2017 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QFutureWatcher>
#include <QString>
#include "yuzu/multiplayer/validation.h"
#include "yuzu/util/qml_dialog.h"

class QValidator;

namespace Core {
class System;
}

class DirectConnectWindow : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString ip READ ip WRITE setIp NOTIFY fieldsChanged)
    Q_PROPERTY(QString port READ port WRITE setPort NOTIFY fieldsChanged)
    Q_PROPERTY(QString nickname READ nickname WRITE setNickname NOTIFY fieldsChanged)
    Q_PROPERTY(QString password READ password WRITE setPassword NOTIFY fieldsChanged)
    Q_PROPERTY(bool connecting READ connecting NOTIFY connectingChanged)
    Q_PROPERTY(int defaultPort READ defaultPort CONSTANT)
    Q_PROPERTY(QValidator* ipValidator READ ipValidator CONSTANT)
    Q_PROPERTY(QValidator* portValidator READ portValidator CONSTANT)
    Q_PROPERTY(QValidator* nicknameValidator READ nicknameValidator CONSTANT)

public:
    explicit DirectConnectWindow(Core::System& system_, QWidget* parent = nullptr);
    ~DirectConnectWindow() override;

    void RetranslateUi();

    [[nodiscard]] QString ip() const {
        return ip_;
    }
    [[nodiscard]] QString port() const {
        return port_;
    }
    [[nodiscard]] QString nickname() const {
        return nickname_;
    }
    [[nodiscard]] QString password() const {
        return password_;
    }
    [[nodiscard]] bool connecting() const {
        return connecting_;
    }
    [[nodiscard]] int defaultPort() const;
    [[nodiscard]] QValidator* ipValidator() {
        return validation.GetIP();
    }
    [[nodiscard]] QValidator* portValidator() {
        return validation.GetPort();
    }
    [[nodiscard]] QValidator* nicknameValidator() {
        return validation.GetNickname();
    }

    void setIp(const QString& value);
    void setPort(const QString& value);
    void setNickname(const QString& value);
    void setPassword(const QString& value);

    Q_INVOKABLE void connectToRoom();

signals:
    void Closed();
    void SaveConfig();
    void RequestProfileConfiguration();
    void fieldsChanged();
    void connectingChanged();
    void focusNickname();

private slots:
    void OnConnection();

private:
    void SetConnecting(bool value);

    QFutureWatcher<void>* watcher;
    Validation validation;
    Core::System& system;
    QString ip_;
    QString port_;
    QString nickname_;
    QString password_;
    bool connecting_{};
};
