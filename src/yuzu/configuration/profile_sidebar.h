// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

class QQmlEngine;

class ProfileSidebarSource : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(int currentProfileIndex READ currentProfileIndex NOTIFY currentUserChanged)
    Q_PROPERTY(QString currentUsername READ currentUsername NOTIFY currentUserChanged)
    Q_PROPERTY(QString currentAvatar READ currentAvatar NOTIFY currentUserChanged)
    Q_PROPERTY(bool addEnabled READ addEnabled NOTIFY addEnabledChanged)

public:
    explicit ProfileSidebarSource(QObject* parent = nullptr) : QObject{parent} {}
    ~ProfileSidebarSource() override = default;

    virtual QVariantList profiles() const = 0;
    virtual int currentProfileIndex() const = 0;
    virtual QString currentUsername() const = 0;
    virtual QString currentAvatar() const = 0;
    virtual bool addEnabled() const = 0;
    virtual void selectProfile(int index) = 0;
    virtual void addUser() = 0;
    virtual void attachQmlEngine(QQmlEngine* engine) = 0;

signals:
    void profilesChanged();
    void currentUserChanged();
    void addEnabledChanged();
};
