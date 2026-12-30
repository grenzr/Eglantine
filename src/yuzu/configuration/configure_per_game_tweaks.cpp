// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <numeric>

#include <QQuickWidget>
#include <QUrl>
#include <QVariantMap>

#include "common/game_presets.h"
#include "common/settings.h"
#include "core/core.h"
#include "yuzu/configuration/configure_per_game_tweaks.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"
#include "yuzu/recommended_settings_dialog.h"

ConfigurePerGameTweaks::ConfigurePerGameTweaks(u64 title_id, const Core::System& system_,
                                               const ConfigurationShared::Builder& builder,
                                               QWidget* parent)
    : QmlTab(nullptr, parent), system{system_}, preset{Settings::FindGamePreset(title_id)} {
    setAccessibleName(tr("Tweaks"));

    if (const auto* tweaks = Settings::FindGameTweaks(title_id)) {
        for (const auto& key : *tweaks) {
            auto* row = builder.BuildRow(Settings::values.linkage.by_key.at(key), apply_funcs,
                                         View());
            if (row == nullptr) {
                continue;
            }
            if (!row->Valid()) {
                row->deleteLater();
                continue;
            }
            row->SetSearchGroup(tr("Game Tweaks"));
            tweak_rows.push_back(row);
        }
    }

    RefreshRecommendations();
    if (preset != nullptr) {
        AddSearchItem(tr("Recommended Settings"), tr("Recommended Settings"),
                      tr("Apply curated recommended settings for this game"));
    }
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigurePerGameTweaks.qml")));
}

ConfigurePerGameTweaks::~ConfigurePerGameTweaks() = default;

bool ConfigurePerGameTweaks::HasContent(u64 title_id) {
    return Settings::FindGamePreset(title_id) != nullptr ||
           Settings::FindGameTweaks(title_id) != nullptr;
}

void ConfigurePerGameTweaks::ApplyConfiguration() {
    const bool is_powered_on = system.IsPoweredOn();
    for (const auto& func : apply_funcs) {
        func(is_powered_on);
    }
}

void ConfigurePerGameTweaks::SetConfiguration() {}

void ConfigurePerGameTweaks::RefreshRecommendations() {
    recommendation_list.clear();
    if (preset == nullptr) {
        emit recommendationsChanged();
        return;
    }
    const auto descriptions = DescribeSettings(*preset);
    std::vector<size_t> order(descriptions.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::ranges::stable_partition(order, [&](size_t i) { return !descriptions[i].already_set; });
    for (const size_t i : order) {
        const auto& text = descriptions[i];
        recommendation_list.push_back({text.key, text.label, text.current,
                                       text.recommended, text.already_set, !text.already_set});
    }
    emit recommendationsChanged();
}

QString ConfigurePerGameTweaks::recommendedIntro() const {
    if (preset == nullptr) {
        return {};
    }
    return tr("These settings are known to work well with %1. Tick the ones you want and press "
              "Apply Selected; they show up in the other tabs and are saved with OK.")
        .arg(QString::fromUtf8(preset->name));
}

QVariantList ConfigurePerGameTweaks::recommendations() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(recommendation_list.size()));
    for (const Recommendation& entry : recommendation_list) {
        QVariantMap item;
        item.insert(QStringLiteral("label"), entry.label);
        item.insert(QStringLiteral("current"), entry.current);
        item.insert(QStringLiteral("recommended"),
                    entry.already_set ? tr("Already set") : entry.recommended);
        item.insert(QStringLiteral("alreadySet"), entry.already_set);
        item.insert(QStringLiteral("checked"), entry.checked);
        item.insert(QStringLiteral("toolTip"),
                    entry.already_set ? tr("Already using the recommended value.") : QString{});
        list.push_back(item);
    }
    return list;
}

bool ConfigurePerGameTweaks::running() const {
    return system.IsPoweredOn();
}

bool ConfigurePerGameTweaks::hasChanges() const {
    return std::ranges::any_of(recommendation_list,
                               [](const Recommendation& entry) { return !entry.already_set; });
}

bool ConfigurePerGameTweaks::anySelected() const {
    return !SelectedKeys().empty();
}

QString ConfigurePerGameTweaks::statusText() const {
    if (running()) {
        return tr("Stop the game to apply recommended settings.");
    }
    if (!hasChanges()) {
        return tr("All recommended settings are in use.");
    }
    return {};
}

QVariantList ConfigurePerGameTweaks::tweakRows() const {
    return ConfigurationShared::ToVariantList(tweak_rows);
}

std::set<std::string> ConfigurePerGameTweaks::SelectedKeys() const {
    std::set<std::string> keys;
    for (const Recommendation& entry : recommendation_list) {
        if (!entry.already_set && entry.checked) {
            keys.insert(entry.key);
        }
    }
    return keys;
}

void ConfigurePerGameTweaks::setRecommendationChecked(int index, bool checked) {
    if (index < 0 || index >= static_cast<int>(recommendation_list.size()) || running()) {
        return;
    }
    Recommendation& entry = recommendation_list[static_cast<size_t>(index)];
    if (entry.already_set || entry.checked == checked) {
        return;
    }
    entry.checked = checked;
    emit recommendationsChanged();
}

void ConfigurePerGameTweaks::setAllChecked(bool checked) {
    if (running()) {
        return;
    }
    for (Recommendation& entry : recommendation_list) {
        if (!entry.already_set) {
            entry.checked = checked;
        }
    }
    emit recommendationsChanged();
}

void ConfigurePerGameTweaks::applySelected() {
    if (running()) {
        return;
    }
    const auto keys = SelectedKeys();
    if (!keys.empty()) {
        emit ApplyRecommendedRequested(keys);
    }
}
