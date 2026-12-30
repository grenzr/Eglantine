// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/game/home_customize.h"

#include <algorithm>
#include <array>
#include <cstdlib>

#include <QColorDialog>
#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QUrl>
#include <QVariantMap>
#include <QWidget>

#include "qt_common/config/uisettings.h"
#include "yuzu/util/qml_menu.h"

namespace {

constexpr std::array<Settings::GameListMode, 3> Modes{
    Settings::GameListMode::TreeView,
    Settings::GameListMode::GridView,
    Settings::GameListMode::CarouselView,
};

constexpr std::array<int, 5> SideCountChoices{3, 4, 5, 6, 8};

constexpr std::array<HomeBackground::Kind, 3> Kinds{
    HomeBackground::Kind::Picture,
    HomeBackground::Kind::Solid,
    HomeBackground::Kind::Gradient,
};

QString Tr(const char* text) {
    return QCoreApplication::translate("HomeCustomizePanel", text);
}

QString LocalPath(const QVariant& urls) {
    const QList<QUrl> list = urls.value<QList<QUrl>>();
    if (list.size() == 1 && list.constFirst().isLocalFile()) {
        return list.constFirst().toLocalFile();
    }
    const QVariantList variants = urls.toList();
    if (variants.size() != 1) {
        return {};
    }
    const QUrl url = variants.constFirst().toUrl();
    return url.isLocalFile() ? url.toLocalFile() : QString{};
}

}

HomeCustomizeModel::HomeCustomizeModel(HomeBackground* background_, QWidget* host_)
    : QObject{host_}, background{background_}, host{host_} {
    connect(background, &HomeBackground::FrameChanged, this, [this] {
        ++revision;
        emit changed();
    });
}

void HomeCustomizeModel::SyncFromSettings() {
    ++revision;
    emit changed();
}

int HomeCustomizeModel::Mode() const {
    const auto mode = UISettings::values.game_list_mode.GetValue();
    for (size_t i = 0; i < Modes.size(); ++i) {
        if (Modes[i] == mode) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

int HomeCustomizeModel::BackgroundKind() const {
    return static_cast<int>(
        HomeBackground::KindFromInt(UISettings::values.home_background_kind.GetValue()));
}

QColor HomeCustomizeModel::Color() const {
    return HomeBackground::ColorFromString(
        QString::fromStdString(UISettings::values.home_background_color.GetValue()));
}

QColor HomeCustomizeModel::Color2() const {
    return HomeBackground::ColorFromString(
        QString::fromStdString(UISettings::values.home_background_color2.GetValue()));
}

QVariantList HomeCustomizeModel::SideCounts() const {
    QVariantList counts;
    for (const int count : SideCountChoices) {
        counts << count;
    }
    return counts;
}

int HomeCustomizeModel::SideCount() const {
    const int side_count = UISettings::values.carousel_side_count.GetValue();
    size_t nearest = 0;
    for (size_t i = 1; i < SideCountChoices.size(); ++i) {
        if (std::abs(SideCountChoices[i] - side_count) <
            std::abs(SideCountChoices[nearest] - side_count)) {
            nearest = i;
        }
    }
    return SideCountChoices[nearest];
}

bool HomeCustomizeModel::BannerBackground() const {
    return UISettings::values.carousel_banner_background.GetValue();
}

int HomeCustomizeModel::CartridgeKind() const {
    return std::min<int>(1, UISettings::values.game_cartridge_kind.GetValue());
}

bool HomeCustomizeModel::Borders() const {
    return UISettings::values.game_icon_borders.GetValue();
}

QVariantList HomeCustomizeModel::Recents() const {
    const QString current = QString::fromStdString(UISettings::values.home_background.GetValue());
    QStringList paths{QString{}};
    for (const QString& path : std::as_const(UISettings::values.recent_home_backgrounds)) {
        if (QFileInfo::exists(path)) {
            paths << path;
        }
    }
    QVariantList list;
    for (const QString& path : paths) {
        list << QVariantMap{
            {QStringLiteral("path"), path},
            {QStringLiteral("name"), QFileInfo(path).fileName()},
            {QStringLiteral("toolTip"), path.isEmpty() ? Tr("No background") : path},
            {QStringLiteral("current"), path == current},
        };
    }
    return list;
}

bool HomeCustomizeModel::ShowRecents() const {
    const QString current = QString::fromStdString(UISettings::values.home_background.GetValue());
    bool any = false;
    for (const QString& path : std::as_const(UISettings::values.recent_home_backgrounds)) {
        any |= QFileInfo::exists(path);
    }
    return (any || !current.isEmpty()) && BackgroundKind() == 0;
}

bool HomeCustomizeModel::canDrop(const QVariant& urls) const {
    return HomeBackground::CanLoad(LocalPath(urls));
}

void HomeCustomizeModel::drop(const QVariant& urls) {
    const QString path = LocalPath(urls);
    if (!path.isEmpty()) {
        emit BackgroundChosen(path);
    }
}

void HomeCustomizeModel::browse() {
    const QString current = QString::fromStdString(UISettings::values.home_background.GetValue());
    const QString dir = current.isEmpty() ? QString{} : QFileInfo(current).absolutePath();
    const QString path = QFileDialog::getOpenFileName(host, Tr("Choose Home Screen Background"),
                                                      dir, HomeBackground::FileDialogFilter());
    if (!path.isEmpty()) {
        emit BackgroundChosen(path);
    }
}

void HomeCustomizeModel::chooseBackground(const QString& path) {
    emit BackgroundChosen(path);
}

void HomeCustomizeModel::recentMenu(const QString& path, qreal x, qreal y) {
    if (path.isEmpty()) {
        return;
    }
    QMenu menu(host);
    QAction* remove = menu.addAction(Tr("Remove from Recent"));
    connect(remove, &QAction::triggered, this, [this, path] { emit RecentBackgroundRemoved(path); });
    QmlMenu::Exec(&menu, host->mapToGlobal(QPointF(x, y).toPoint()), host);
}

void HomeCustomizeModel::setKind(int kind) {
    if (kind >= 0 && kind < static_cast<int>(Kinds.size())) {
        emit BackgroundKindRequested(Kinds[static_cast<size_t>(kind)]);
    }
}

void HomeCustomizeModel::chooseColor(int index) {
    const QColor initial = index == 0 ? Color() : Color2();
    const QColor picked =
        QColorDialog::getColor(initial, host, Tr("Choose Home Screen Background Color"));
    if (picked.isValid()) {
        emit BackgroundColorRequested(index, picked);
    }
}

void HomeCustomizeModel::resetColor(int index) {
    emit BackgroundColorResetRequested(index);
}

void HomeCustomizeModel::setMode(int mode) {
    if (mode >= 0 && mode < static_cast<int>(Modes.size())) {
        emit GameListModeRequested(Modes[static_cast<size_t>(mode)]);
    }
}

void HomeCustomizeModel::setBorders(bool show) {
    if (show != Borders()) {
        emit GameIconBordersRequested(show);
    }
}

void HomeCustomizeModel::setCartridgeKind(int kind) {
    emit CartridgeKindRequested(static_cast<u8>(kind));
}

void HomeCustomizeModel::setSideCount(int count) {
    emit CarouselSideCountRequested(static_cast<u8>(count));
}

void HomeCustomizeModel::setBannerBackground(bool show) {
    if (show != BannerBackground()) {
        emit CarouselBannerBackgroundRequested(show);
    }
}

void HomeCustomizeModel::resetOptions() {
    emit ResetOptionsRequested();
}

void HomeCustomizeModel::close() {
    emit CloseRequested();
}
