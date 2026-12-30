// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/game/game_details.h"

#include <algorithm>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QLocale>
#include <QMenu>
#include <QPixmap>
#include <QVariantMap>
#include <QWidget>

#include "qt_common/util/game_art.h"
#include "yuzu/game/game_artwork.h"
#include "yuzu/util/qml_menu.h"

namespace {

QString Tr(const char* text) {
    return QCoreApplication::translate("GameDetailsPanel", text);
}

QVariantMap Chip(const QString& text, bool highlighted, const QString& tool_tip) {
    return {{QStringLiteral("text"), text},
            {QStringLiteral("highlighted"), highlighted},
            {QStringLiteral("toolTip"), tool_tip}};
}

QVariantMap Row(const QString& key, const QString& value) {
    return {{QStringLiteral("key"), key}, {QStringLiteral("value"), value}};
}

}

GameDetailsModel::GameDetailsModel(QWidget* host_)
    : QObject{host_}, host{host_}, artwork{new GameArtwork(host_)} {
    connect(artwork, &GameArtwork::BusyChanged, this, &GameDetailsModel::Touch);
    connect(artwork, &GameArtwork::IconChanged, this, &GameDetailsModel::IconChanged);
    connect(artwork, &GameArtwork::HeroChanged, this, [this](u64 program_id) {
        hero_cache.remove(program_id);
        if (program_id == game.program_id) {
            hero = LoadHero(program_id);
            Touch();
        }
        emit HeroChanged(program_id);
    });
}

GameDetailsModel::~GameDetailsModel() = default;

void GameDetailsModel::Touch() {
    ++revision;
    emit changed();
}

void GameDetailsModel::SetGame(const GameDetailsInfo& info) {
    game = info;
    extras = GameDetailsExtras{.program_id = info.program_id, .path = info.path};
    extras_loaded = false;
    hero = LoadHero(game.program_id);
    Touch();
}

void GameDetailsModel::SetExtras(const GameDetailsExtras& extras_) {
    if (extras_.program_id != game.program_id || extras_.path != game.path) {
        return;
    }
    extras = extras_;
    extras_loaded = true;
    Touch();
}

void GameDetailsModel::SetFavorite(bool favorite) {
    game.favorite = favorite;
    Touch();
}

void GameDetailsModel::SetIcon(const QPixmap& icon) {
    game.icon = icon;
    Touch();
}

void GameDetailsModel::Retranslate() {
    Touch();
}

QImage GameDetailsModel::LoadHero(u64 program_id) {
    if (program_id == 0) {
        return {};
    }
    if (const QImage* cached = hero_cache.object(program_id)) {
        return *cached;
    }
    QImage image;
    const QString path = QtCommon::GameArt::HeroPath(program_id);
    if (QFileInfo::exists(path)) {
        QImageReader reader(path);
        const QSize full = reader.size();
        const int target = static_cast<int>(MaxPanelWidth * host->devicePixelRatioF());
        if (full.isValid() && full.width() > target) {
            reader.setScaledSize(QSize(target, full.height() * target / full.width()));
        }
        image = reader.read();
    }
    hero_cache.insert(program_id, new QImage(image),
                      std::max<qsizetype>(1, image.sizeInBytes() / 1024));
    return image;
}

QVariant GameDetailsModel::Icon() const {
    return game.icon.isNull() ? QVariant{} : QVariant::fromValue(game.icon);
}

QVariant GameDetailsModel::Hero() const {
    return hero.isNull() ? QVariant{} : QVariant::fromValue(hero);
}

bool GameDetailsModel::Busy() const {
    return artwork->IsBusy();
}

QVariantList GameDetailsModel::Chips() const {
    QVariantList chips;
    chips << Chip(game.play_time.isEmpty() ? Tr("Never played")
                                           : Tr("%1 played").arg(game.play_time),
                  false, Tr("Play time"));
    if (!game.size.isEmpty()) {
        chips << Chip(game.size, false, Tr("Size on disk"));
    }
    if (extras_loaded && extras.custom_config) {
        chips << Chip(Tr("Custom settings"), true, Tr("This game has its own configuration"));
    }
    return chips;
}

