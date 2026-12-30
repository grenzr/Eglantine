// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QColor>
#include <QObject>
#include <QVariantList>

#include "common/common_types.h"
#include "common/settings_enums.h"
#include "yuzu/game/home_background.h"

class QWidget;

class HomeCustomizeModel : public QObject {
    Q_OBJECT

    Q_PROPERTY(int revision READ Revision NOTIFY changed)
    Q_PROPERTY(int mode READ Mode NOTIFY changed)
    Q_PROPERTY(int kind READ BackgroundKind NOTIFY changed)
    Q_PROPERTY(QColor color READ Color NOTIFY changed)
    Q_PROPERTY(QColor color2 READ Color2 NOTIFY changed)
    Q_PROPERTY(QVariantList sideCounts READ SideCounts CONSTANT)
    Q_PROPERTY(int sideCount READ SideCount NOTIFY changed)
    Q_PROPERTY(bool bannerBackground READ BannerBackground NOTIFY changed)
    Q_PROPERTY(int cartridgeKind READ CartridgeKind NOTIFY changed)
    Q_PROPERTY(bool borders READ Borders NOTIFY changed)
    Q_PROPERTY(QVariantList recents READ Recents NOTIFY changed)
    Q_PROPERTY(bool showRecents READ ShowRecents NOTIFY changed)

public:
    HomeCustomizeModel(HomeBackground* background, QWidget* host);

    void SyncFromSettings();

    [[nodiscard]] int Revision() const {
        return revision;
    }
    [[nodiscard]] int Mode() const;
    [[nodiscard]] int BackgroundKind() const;
    [[nodiscard]] QColor Color() const;
    [[nodiscard]] QColor Color2() const;
    [[nodiscard]] QVariantList SideCounts() const;
    [[nodiscard]] int SideCount() const;
    [[nodiscard]] bool BannerBackground() const;
    [[nodiscard]] int CartridgeKind() const;
    [[nodiscard]] bool Borders() const;
    [[nodiscard]] QVariantList Recents() const;
    [[nodiscard]] bool ShowRecents() const;

    Q_INVOKABLE bool canDrop(const QVariant& urls) const;
    Q_INVOKABLE void drop(const QVariant& urls);
    Q_INVOKABLE void browse();
    Q_INVOKABLE void chooseBackground(const QString& path);
    Q_INVOKABLE void recentMenu(const QString& path, qreal x, qreal y);
    Q_INVOKABLE void setKind(int kind);
    Q_INVOKABLE void chooseColor(int index);
    Q_INVOKABLE void resetColor(int index);
    Q_INVOKABLE void setMode(int mode);
    Q_INVOKABLE void setBorders(bool show);
    Q_INVOKABLE void setCartridgeKind(int kind);
    Q_INVOKABLE void setSideCount(int count);
    Q_INVOKABLE void setBannerBackground(bool show);
    Q_INVOKABLE void resetOptions();
    Q_INVOKABLE void close();

signals:
    void changed();
    void CloseRequested();
    void BackgroundChosen(const QString& path);
    void RecentBackgroundRemoved(const QString& path);
    void BackgroundKindRequested(HomeBackground::Kind kind);
    void BackgroundColorRequested(int index, const QColor& color);
    void BackgroundColorResetRequested(int index);
    void ResetOptionsRequested();
    void GameListModeRequested(Settings::GameListMode mode);
    void GameIconBordersRequested(bool show);
    void CartridgeKindRequested(u8 kind);
    void CarouselSideCountRequested(u8 count);
    void CarouselBannerBackgroundRequested(bool show);

private:
    HomeBackground* background;
    QWidget* host;
    int revision = 0;
};
