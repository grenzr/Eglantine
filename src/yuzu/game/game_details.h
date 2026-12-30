// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QCache>
#include <QImage>
#include <QObject>
#include <QPoint>
#include <QStringList>
#include <QVariant>

#include "common/common_types.h"
#include "yuzu/game/game_details_info.h"

class GameArtwork;
class QWidget;

class GameDetailsModel : public QObject {
    Q_OBJECT

    Q_PROPERTY(int revision READ Revision NOTIFY changed)
    Q_PROPERTY(bool hasId READ HasId NOTIFY changed)
    Q_PROPERTY(QString title READ Title NOTIFY changed)
    Q_PROPERTY(QString developer READ Developer NOTIFY changed)
    Q_PROPERTY(QVariant icon READ Icon NOTIFY changed)
    Q_PROPERTY(QVariant hero READ Hero NOTIFY changed)
    Q_PROPERTY(bool favorite READ Favorite NOTIFY changed)
    Q_PROPERTY(bool busy READ Busy NOTIFY changed)
    Q_PROPERTY(bool extrasLoaded READ ExtrasLoaded NOTIFY changed)
    Q_PROPERTY(QVariantList chips READ Chips NOTIFY changed)
    Q_PROPERTY(QVariantList addOns READ AddOns NOTIFY changed)
    Q_PROPERTY(bool hasUpdate READ HasUpdate NOTIFY changed)
    Q_PROPERTY(bool baseGameSelected READ BaseGameSelected NOTIFY changed)
    Q_PROPERTY(QVariantList info READ Info NOTIFY changed)
    Q_PROPERTY(QString pipelineCache READ PipelineCache NOTIFY changed)
    Q_PROPERTY(QString precompiled READ Precompiled NOTIFY changed)
    Q_PROPERTY(bool shadersPrecompiled READ ShadersPrecompiled NOTIFY changed)
    Q_PROPERTY(QString location READ Location NOTIFY changed)
    Q_PROPERTY(QString locationToolTip READ LocationToolTip NOTIFY changed)

public:
    static constexpr int MaxPanelWidth = 800;

    explicit GameDetailsModel(QWidget* host);
    ~GameDetailsModel() override;

    void SetGame(const GameDetailsInfo& info);
    void SetExtras(const GameDetailsExtras& extras);
    void SetFavorite(bool favorite);
    void SetIcon(const QPixmap& icon);
    void Retranslate();
    [[nodiscard]] const GameDetailsInfo& Game() const {
        return game;
    }

    [[nodiscard]] int Revision() const {
        return revision;
    }
    [[nodiscard]] bool HasId() const {
        return game.program_id != 0;
    }
    [[nodiscard]] QString Title() const {
        return game.title;
    }
    [[nodiscard]] QString Developer() const {
        return game.developer;
    }
    [[nodiscard]] QVariant Icon() const;
    [[nodiscard]] QVariant Hero() const;
    [[nodiscard]] bool Favorite() const {
        return game.favorite;
    }
    [[nodiscard]] bool Busy() const;
    [[nodiscard]] bool ExtrasLoaded() const {
        return extras_loaded;
    }
    [[nodiscard]] QVariantList Chips() const;
    [[nodiscard]] QVariantList AddOns() const;
    [[nodiscard]] bool HasUpdate() const;
    [[nodiscard]] bool BaseGameSelected() const;
    [[nodiscard]] QVariantList Info() const;
    [[nodiscard]] QString PipelineCache() const;
    [[nodiscard]] QString Precompiled() const;
    [[nodiscard]] bool ShadersPrecompiled() const {
        return extras_loaded && extras.shaders_precompiled;
    }
    [[nodiscard]] QString Location() const;
    [[nodiscard]] QString LocationToolTip() const;

    Q_INVOKABLE void play();
    Q_INVOKABLE void configure();
    Q_INVOKABLE void toggleFavorite();
    Q_INVOKABLE void more(qreal x, qreal y);
    Q_INVOKABLE void close();
    Q_INVOKABLE void openLocation();
    Q_INVOKABLE void precompile();
    Q_INVOKABLE void selectUpdate(int index);
    Q_INVOKABLE void setAddOnEnabled(int index, bool enabled);
    Q_INVOKABLE void artworkMenu(bool hero, qreal x, qreal y);

signals:
    void changed();
    void PlayRequested();
    void ConfigureRequested();
    void FavoriteToggled();
    void MoreRequested(const QPoint& global_pos);
    void CloseRequested();
    void IconChanged(u64 program_id);
    void HeroChanged(u64 program_id);
    void OpenLocationRequested();
    void PrecompileShadersRequested();
    void DisabledAddOnsChanged(const QStringList& disabled);

private:
    void Touch();
    void EmitDisabled();
    [[nodiscard]] QImage LoadHero(u64 program_id);

    QWidget* host;
    GameArtwork* artwork;
    GameDetailsInfo game;
    GameDetailsExtras extras;
    QImage hero;
    QCache<u64, QImage> hero_cache{48 * 1024};
    int revision = 0;
    bool extras_loaded = false;
};