QVariantList GameDetailsModel::AddOns() const {
    QVariantList list;
    for (size_t i = 0; i < extras.add_ons.size(); ++i) {
        const GameAddOn& add_on = extras.add_ons[i];
        list << QVariantMap{{QStringLiteral("index"), static_cast<int>(i)},
                            {QStringLiteral("name"), add_on.name},
                            {QStringLiteral("version"), add_on.version},
                            {QStringLiteral("isUpdate"), add_on.is_update},
                            {QStringLiteral("enabled"), add_on.enabled}};
    }
    return list;
}

bool GameDetailsModel::HasUpdate() const {
    return std::any_of(extras.add_ons.begin(), extras.add_ons.end(),
                       [](const GameAddOn& add_on) { return add_on.is_update; });
}

bool GameDetailsModel::BaseGameSelected() const {
    return std::none_of(extras.add_ons.begin(), extras.add_ons.end(),
                        [](const GameAddOn& add_on) { return add_on.is_update && add_on.enabled; });
}

QVariantList GameDetailsModel::Info() const {
    QVariantList rows;
    const auto add = [&rows](const QString& key, const QString& value) {
        if (!value.trimmed().isEmpty()) {
            rows << Row(key, value);
        }
    };
    add(Tr("Version"), game.version);
    if (game.program_id != 0) {
        add(Tr("Title ID"),
            QStringLiteral("%1").arg(game.program_id, 16, 16, QLatin1Char('0')).toUpper());
    }
    add(Tr("Format"), game.file_type);
    return rows;
}

QString GameDetailsModel::PipelineCache() const {
    if (!extras_loaded) {
        return Tr("...");
    }
    return extras.pipeline_cache_bytes == 0
               ? Tr("None yet")
               : QLocale().formattedDataSize(static_cast<qint64>(extras.pipeline_cache_bytes));
}

QString GameDetailsModel::Precompiled() const {
    if (!extras_loaded) {
        return Tr("...");
    }
    return extras.shaders_precompiled ? Tr("Yes") : Tr("No");
}

QString GameDetailsModel::Location() const {
    return game.path.isEmpty() ? QString{}
                               : QDir::toNativeSeparators(QFileInfo(game.path).absolutePath());
}

QString GameDetailsModel::LocationToolTip() const {
    return game.path.isEmpty() ? QString{}
                               : Tr("Open %1").arg(QDir::toNativeSeparators(game.path));
}

void GameDetailsModel::play() {
    emit PlayRequested();
}

void GameDetailsModel::configure() {
    emit ConfigureRequested();
}

void GameDetailsModel::toggleFavorite() {
    emit FavoriteToggled();
}

void GameDetailsModel::more(qreal x, qreal y) {
    emit MoreRequested(host->mapToGlobal(QPointF(x, y).toPoint()));
}

void GameDetailsModel::close() {
    emit CloseRequested();
}

void GameDetailsModel::openLocation() {
    emit OpenLocationRequested();
}

void GameDetailsModel::precompile() {
    emit PrecompileShadersRequested();
}

void GameDetailsModel::selectUpdate(int index) {
    bool changed_any = false;
    for (size_t i = 0; i < extras.add_ons.size(); ++i) {
        GameAddOn& add_on = extras.add_ons[i];
        if (!add_on.is_update) {
            continue;
        }
        const bool enabled = static_cast<int>(i) == index;
        changed_any |= add_on.enabled != enabled;
        add_on.enabled = enabled;
    }
    if (changed_any) {
        EmitDisabled();
    }
}

void GameDetailsModel::setAddOnEnabled(int index, bool enabled) {
    if (index < 0 || index >= static_cast<int>(extras.add_ons.size())) {
        return;
    }
    GameAddOn& add_on = extras.add_ons[static_cast<size_t>(index)];
    if (add_on.is_update || add_on.enabled == enabled) {
        return;
    }
    add_on.enabled = enabled;
    EmitDisabled();
}

void GameDetailsModel::EmitDisabled() {
    QStringList disabled;
    for (const GameAddOn& add_on : extras.add_ons) {
        if (!add_on.enabled) {
            disabled << add_on.key;
        }
    }
    Touch();
    emit DisabledAddOnsChanged(disabled);
}

void GameDetailsModel::artworkMenu(bool is_hero, qreal x, qreal y) {
    if (game.program_id == 0 || artwork->IsBusy()) {
        return;
    }
    QMenu menu(host);
    artwork->FillMenu(&menu, is_hero, game.program_id, game.title);
    QmlMenu::Exec(&menu, host->mapToGlobal(QPointF(x, y).toPoint()), host);
}
